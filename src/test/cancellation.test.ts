import * as assert from 'assert';
import childProcess = require('child_process');
import * as fs from 'fs';
import * as os from 'os';
import * as path from 'path';
import * as vscode from 'vscode';
import { parseExplorerData } from '../explorer';
import type { AnalysisOutcome } from '../watcherScheduler';

async function waitFor(predicate: () => boolean, description: string): Promise<void> {
    const deadline = Date.now() + 30000;
    while (!predicate()) {
        if (Date.now() > deadline) {
            throw new Error(`Timed out waiting for ${description}`);
        }
        await new Promise(resolve => setTimeout(resolve, 25));
    }
}

suite('VS Code cancellation and watcher recovery', function () {
    this.timeout(60000);
    const workspace = process.env.CODESCOPE_TEST_WORKSPACE;
    if (!workspace) {
        test('requires an isolated fixture', function () { this.skip(); });
        return;
    }

    let runs: { token: vscode.CancellationTokenSource; result: Promise<AnalysisOutcome> }[];
    let children: childProcess.ChildProcess[];
    let messages: { kind: string; message: string }[];
    let descriptors: Map<string, PropertyDescriptor>;
    let spawnDescriptor: PropertyDescriptor;
    let killFailure: 'false' | 'throw' | 'error-event' | undefined;
    let preCancel: boolean;
    const originalSpawn = childProcess.spawn;

    setup(async () => {
        const fixture = fs.realpathSync(workspace);
        const root = path.dirname(fixture);
        assert.strictEqual(path.dirname(root), fs.realpathSync(os.tmpdir()));
        assert.ok(path.basename(root).startsWith('codescope-cancellation-'));
        assert.strictEqual(path.basename(fixture), 'workspace');
        assert.strictEqual(fs.readFileSync(path.join(fixture, '.codescope-test-fixture'), 'utf8'),
            'CodeScope cancellation fixture\n');
        assert.strictEqual(
            fs.realpathSync(vscode.workspace.workspaceFolders?.[0]?.uri.fsPath ?? '').toLowerCase(),
            fixture.toLowerCase()
        );
        const extensionPath = path.resolve(__dirname, '..', '..');
        const extension = vscode.extensions.all.find(item =>
            path.resolve(item.extensionPath).toLowerCase() === extensionPath.toLowerCase());
        assert.ok(extension, 'Development extension not found');
        await extension.activate();

        runs = [];
        children = [];
        messages = [];
        killFailure = undefined;
        preCancel = false;
        descriptors = new Map();
        for (const name of ['withProgress', 'showInformationMessage', 'showWarningMessage', 'showErrorMessage']) {
            const descriptor = Object.getOwnPropertyDescriptor(vscode.window, name);
            assert.ok(descriptor, `Missing ${name} descriptor`);
            descriptors.set(name, descriptor);
        }
        spawnDescriptor = Object.getOwnPropertyDescriptor(childProcess, 'spawn')!;
        assert.ok(spawnDescriptor);
        Object.defineProperty(childProcess, 'spawn', {
            ...spawnDescriptor,
            value: (command: string, args: readonly string[], options: childProcess.SpawnOptionsWithoutStdio) => {
                const child = originalSpawn(command, args, options);
                if (args.length === 1 &&
                    path.resolve(args[0]).toLowerCase() === path.resolve(workspace).toLowerCase()) {
                    children.push(child);
                    if (killFailure) {
                        child.kill = () => {
                            if (killFailure === 'throw') {
                                throw new Error('Simulated termination failure');
                            }
                            if (killFailure === 'error-event') {
                                process.nextTick(() => child.emit('error', new Error('Simulated termination error')));
                                return true;
                            }
                            return false;
                        };
                    }
                }
                return child;
            }
        });
        Object.defineProperty(vscode.window, 'withProgress', {
            ...descriptors.get('withProgress'),
            value: (_options: vscode.ProgressOptions,
                task: (progress: vscode.Progress<{ message?: string; increment?: number }>,
                    token: vscode.CancellationToken) => Thenable<AnalysisOutcome>) => {
                const token = new vscode.CancellationTokenSource();
                if (preCancel) {
                    token.cancel();
                }
                const result = Promise.resolve(task({ report: () => {} }, token.token));
                runs.push({ token, result });
                return result;
            }
        });
        for (const [name, kind] of [
            ['showInformationMessage', 'info'],
            ['showWarningMessage', 'warning'],
            ['showErrorMessage', 'error']
        ]) {
            Object.defineProperty(vscode.window, name, {
                ...descriptors.get(name),
                value: (message: string) => {
                    messages.push({ kind, message });
                    return Promise.resolve(undefined);
                }
            });
        }
    });

    teardown(async () => {
        for (const run of runs ?? []) {
            run.token.cancel();
        }
        await Promise.allSettled((runs ?? []).map(run => run.result));
        for (const run of runs ?? []) {
            run.token.dispose();
        }
        for (const [name, descriptor] of descriptors ?? []) {
            Object.defineProperty(vscode.window, name, descriptor);
        }
        if (spawnDescriptor) {
            Object.defineProperty(childProcess, 'spawn', spawnDescriptor);
        }
    });

    test('retains watcher changes after cancelling a real engine and retries them', async () => {
        const observed = vscode.workspace.createFileSystemWatcher('**/during.cpp');
        let sawDuring = false;
        observed.onDidCreate(() => { sawDuring = true; });
        try {
            fs.writeFileSync(path.join(workspace, 'trigger.cpp'), 'int trigger() { return 1; }\n', { flag: 'wx' });
            await waitFor(() => runs.length === 1 && children.length === 1, 'first watcher analysis');
            assert.strictEqual(await vscode.commands.executeCommand('codescope.analyzeWorkspace'), 'busy');
            fs.writeFileSync(path.join(workspace, 'during.cpp'), 'int during() { return 2; }\n', { flag: 'wx' });
            await waitFor(() => sawDuring, 'the file event during analysis');
            await new Promise(resolve => setTimeout(resolve, 250));
            assert.strictEqual(children[0].exitCode, null, 'engine must still be running');
            runs[0].token.cancel();
            assert.strictEqual(await runs[0].result, 'failed');
            assert.ok(children[0].exitCode !== null || children[0].signalCode !== null,
                'cancelled engine must have exited');
            await waitFor(() => messages.some(item => item.kind === 'warning' &&
                item.message.includes('Changes are retained')), 'retained-work warning');
            assert.ok(messages.some(item => item.kind === 'info' && item.message === 'CodeScope analysis cancelled.'));
            await new Promise(resolve => setTimeout(resolve, 1200));
            assert.strictEqual(runs.length, 1, 'cancelled watcher work must not retry immediately');

            fs.writeFileSync(path.join(workspace, 'retry.cpp'), 'int retry() { return 3; }\n', { flag: 'wx' });
            await waitFor(() => runs.length === 2, 'watcher retry');
            assert.strictEqual(await runs[1].result, 'success');
            assert.strictEqual(children.length, 2);
            const engine = path.join(__dirname, '..', '..', 'engine', 'build', 'Debug', 'codescope-engine.exe');
            const output = childProcess.execFileSync(engine, ['--explore', workspace], { encoding: 'utf8' });
            const data = parseExplorerData(JSON.parse(output) as unknown);
            for (const name of ['trigger', 'during', 'retry']) {
                assert.ok(data.files.some(file => file.path === `${name}.cpp`), `${name}.cpp missing`);
                assert.ok(data.symbols.some(symbol => symbol.name === name), `${name} symbol missing`);
            }
        } finally {
            observed.dispose();
        }
    });

    test('handles a token cancelled before the analysis callback starts', async () => {
        preCancel = true;
        assert.strictEqual(await vscode.commands.executeCommand('codescope.analyzeWorkspace'), 'failed');
        assert.strictEqual(children.length, 1);
        assert.ok(children[0].exitCode !== null || children[0].signalCode !== null);
        assert.ok(messages.some(item => item.kind === 'info' && item.message === 'CodeScope analysis cancelled.'));
    });

    for (const failure of ['false', 'throw', 'error-event'] as const) {
        test(`reports termination failure (${failure}) and holds the guard until exit`, async () => {
            killFailure = failure;
            const analysis = vscode.commands.executeCommand('codescope.analyzeWorkspace');
            await waitFor(() => runs.length === 1 && children.length === 1, 'analysis startup');
            runs[0].token.cancel();
            await waitFor(() => messages.some(item => item.kind === 'error' &&
                item.message.includes('could not stop')), 'termination failure notification');
            assert.strictEqual(await vscode.commands.executeCommand('codescope.analyzeWorkspace'), 'busy');
            assert.strictEqual(await analysis, 'failed');
            assert.ok(children[0].exitCode !== null || children[0].signalCode !== null);
            assert.ok(!messages.some(item => item.message === 'CodeScope analysis cancelled.'));
            assert.strictEqual(messages.filter(item => item.kind === 'error').length, 1);
        });
    }
});
