import * as assert from 'assert';
import * as childProcess from 'child_process';
import * as fs from 'fs';
import * as os from 'os';
import * as path from 'path';
import * as vscode from 'vscode';

suite('Interactive relationship export', function () {
    this.timeout(60000);
    const workspace = process.env.CODESCOPE_TEST_WORKSPACE;
    if (!workspace) {
        test('requires an isolated fixture', function () { this.skip(); });
        return;
    }

    test('exports standalone HTML and renders the focused view in a webview', async () => {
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
        const engine = path.join(extensionPath, 'engine', 'build', 'Debug', 'codescope-engine.exe');
        childProcess.execFileSync(engine, [fixture], { timeout: 45000 });
        const extension = vscode.extensions.all.find(item =>
            path.resolve(item.extensionPath).toLowerCase() === extensionPath.toLowerCase());
        assert.ok(extension);
        await extension.activate();

        const destination = path.join(root, 'report.html');
        assert.ok(!fs.existsSync(destination));
        const saveDescriptor = Object.getOwnPropertyDescriptor(vscode.window, 'showSaveDialog');
        const panelDescriptor = Object.getOwnPropertyDescriptor(vscode.window, 'createWebviewPanel');
        assert.ok(saveDescriptor && panelDescriptor);
        const createPanel = vscode.window.createWebviewPanel;
        let panel: vscode.WebviewPanel | undefined;
        let assignedHtml = '';
        let webviewResult: Promise<string> | undefined;
        let messageTimeout: NodeJS.Timeout | undefined;
        let messageSubscription: vscode.Disposable | undefined;
        try {
            Object.defineProperty(vscode.window, 'showSaveDialog', {
                ...saveDescriptor,
                value: (options: vscode.SaveDialogOptions) => {
                    assert.ok(options.defaultUri?.fsPath.endsWith('.html'));
                    return Promise.resolve(vscode.Uri.file(destination));
                }
            });
            Object.defineProperty(vscode.window, 'createWebviewPanel', {
                ...panelDescriptor,
                value: (viewType: string, title: string, column: vscode.ViewColumn,
                    options: vscode.WebviewPanelOptions & vscode.WebviewOptions) => {
                    panel = createPanel(viewType, title, column, options);
                    const webview = panel.webview;
                    const descriptor = Object.getOwnPropertyDescriptor(Object.getPrototypeOf(webview), 'html');
                    const getter = descriptor?.get;
                    const setter = descriptor?.set;
                    assert.ok(getter && setter);
                    webviewResult = new Promise<string>((resolve, reject) => {
                        messageTimeout = setTimeout(() => {
                            messageSubscription?.dispose();
                            reject(new Error('Timed out waiting for the webview visualization'));
                        }, 45000);
                        messageSubscription = webview.onDidReceiveMessage((message: unknown) => {
                            if (typeof message !== 'string') {
                                return;
                            }
                            clearTimeout(messageTimeout);
                            messageSubscription?.dispose();
                            resolve(message);
                        });
                    });
                    Object.defineProperty(webview, 'html', {
                        configurable: true,
                        get: () => getter.call(webview),
                        set: (html: string) => {
                            assignedHtml = html;
                            const nonce = html.match(/<script nonce="([^"]+)"/)?.[1];
                            assert.ok(nonce);
                            setter.call(webview, html.replace('</body>', `<script nonce="${nonce}">
                                const vscode = acquireVsCodeApi();
                                let selected = false;
                                const interval = setInterval(() => {
                                    const status = document.getElementById('status').textContent;
                                    if (status.startsWith('Unable to render')) {
                                        clearInterval(interval);
                                        vscode.postMessage(status);
                                        return;
                                    }
                                    const node = document.querySelector('g.node[aria-label="Show symbols in seed0.cpp"]');
                                    if (!selected && node) {
                                        selected = true;
                                        node.dispatchEvent(new MouseEvent('click', { bubbles: true }));
                                    } else if (selected && document.getElementById('title').textContent === 'File: seed0.cpp'
                                        && document.querySelector('#diagram svg')) {
                                        clearInterval(interval);
                                        vscode.postMessage('focused');
                                    }
                                }, 100);
                            </script></body>`));
                        }
                    });
                    return panel;
                }
            });
            await vscode.commands.executeCommand('codescope.exportRelationshipReport');
            assert.ok(panel, 'Expected a webview panel');
            const html = fs.readFileSync(destination, 'utf8');
            assert.ok(assignedHtml.includes('relationship-webview.js'));
            assert.ok(!html.includes('src="https://'));
            assert.ok(html.includes('Content-Security-Policy'));
            assert.ok(html.includes('seed0.cpp'));
            assert.ok(html.includes('Back to project overview'));
            assert.ok(webviewResult);
            assert.strictEqual(await webviewResult, 'focused');
        } finally {
            if (messageTimeout) {
                clearTimeout(messageTimeout);
            }
            messageSubscription?.dispose();
            panel?.dispose();
            Object.defineProperty(vscode.window, 'showSaveDialog', saveDescriptor);
            Object.defineProperty(vscode.window, 'createWebviewPanel', panelDescriptor);
        }
    });
});
