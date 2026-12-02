const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

const engine = process.argv[2] && path.resolve(process.argv[2]);
const count = process.argv[3] === undefined ? 1000 : Number(process.argv[3]);
if (!engine || !fs.existsSync(engine) || !Number.isInteger(count) || count < 2 || count > 5000 ||
    process.argv.length > 4) {
    console.error('Usage: node engine\\tests\\benchmark_workspace.cjs <engine-executable> [file-count: 2-5000]');
    process.exit(1);
}

const tempRoot = fs.realpathSync(os.tmpdir());
const workspace = fs.mkdtempSync(path.join(tempRoot, 'codescope-benchmark-'));
const source = path.join(workspace, 'src');
const fileName = i => `file${String(i).padStart(5, '0')}.cpp`;
const fileContent = (i, changed = false) =>
    `${i + 1 < count ? `#include "${fileName(i + 1)}"\n` : ''}` +
    `int ${changed ? 'changed' : 'symbol'}${i}() { return ${i}; }\n`;

function run(name, args, validate) {
    const start = process.hrtime.bigint();
    const result = spawnSync(engine, args, {
        encoding: 'utf8',
        maxBuffer: 64 * 1024 * 1024,
        timeout: 300000
    });
    const elapsedMs = Math.round(Number(process.hrtime.bigint() - start) / 1e6);
    if (result.error || result.status !== 0) {
        throw new Error(`${name} failed: ${result.error || `exit ${result.status}`}\n${result.stderr}`);
    }
    let output;
    try {
        output = JSON.parse(result.stdout);
    } catch (error) {
        throw new Error(`${name} returned invalid JSON: ${error.message}`);
    }
    validate(output);
    console.log(JSON.stringify({ operation: name, elapsedMs }));
}

function checkScan(incremental) {
    return output => {
        assert.equal(output.status, 'completed_clean');
        assert.equal(output.totalFiles, count);
        assert.equal(output.incremental, incremental);
        assert.equal(output.incrementalFallback, false);
    };
}

try {
    fs.mkdirSync(source);
    for (let i = 0; i < count; i++) {
        fs.writeFileSync(path.join(source, fileName(i)), fileContent(i));
    }
    console.log(JSON.stringify({
        fileCount: count,
        platform: os.platform(),
        architecture: os.arch(),
        cpu: os.cpus()[0].model.trim()
    }));
    run('initial', [workspace], checkScan(false));
    run('unchanged', [workspace], checkScan(false));
    run('verify-hashes', ['--verify-hashes', workspace], checkScan(false));
    fs.writeFileSync(path.join(source, fileName(0)), fileContent(0, true));
    run('incremental', ['--incremental', workspace, `src/${fileName(0)}`], checkScan(true));
    run('explore', ['--explore', workspace], output => {
        assert.equal(output.files.length, count);
        assert.equal(output.symbols.length, count);
        assert(output.symbols.some(symbol => symbol.qualifiedName === 'changed0'));
        assert(!output.symbols.some(symbol => symbol.qualifiedName === 'symbol0'));
    });
    run('graph-traverse', [
        '--graph-traverse', workspace, `file:src/${fileName(0)}`, 'outgoing',
        String(count), String(count + 1), String(3 * count + 1), 'FILE', 'INCLUDES'
    ], output => {
        assert.equal(output.status, 'ok');
        assert.equal(output.truncated, false);
        assert.equal(output.nodes.length, count);
        assert.equal(output.edges.length, count - 1);
        assert(output.nodes.some(node => node.id === `file:src/${fileName(count - 1)}`));
    });
} finally {
    if (path.dirname(workspace) !== tempRoot ||
        !path.basename(workspace).startsWith('codescope-benchmark-')) {
        throw new Error('Refusing to remove unexpected benchmark directory');
    }
    fs.rmSync(workspace, { recursive: true });
}
