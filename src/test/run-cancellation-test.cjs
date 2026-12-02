const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

const root = fs.mkdtempSync(path.join(fs.realpathSync(os.tmpdir()), 'codescope-cancellation-'));
const workspace = path.join(root, 'workspace');
const suite = process.argv[2] || 'VS Code cancellation and watcher recovery';

try {
    fs.mkdirSync(workspace);
    fs.writeFileSync(path.join(workspace, '.codescope-test-fixture'), 'CodeScope cancellation fixture\n', { flag: 'wx' });
    const fileCount = suite === 'Interactive relationship export' ? 3 : 800;
    for (let i = 0; i < fileCount; i++) {
        fs.writeFileSync(path.join(workspace, `seed${i}.cpp`), `int seed${i}() { return ${i}; }\n`, { flag: 'wx' });
    }

    const cli = path.join(path.dirname(require.resolve('@vscode/test-cli')), 'bin.mjs');
    const result = spawnSync(process.execPath, [cli, '--grep', suite], {
        stdio: 'inherit',
        env: {
            ...process.env,
            CODESCOPE_TEST_WORKSPACE: workspace,
            CODESCOPE_TEST_PROFILE: path.join(root, 'profile')
        },
        timeout: 180000
    });
    if (result.error || result.status !== 0) {
        throw new Error(`Isolated extension integration test failed: ${result.error || `exit ${result.status}`}`);
    }
} finally {
    if (path.dirname(root) !== fs.realpathSync(os.tmpdir()) ||
        !path.basename(root).startsWith('codescope-cancellation-')) {
        throw new Error('Refusing to remove unexpected test directory');
    }
    fs.rmSync(root, { recursive: true, maxRetries: 10, retryDelay: 500 });
}
