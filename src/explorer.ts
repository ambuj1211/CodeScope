import * as vscode from 'vscode';
import { spawn } from 'child_process';

export interface IndexedFile {
    path: string;
    language: string;
}

export interface IndexedSymbol {
    id: string;
    kind: string;
    name: string;
    qualifiedName: string;
    signature: string;
    isDefinition: boolean;
    access: string;
    startLine: number;
    startColumn: number;
    endLine: number;
    endColumn: number;
    path: string;
}

export interface ExplorerData {
    projectId: number;
    files: IndexedFile[];
    symbols: IndexedSymbol[];
}

export class ExplorerItem extends vscode.TreeItem {
    constructor(
        label: string,
        contextValue: string,
        collapsibleState = vscode.TreeItemCollapsibleState.None
    ) {
        super(label, collapsibleState);
        this.contextValue = contextValue;
    }
}

export class WorkspaceExplorerProvider
implements vscode.TreeDataProvider<ExplorerItem>, vscode.Disposable {
    private data: ExplorerData | undefined;
    private readonly emitter =
        new vscode.EventEmitter<ExplorerItem | undefined>();
    readonly onDidChangeTreeData = this.emitter.event;

    constructor(private readonly getEnginePath: () => string | undefined) {}

    getTreeItem(element: ExplorerItem): vscode.TreeItem {
        return element;
    }

    getChildren(element?: ExplorerItem): ExplorerItem[] {
        if (!element) {
            if (!this.data) {
                const prompt = new ExplorerItem(
                    'Run CodeScope: Analyze Workspace',
                    'explorer-prompt'
                );
                prompt.command = {
                    command: 'codescope.analyzeWorkspace',
                    title: 'Analyze Workspace'
                };
                return [prompt];
            }

            const files = new ExplorerItem(
                'Files',
                'file-group',
                vscode.TreeItemCollapsibleState.Expanded
            );
            files.description = String(this.data.files.length);

            const symbols = new ExplorerItem(
                'Symbols',
                'symbol-group',
                vscode.TreeItemCollapsibleState.Collapsed
            );
            symbols.description = String(this.data.symbols.length);
            return [files, symbols];
        }

        if (element.contextValue === 'file-group') {
            return (this.data?.files ?? []).map(file => {
                const item = new ExplorerItem(
                    file.path,
                    'indexed-file'
                );
                item.description = file.language;
                item.tooltip = file.path;
                item.command = {
                    command: 'codescope.openExplorerLocation',
                    title: 'Open File',
                    arguments: [file.path, 1, 1]
                };
                return item;
            });
        }

        if (element.contextValue === 'symbol-group') {
            const kinds = new Map<string, IndexedSymbol[]>();
            for (const symbol of this.data?.symbols ?? []) {
                const kind = symbol.kind || 'Symbol';
                kinds.set(kind, [...(kinds.get(kind) ?? []), symbol]);
            }

            return [...kinds.entries()]
                .sort(([left], [right]) => left.localeCompare(right))
                .map(([kind, symbols]) => {
                    const item = new ExplorerItem(
                        kind,
                        'symbol-kind',
                        vscode.TreeItemCollapsibleState.Collapsed
                    );
                    item.description = String(symbols.length);
                    return item;
                });
        }

        if (element.contextValue === 'symbol-kind') {
            const kind =
                typeof element.label === 'string'
                    ? element.label
                    : element.label?.label ?? '';
            return (this.data?.symbols ?? [])
                .filter(symbol => symbol.kind === kind)
                .map(symbol => {
                    const item = new ExplorerItem(
                        symbol.qualifiedName,
                        'indexed-symbol'
                    );
                    item.description = `${symbol.kind} · ${symbol.path}:${symbol.startLine}`;
                    item.tooltip =
                        `${symbol.qualifiedName}${symbol.signature}\n${symbol.path}:${symbol.startLine}:${symbol.startColumn}`;
                    item.command = {
                        command: 'codescope.openExplorerLocation',
                        title: 'Open Symbol',
                        arguments: [
                            symbol.path,
                            symbol.startLine,
                            symbol.startColumn
                        ]
                    };
                    return item;
                });
        }

        return [];
    }

    clear(): void {
        this.data = undefined;
        this.emitter.fire(undefined);
    }

    async refresh(workspacePath: string): Promise<void> {
        const enginePath = this.getEnginePath();
        if (!enginePath) {
            throw new Error('CodeScope engine not found');
        }

        this.data = await new Promise<ExplorerData>((resolve, reject) => {
            const child = spawn(
                enginePath,
                ['--explore', workspacePath],
                { cwd: workspacePath, windowsHide: true }
            );
            let stdout = '';
            let stderr = '';
            child.stdout.setEncoding('utf8');
            child.stderr.setEncoding('utf8');
            child.stdout.on('data', (data: string) => { stdout += data; });
            child.stderr.on('data', (data: string) => { stderr += data; });
            child.on('error', reject);
            child.on('close', code => {
                if (code !== 0) {
                    reject(new Error(stderr.trim() || `Engine exited with code ${code}`));
                    return;
                }
                try {
                    const value = JSON.parse(stdout) as unknown;
                    resolve(parseExplorerData(value));
                } catch (error) {
                    reject(error);
                }
            });
        });
        this.emitter.fire(undefined);
    }

    getData(): ExplorerData | undefined {
        return this.data;
    }

    dispose(): void {
        this.emitter.dispose();
    }
}

export function parseExplorerData(value: unknown): ExplorerData {
    if (typeof value !== 'object' || value === null) {
        throw new Error('explorer result is not an object');
    }
    const data = value as Record<string, unknown>;
    if (
        data.query !== 'explore' ||
        data.status !== 'ok' ||
        typeof data.projectId !== 'number' ||
        !Array.isArray(data.files) ||
        !Array.isArray(data.symbols)
    ) {
        throw new Error('explorer result has an invalid response');
    }

    const files: IndexedFile[] = data.files.map(file => {
        if (
            typeof file !== 'object' ||
            file === null ||
            typeof (file as Record<string, unknown>).path !== 'string' ||
            typeof (file as Record<string, unknown>).language !== 'string'
        ) {
            throw new Error('explorer result contains an invalid file');
        }
        const record = file as Record<string, unknown>;
        return {
            path: record.path as string,
            language: record.language as string
        };
    });

    const symbols: IndexedSymbol[] = data.symbols.map(symbol => {
        if (typeof symbol !== 'object' || symbol === null) {
            throw new Error('explorer result contains an invalid symbol');
        }
        const record = symbol as Record<string, unknown>;
        const stringFields = [
            'id', 'kind', 'name', 'qualifiedName', 'signature', 'access', 'path'
        ];
        if (
            stringFields.some(field => typeof record[field] !== 'string') ||
            typeof record.isDefinition !== 'boolean' ||
            !['startLine', 'startColumn', 'endLine', 'endColumn'].every(
                field => typeof record[field] === 'number'
            )
        ) {
            throw new Error('explorer result contains an invalid symbol');
        }
        return record as unknown as IndexedSymbol;
    });

    return { projectId: data.projectId, files, symbols };
}
