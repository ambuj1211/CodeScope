const fs = require('node:fs');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

if (process.platform !== 'win32' || process.arch !== 'x64') {
    throw new Error('The CodeScope release build currently requires Windows x64.');
}

const root = path.resolve(__dirname, '..');
const build = path.join(root, 'engine', 'build');
const result = spawnSync('cmake', ['--build', build, '--config', 'Release', '--target', 'codescope-engine'], {
    cwd: root,
    stdio: 'inherit'
});
if (result.error || result.status !== 0) {
    throw new Error(`Release engine build failed: ${result.error || `exit ${result.status}`}`);
}

const destination = path.join(build, 'Release');
for (const name of ['sqlite3.dll', 'libcrypto-3-x64.dll']) {
    fs.copyFileSync(path.join(root, 'vcpkg_installed', 'x64-windows', 'bin', name), path.join(destination, name));
}
for (const relativePath of [
    'engine/build/Release/codescope-engine.exe',
    'dist/extension.js',
    'dist/relationship-webview.js',
    'dist/relationship-licenses.txt',
    'vcpkg_installed/x64-windows/share/openssl/copyright',
    'vcpkg_installed/x64-windows/share/sqlite3/copyright',
    'vcpkg_installed/x64-windows/share/tree-sitter/copyright'
]) {
    if (!fs.statSync(path.join(root, relativePath)).isFile()) {
        throw new Error(`Missing release file: ${relativePath}`);
    }
}
