
import * as vscode from 'vscode';
import { spawn } from 'child_process';
import * as fs from 'fs';
import * as path from 'path';
import { ProjectOverviewProvider } from './projectOverview';
import type { AnalysisSummary } from './projectOverview';
import { WorkspaceExplorerProvider } from './explorer';
import { ImpactViewProvider } from './impactView';
import { loadGraphSnapshot } from './relationshipReport';
import { createRelationshipHtml } from './relationshipHtml';
import { WatcherScheduler } from './watcherScheduler';
import type { AnalysisOutcome } from './watcherScheduler';

export class AnalysisRunGuard {
    private active = false;

    tryStart(): boolean {
        if (this.active) {
            return false;
        }
        this.active = true;
        return true;
    }

    finish(): void {
        this.active = false;
    }

    get isActive(): boolean {
        return this.active;
    }
}

export function parseAnalysisSummary(value: unknown): AnalysisSummary {
    if (typeof value !== 'object' || value === null) {
        throw new Error('engine result is not an object');
    }

    const summary = value as Record<string, unknown>;
    if (
        typeof summary.project !== 'string' ||
        typeof summary.totalFiles !== 'number' ||
        !Number.isInteger(summary.totalFiles) ||
        typeof summary.unknownFiles !== 'number' ||
        !Number.isInteger(summary.unknownFiles) ||
        typeof summary.languages !== 'object' ||
        summary.languages === null ||
        Array.isArray(summary.languages)
    ) {
        throw new Error('engine result has an invalid analysis summary');
    }

    const languages: Record<string, number> = {};
    for (const [language, count] of Object.entries(
        summary.languages as Record<string, unknown>
    )) {
        if (typeof count !== 'number' || !Number.isInteger(count)) {
            throw new Error(`engine result has an invalid count for ${language}`);
        }
        languages[language] = count;
    }

    const status = summary.status;
    if (
        status !== undefined &&
        status !== 'completed_clean' &&
        status !== 'completed_with_errors'
    ) {
        throw new Error('engine result has an invalid status');
    }

    const indexingWarnings = summary.indexingWarnings;
    if (
        indexingWarnings !== undefined &&
        (typeof indexingWarnings !== 'number' ||
            !Number.isInteger(indexingWarnings))
    ) {
        throw new Error('engine result has an invalid indexingWarnings count');
    }

    const incremental = summary.incremental;
    if (
        incremental !== undefined &&
        typeof incremental !== 'boolean'
    ) {
        throw new Error('engine result has an invalid incremental flag');
    }

    const affectedFiles = summary.affectedFiles;
    if (
        affectedFiles !== undefined &&
        (typeof affectedFiles !== 'number' ||
            !Number.isInteger(affectedFiles))
    ) {
        throw new Error('engine result has an invalid affectedFiles count');
    }

    return {
        project: summary.project,
        totalFiles: summary.totalFiles,
        unknownFiles: summary.unknownFiles,
        languages,
        status,
        indexingWarnings,
        incremental,
        affectedFiles
    };
}

export function findEngine(extensionPath: string): string | undefined {
    const candidates = [
        path.join(extensionPath, 'engine', 'build', 'Debug', 'codescope-engine.exe'),
        path.join(extensionPath, 'engine', 'build', 'Release', 'codescope-engine.exe'),
        path.join(extensionPath, 'engine', 'build', 'codescope-engine.exe')
    ];

    return candidates.find(candidate => fs.existsSync(candidate));
}

export function isIgnoredIncrementalPath(
    workspacePath: string,
    filePath: string
): boolean {
    const relative = path.relative(workspacePath, filePath).replace(/\\/g, '/');
    if (
        relative === '' ||
        relative === '..' ||
        relative.startsWith('../') ||
        path.isAbsolute(relative)
    ) {
        return true;
    }

    const ignoredSegments = new Set([
        '.codescope',
        '.git',
        '.vscode',
        '.vscode-test',
        'node_modules',
        'vcpkg_installed',
        'build',
        'dist',
        'out',
        'target',
        '.venv',
        'vendor'
    ]);
    return relative.split('/').some(segment =>
        ignoredSegments.has(segment.toLowerCase())
    );
}

export function activate(context: vscode.ExtensionContext) {
    const output = vscode.window.createOutputChannel('CodeScope');
    const overview = new ProjectOverviewProvider();
    const explorer = new WorkspaceExplorerProvider(
        () => findEngine(context.extensionPath)
    );
    const impactView = new ImpactViewProvider(
        () => findEngine(context.extensionPath)
    );
    const runGuard = new AnalysisRunGuard();
    const watcherScheduler = new WatcherScheduler(
        () => runGuard.isActive,
        async () => {
            const outcome = await vscode.commands.executeCommand<AnalysisOutcome>(
                'codescope.analyzeWorkspace'
            );
            if (outcome !== 'success' && outcome !== 'failed' && outcome !== 'busy') {
                throw new Error('Analysis command returned an invalid result');
            }
            return outcome;
        },
        error => {
            output.appendLine(
                `Automatic analysis did not complete; changes are retained for retry.${error ? ` ${String(error)}` : ''}`
            );
            void vscode.window.showWarningMessage(
                'CodeScope automatic analysis did not complete. Changes are retained; save a file or run analysis to retry.'
            );
        }
    );
    context.subscriptions.push(output);
    context.subscriptions.push(watcherScheduler);
    context.subscriptions.push(overview);
    context.subscriptions.push(explorer);
    context.subscriptions.push(impactView);
    context.subscriptions.push(
        vscode.window.createTreeView('codescope.projectOverview', {
            treeDataProvider: overview
        })
    );
    context.subscriptions.push(
        vscode.window.createTreeView('codescope.workspaceExplorer', {
            treeDataProvider: explorer
        })
    );
    context.subscriptions.push(
        vscode.window.createTreeView('codescope.impactView', {
            treeDataProvider: impactView
        })
    );
    context.subscriptions.push(
        vscode.workspace.onDidChangeWorkspaceFolders(() => {
            watcherScheduler.reset();
            overview.clear();
            explorer.clear();
            impactView.clear();
        })
    );

    context.subscriptions.push(
        vscode.commands.registerCommand('codescope.exportRelationshipReport', async () => {
            const workspace = vscode.workspace.workspaceFolders?.[0];
            if (!workspace) {
                void vscode.window.showWarningMessage('CodeScope: Open a workspace folder first.');
                return;
            }
            const enginePath = findEngine(context.extensionPath);
            if (!enginePath) {
                void vscode.window.showErrorMessage('CodeScope engine not found. Build the C++ engine first.');
                return;
            }
            if (runGuard.isActive) {
                void vscode.window.showWarningMessage('CodeScope: Wait for analysis to finish before exporting.');
                return;
            }
            try {
                const snapshot = await vscode.window.withProgress({
                    location: vscode.ProgressLocation.Notification,
                    title: 'CodeScope: Loading indexed relationships'
                }, () => loadGraphSnapshot(enginePath, workspace.uri.fsPath));
                const suggestedName = workspace.name
                    .replace(/[<>:"/\\|?*\x00-\x1f]/g, '_')
                    .replace(/[. ]+$/g, '') || 'project';
                const destination = await vscode.window.showSaveDialog({
                    defaultUri: vscode.Uri.joinPath(workspace.uri, `${suggestedName}.html`),
                    filters: { HTML: ['html'] },
                    saveLabel: 'Save Relationship Report'
                });
                if (!destination) {
                    return;
                }
                if (destination.scheme !== 'file' || path.extname(destination.fsPath).toLowerCase() !== '.html') {
                    throw new Error('Choose a local HTML (.html) file.');
                }
                let exists = false;
                try {
                    const existing = await fs.promises.stat(destination.fsPath);
                    if (!existing.isFile()) {
                        throw new Error('The selected destination is not a file.');
                    }
                    exists = true;
                } catch (error) {
                    if (!(error instanceof Error) ||
                        !('code' in error) || error.code !== 'ENOENT') {
                        throw error;
                    }
                }
                if (exists) {
                    const choice = await vscode.window.showWarningMessage(
                        'The selected report already exists. Replace it?',
                        { modal: true },
                        'Replace'
                    );
                    if (choice !== 'Replace') {
                        return;
                    }
                }
                const [script, licenses] = await Promise.all([
                    fs.promises.readFile(
                        path.join(context.extensionPath, 'dist', 'relationship-webview.js'), 'utf8'
                    ),
                    fs.promises.readFile(
                        path.join(context.extensionPath, 'dist', 'relationship-licenses.txt'), 'utf8'
                    )
                ]);
                const report = createRelationshipHtml(workspace.name, snapshot, script, licenses);
                await fs.promises.writeFile(destination.fsPath, report, {
                    encoding: 'utf8', flag: exists ? 'w' : 'wx'
                });
                void vscode.window.showInformationMessage('CodeScope relationship report saved.');
                try {
                    const bundleDirectory = vscode.Uri.file(path.join(context.extensionPath, 'dist'));
                    const panel = vscode.window.createWebviewPanel(
                        'codescopeRelationshipReport',
                        `CodeScope: ${workspace.name} Dependencies`,
                        vscode.ViewColumn.One,
                        { enableScripts: true, localResourceRoots: [bundleDirectory] }
                    );
                    const scriptUri = panel.webview.asWebviewUri(
                        vscode.Uri.joinPath(bundleDirectory, 'relationship-webview.js')
                    );
                    panel.webview.html = createRelationshipHtml(
                        workspace.name, snapshot, script, licenses, scriptUri.toString()
                    );
                    context.subscriptions.push(panel);
                } catch (error) {
                    output.appendLine(`Could not open saved relationship report: ${String(error)}`);
                    void vscode.window.showWarningMessage('CodeScope saved the report but could not open it. Check the CodeScope output.');
                }
            } catch (error) {
                output.appendLine(`Relationship report export failed: ${String(error)}`);
                void vscode.window.showErrorMessage(
                    `CodeScope could not export the relationship report: ${String(error)}. Analyze the workspace first if it has no index.`
                );
            }
        })
    );

    context.subscriptions.push(
        vscode.commands.registerCommand(
            'codescope.openExplorerLocation',
            async (relativePath: string, line: number, column: number) => {
                const workspace = vscode.workspace.workspaceFolders?.[0];
                if (!workspace) {
                    return;
                }
                const absolutePath = path.resolve(workspace.uri.fsPath, relativePath);
                const document = await vscode.workspace.openTextDocument(
                    absolutePath
                );
                const editor = await vscode.window.showTextDocument(document);
                const position = new vscode.Position(
                    Math.max(0, line - 1),
                    Math.max(0, column)
                );
                editor.selection = new vscode.Selection(position, position);
                editor.revealRange(
                    new vscode.Range(position, position),
                    vscode.TextEditorRevealType.InCenter
                );
            }
        )
    );

    context.subscriptions.push(
        vscode.commands.registerCommand(
            'codescope.searchSymbols',
            async () => {
                if (!explorer.getData()) {
                    vscode.window.showInformationMessage(
                        'CodeScope: Analyze the workspace before searching symbols.'
                    );
                    return;
                }
                const symbols = explorer.getData()?.symbols ?? [];
                const selected = await vscode.window.showQuickPick(
                    symbols.map(symbol => ({
                        label: symbol.qualifiedName,
                        description: `${symbol.kind} · ${symbol.path}:${symbol.startLine}`,
                        detail: symbol.signature,
                        symbol
                    })),
                    {
                        placeHolder: 'Search indexed CodeScope symbols',
                        matchOnDescription: true,
                        matchOnDetail: true
                    }
                );
                if (selected) {
                    await vscode.commands.executeCommand(
                        'codescope.openExplorerLocation',
                        selected.symbol.path,
                        selected.symbol.startLine,
                        selected.symbol.startColumn
                    );
                }
            }
        )
    );

    context.subscriptions.push(
        vscode.commands.registerCommand(
            'codescope.analyzeImpact',
            async () => {
                const workspace = vscode.workspace.workspaceFolders?.[0];
                if (!workspace) {
                    vscode.window.showWarningMessage(
                        'CodeScope: Open a workspace folder first.'
                    );
                    return;
                }

                if (!explorer.getData()) {
                    try {
                        await explorer.refresh(workspace.uri.fsPath);
                    } catch (error) {
                        vscode.window.showErrorMessage(
                            `CodeScope could not load indexed files and symbols: ${String(error)}`
                        );
                        return;
                    }
                }

                const data = explorer.getData();
                if (!data) {
                    vscode.window.showInformationMessage(
                        'CodeScope: Analyze the workspace before viewing impact.'
                    );
                    return;
                }

                const root = await vscode.window.showQuickPick(
                    [
                        ...data.files.map(file => ({
                            label: file.path,
                            description: `FILE · ${file.language}`,
                            rootId: `file:${file.path}`,
                            entityKind: 'FILE'
                        })),
                        ...data.symbols.map(symbol => ({
                            label: symbol.qualifiedName,
                            description: `SYMBOL · ${symbol.kind} · ${symbol.path}:${symbol.startLine}`,
                            rootId: `symbol:${symbol.id}`,
                            entityKind: 'SYMBOL'
                        }))
                    ],
                    {
                        placeHolder: 'Select an indexed file or symbol',
                        matchOnDescription: true
                    }
                );
                if (!root) {
                    return;
                }

                const fileProfiles = [
                    { label: 'File dependents', description: 'Incoming file INCLUDE relationships', value: 'file-dependents' },
                    { label: 'Build targets', description: 'Changed file to CMake targets', value: 'build-targets' },
                    { label: 'Process impact', description: 'Targets to launches and file accesses', value: 'process-impact' }
                ];
                const symbolProfiles = [
                    { label: 'Symbol dependents', description: 'CALLS, INHERITS, or REFERENCES', value: 'symbol-dependents' },
                    { label: 'Callers', description: 'Incoming CALLS relationships', value: 'callers' },
                    { label: 'Subclasses', description: 'Incoming INHERITS relationships', value: 'subclasses' }
                ];
                const selectedProfile = await vscode.window.showQuickPick(
                    root.entityKind === 'FILE' ? fileProfiles : symbolProfiles,
                    { placeHolder: 'Select an impact profile' }
                );
                if (!selectedProfile) {
                    return;
                }

                try {
                    await vscode.window.withProgress(
                        {
                            location: vscode.ProgressLocation.Notification,
                            title: `CodeScope: Analyzing ${selectedProfile.label.toLowerCase()}`
                        },
                        async () => {
                            await impactView.refresh(
                                workspace.uri.fsPath,
                                root.rootId,
                                selectedProfile.value
                            );
                        }
                    );
                } catch (error) {
                    output.appendLine(`Impact query failed: ${String(error)}`);
                    vscode.window.showErrorMessage(
                        'CodeScope could not query impact. Check the CodeScope output.'
                    );
                }
            }
        )
    );

    const analyzeCommand = vscode.commands.registerCommand(
        'codescope.analyzeWorkspace',
        async (affectedPaths?: string[]) => {
            const workspace = vscode.workspace.workspaceFolders?.[0];

            if (!workspace) {
                vscode.window.showWarningMessage(
                    'CodeScope: Open a workspace folder first.'
                );
                return 'failed';
            }

            if (!runGuard.tryStart()) {
                vscode.window.showInformationMessage(
                    'CodeScope analysis is already running.'
                );
                return 'busy';
            }

            try {
                const enginePath = findEngine(context.extensionPath);

                if (!enginePath) {
                    vscode.window.showErrorMessage(
                        'CodeScope engine not found. Build the C++ engine first.'
                    );
                    return 'failed';
                }

                output.clear();
                output.show(true);
                output.appendLine('CodeScope analysis started...');
                output.appendLine(`Workspace: ${workspace.uri.fsPath}`);

                return await vscode.window.withProgress(
                    {
                        location: vscode.ProgressLocation.Notification,
                        title: 'CodeScope: Analyzing workspace',
                        cancellable: true
                    },
                    async (progress, cancellationToken) => {
                        return await new Promise<AnalysisOutcome>((resolve) => {
                            progress.report({ message: 'Scanning and indexing workspace...' });

                            let cancelled = false;
                            let cancellationFailed = false;
                            const child = spawn(
                                enginePath,
                                affectedPaths && affectedPaths.length > 0
                                    ? [
                                        '--incremental',
                                        workspace.uri.fsPath,
                                        ...affectedPaths
                                    ]
                                    : [workspace.uri.fsPath],
                                {
                                    cwd: workspace.uri.fsPath,
                                    windowsHide: true
                                }
                            );

                            let stdout = '';
                            let stderr = '';
                            let settled = false;

                            const finish = (message: string, success: boolean) => {
                                if (settled) {
                                    return;
                                }
                                settled = true;
                                output.appendLine(message);
                                resolve(success ? 'success' : 'failed');
                            };

                            const reportCancellationFailure = (message: string) => {
                                output.appendLine(message);
                                if (!cancellationFailed) {
                                    cancellationFailed = true;
                                    void vscode.window.showErrorMessage(
                                        'CodeScope could not stop the engine. Check the CodeScope output.'
                                    );
                                }
                            };
                            const requestCancellation = () => {
                                if (cancelled) {
                                    return;
                                }
                                if (child.exitCode !== null || child.signalCode !== null) {
                                    return;
                                }
                                cancelled = true;
                                output.appendLine('Analysis cancellation requested by user.');
                                progress.report({ message: 'Cancelling analysis...' });
                                try {
                                    if (!child.kill()) {
                                        reportCancellationFailure(
                                            'Could not terminate the engine; waiting for it to exit.'
                                        );
                                    }
                                } catch (error) {
                                    reportCancellationFailure(`Could not terminate the engine: ${String(error)}`);
                                }
                            };
                            const cancellationSubscription =
                                cancellationToken.onCancellationRequested(requestCancellation);

                            child.stdout.setEncoding('utf8');
                            child.stderr.setEncoding('utf8');

                            child.stdout.on('data', (data: string) => {
                                stdout += data;
                            });

                            child.stderr.on('data', (data: string) => {
                                stderr += data;
                            });

                            child.on('error', (error) => {
                                if (cancelled) {
                                    reportCancellationFailure(`Engine cancellation failed: ${error.message}`);
                                    return;
                                }
                                finish(`Engine launch failed: ${error.message}`, false);
                                vscode.window.showErrorMessage(
                                    `CodeScope could not start the engine: ${error.message}`
                                );
                            });

                            child.on('close', (code) => {
                                cancellationSubscription.dispose();
                                if (settled) {
                                    return;
                                }

                                if (cancelled) {
                                    if (cancellationFailed) {
                                        finish('CodeScope analysis cancellation failed.', false);
                                        return;
                                    }
                                    finish('CodeScope analysis cancelled.', false);
                                    vscode.window.showInformationMessage(
                                        'CodeScope analysis cancelled.'
                                    );
                                    return;
                                }

                                if (code !== 0) {
                                    finish(
                                        `Engine exited with code ${code}.\n${stderr}`,
                                        false
                                    );
                                    vscode.window.showErrorMessage(
                                        'CodeScope analysis failed. Check the CodeScope output.'
                                    );
                                    return;
                                }

                                try {
                                    const result = parseAnalysisSummary(
                                        JSON.parse(stdout) as unknown
                                    );
                                    if (
                                        result.status !== 'completed_with_errors' &&
                                        vscode.workspace.workspaceFolders?.[0]
                                            ?.uri.fsPath === workspace.uri.fsPath
                                    ) {
                                        overview.update(result);
                                    }

                                    if (
                                        vscode.workspace.workspaceFolders?.[0]
                                            ?.uri.fsPath === workspace.uri.fsPath
                                    ) {
                                        explorer.refresh(workspace.uri.fsPath).catch(error => {
                                            output.appendLine(
                                                `Explorer refresh failed: ${String(error)}`
                                            );
                                        });
                                    }

                                    output.appendLine('');
                                    output.appendLine('Analysis completed.');
                                    output.appendLine(
                                        `Project: ${result.project}`
                                    );
                                    output.appendLine(
                                        `Total files: ${result.totalFiles}`
                                    );
                                    output.appendLine(
                                        `Unknown files: ${result.unknownFiles}`
                                    );
                                    if (result.incremental) {
                                        output.appendLine(
                                            `Affected paths: ${result.affectedFiles ?? 0}`
                                        );
                                    }
                                    output.appendLine('');
                                    output.appendLine('Languages:');

                                    for (const [language, count] of
                                        Object.entries(result.languages)) {
                                        output.appendLine(`  ${language}: ${count}`);
                                    }

                                    if (result.status === 'completed_with_errors') {
                                        const warningCount =
                                            result.indexingWarnings ?? 0;
                                        output.appendLine('');
                                        output.appendLine(
                                            `Analysis completed with ${warningCount} indexing warning(s).`
                                        );
                                        if (stderr.trim().length > 0) {
                                            output.appendLine(stderr.trim());
                                        }
                                        vscode.window.showWarningMessage(
                                            'CodeScope analysis completed with indexing warnings. ' +
                                            'The previous overview was preserved.'
                                        );
                                    } else {
                                        vscode.window.showInformationMessage(
                                            `CodeScope analyzed ${result.totalFiles} files.`
                                        );
                                    }

                                    finish(
                                        result.status === 'completed_with_errors'
                                            ? 'CodeScope analysis completed with indexing warnings.'
                                            : 'CodeScope analysis successful.',
                                        result.status !== 'completed_with_errors'
                                    );
                                } catch (error) {
                                    finish(
                                        `Invalid engine JSON output: ${String(error)}\n${stdout}`,
                                        false
                                    );
                                    vscode.window.showErrorMessage(
                                        'CodeScope received invalid output from its engine.'
                                    );
                                }
                            });
                            if (cancellationToken.isCancellationRequested) {
                                requestCancellation();
                            }
                        });
                    }
                );
            } catch (error) {
                output.appendLine(`Analysis failed: ${String(error)}`);
                void vscode.window.showErrorMessage(
                    'CodeScope analysis failed. Check the CodeScope output.'
                );
                return 'failed';
            } finally {
                runGuard.finish();
                watcherScheduler.analysisFinished();
            }
        }
    );

    context.subscriptions.push(analyzeCommand);

    const incrementalWatcher =
        vscode.workspace.createFileSystemWatcher('**/*');

    const scheduleIncrementalAnalysis = (uri: vscode.Uri) => {
        const workspace = vscode.workspace.workspaceFolders?.[0];
        if (
            !workspace ||
            isIgnoredIncrementalPath(workspace.uri.fsPath, uri.fsPath)
        ) {
            return;
        }

        const relativePath =
            path.relative(workspace.uri.fsPath, uri.fsPath).replace(/\\/g, '/');
        if (!relativePath || relativePath === '..' || relativePath.startsWith('../')) {
            return;
        }
        watcherScheduler.add(relativePath);
    };

    incrementalWatcher.onDidCreate(scheduleIncrementalAnalysis);
    incrementalWatcher.onDidChange(scheduleIncrementalAnalysis);
    incrementalWatcher.onDidDelete(scheduleIncrementalAnalysis);
    context.subscriptions.push(incrementalWatcher);
}

export function deactivate() {}
