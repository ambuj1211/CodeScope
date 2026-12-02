import * as assert from 'assert';
import { ProjectOverviewProvider } from '../projectOverview';
import type { AnalysisSummary } from '../projectOverview';
import {
    AnalysisRunGuard,
    parseAnalysisSummary,
    isIgnoredIncrementalPath
} from '../extension';
import {
    parseExplorerData,
    WorkspaceExplorerProvider
} from '../explorer';
import { parseImpactReport } from '../impactView';
import { createRelationshipReport, parseGraphSnapshot } from '../relationshipReport';
import { focusedFileGraph } from '../relationshipGraph';
import { createRelationshipHtml } from '../relationshipHtml';
import { WatcherScheduler } from '../watcherScheduler';
import type { AnalysisOutcome } from '../watcherScheduler';

suite('Watcher scheduling', () => {
    test('automatically schedules retained work when a running analysis finishes', async () => {
        let active = true;
        let started: (() => void) | undefined;
        const runStarted = new Promise<void>(resolve => { started = resolve; });
        const scheduler = new WatcherScheduler(
            () => active,
            async () => { started?.(); return 'success'; },
            () => assert.fail('Unexpected watcher failure'),
            0
        );
        let timeout: NodeJS.Timeout | undefined;
        try {
            scheduler.add('first.cpp');
            await scheduler.flush();
            active = false;
            scheduler.analysisFinished();
            await Promise.race([
                runStarted,
                new Promise<never>((_, reject) => {
                    timeout = setTimeout(() => reject(new Error('Watcher did not resume')), 2000);
                })
            ]);
        } finally {
            if (timeout) {
                clearTimeout(timeout);
            }
            scheduler.dispose();
        }
    });

    test('retries a busy dispatch that finishes before the scheduler sees it', async () => {
        let runs = 0;
        let started: (() => void) | undefined;
        const runStarted = new Promise<void>(resolve => { started = resolve; });
        const scheduler = new WatcherScheduler(
            () => false,
            async () => {
                runs++;
                if (runs === 1) {
                    return 'busy';
                }
                started?.();
                return 'success';
            },
            () => assert.fail('Busy analysis is not a failure'),
            0
        );
        let timeout: NodeJS.Timeout | undefined;
        try {
            scheduler.add('first.cpp');
            await scheduler.flush();
            await Promise.race([
                runStarted,
                new Promise<never>((_, reject) => {
                    timeout = setTimeout(() => reject(new Error('Busy work did not retry')), 2000);
                })
            ]);
            assert.strictEqual(runs, 2);
        } finally {
            if (timeout) {
                clearTimeout(timeout);
            }
            scheduler.dispose();
        }
    });

    test('retains changes during an active analysis and scans after it finishes', async () => {
        let active = true;
        let runs = 0;
        const scheduler = new WatcherScheduler(
            () => active,
            async () => { runs++; return 'success'; },
            () => assert.fail('Unexpected watcher failure'),
            60000
        );
        try {
            scheduler.add('first.cpp');
            await scheduler.flush();
            assert.strictEqual(runs, 0);
            active = false;
            scheduler.analysisFinished();
            await scheduler.flush();
            assert.strictEqual(runs, 1);
            await scheduler.flush();
            assert.strictEqual(runs, 1);
        } finally {
            scheduler.dispose();
        }
    });

    test('runs again for events arriving during a watcher scan', async () => {
        let complete: ((value: AnalysisOutcome) => void) | undefined;
        let runs = 0;
        const scheduler = new WatcherScheduler(
            () => false,
            () => {
                runs++;
                return runs === 1
                    ? new Promise<AnalysisOutcome>(resolve => { complete = resolve; })
                    : Promise.resolve('success');
            },
            () => assert.fail('Unexpected watcher failure'),
            60000
        );
        try {
            scheduler.add('first.cpp');
            const first = scheduler.flush();
            scheduler.add('second.cpp');
            await scheduler.flush();
            assert.strictEqual(runs, 1);
            assert.ok(complete);
            complete('success');
            await first;
            await scheduler.flush();
            assert.strictEqual(runs, 2);
        } finally {
            scheduler.dispose();
        }
    });

    test('retains failed changes for retry without an immediate retry loop', async () => {
        let runs = 0;
        let failures = 0;
        const scheduler = new WatcherScheduler(
            () => false,
            async () => { runs++; return runs > 1 ? 'success' : 'failed'; },
            () => { failures++; },
            60000
        );
        try {
            scheduler.add('first.cpp');
            await scheduler.flush();
            assert.strictEqual(runs, 1);
            assert.strictEqual(failures, 1);
            scheduler.add('second.cpp');
            await scheduler.flush();
            assert.strictEqual(runs, 2);
            await scheduler.flush();
            assert.strictEqual(runs, 2);
        } finally {
            scheduler.dispose();
        }
    });

    test('pauses automatic retries after failure even when new events arrived during the scan', async () => {
        let complete: ((value: AnalysisOutcome) => void) | undefined;
        let runs = 0;
        const scheduler = new WatcherScheduler(
            () => false,
            () => {
                runs++;
                return runs === 1
                    ? new Promise<AnalysisOutcome>(resolve => { complete = resolve; })
                    : Promise.resolve('success');
            },
            () => {},
            0
        );
        try {
            scheduler.add('first.cpp');
            const first = scheduler.flush();
            scheduler.add('second.cpp');
            assert.ok(complete);
            complete('failed');
            await first;
            await new Promise(resolve => setTimeout(resolve, 20));
            assert.strictEqual(runs, 1);
            scheduler.add('third.cpp');
            await scheduler.flush();
            assert.strictEqual(runs, 2);
        } finally {
            scheduler.dispose();
        }
    });

    test('does not requeue an old workspace when its scan finishes after a reset', async () => {
        let complete: ((value: AnalysisOutcome) => void) | undefined;
        let runs = 0;
        let failures = 0;
        const scheduler = new WatcherScheduler(
            () => false,
            () => {
                runs++;
                return runs === 1
                    ? new Promise<AnalysisOutcome>(resolve => { complete = resolve; })
                    : Promise.resolve('success');
            },
            () => { failures++; },
            60000
        );
        try {
            scheduler.add('old.cpp');
            const first = scheduler.flush();
            scheduler.reset();
            scheduler.add('new.cpp');
            assert.ok(complete);
            complete('failed');
            await first;
            await scheduler.flush();
            assert.strictEqual(runs, 2);
            assert.strictEqual(failures, 0);
            await scheduler.flush();
            assert.strictEqual(runs, 2);
        } finally {
            scheduler.dispose();
        }
    });
});

suite('Project overview', () => {
    test('focuses on file symbols and only directly connected external symbols', () => {
        const nodes = [
            { id: 'file:a', type: 'FILE', kind: '', label: 'a', path: 'a.cpp' },
            { id: 'file:b', type: 'FILE', kind: '', label: 'b', path: 'b.cpp' },
            ...[
                ['a1', 'a.cpp'], ['a2', 'a.cpp'], ['isolated', 'a.cpp'],
                ['b1', 'b.cpp'], ['b2', 'b.cpp'], ['c1', 'c.cpp']
            ].map(([id, path]) => ({ id, path, type: 'SYMBOL', kind: 'function', label: id }))
        ];
        const edges = [
            { id: 'inside', kind: 'CALLS', sourceId: 'a1', targetId: 'a2' },
            { id: 'out', kind: 'CALLS', sourceId: 'a1', targetId: 'b1' },
            { id: 'in', kind: 'REFERENCES', sourceId: 'c1', targetId: 'a2' },
            { id: 'unrelated', kind: 'CALLS', sourceId: 'b1', targetId: 'b2' }
        ];
        const focus = focusedFileGraph({ nodes, edges }, 'file:a');
        assert.deepStrictEqual(focus.nodes.map(node => node.id), ['a1', 'a2', 'isolated', 'b1', 'c1']);
        assert.deepStrictEqual(focus.edges.map(edge => edge.id), ['inside', 'out', 'in']);
        assert.throws(() => focusedFileGraph({ nodes, edges }, 'missing'));
        const empty = focusedFileGraph({ nodes, edges }, 'file:b');
        assert.ok(!empty.nodes.some(node => node.id === 'isolated'));
    });

    test('embeds graph data safely in offline HTML', () => {
        const html = createRelationshipHtml('</script><script>alert(1)</script>', {
            nodes: [{ id: 'f', type: 'FILE', kind: '', label: '', path: '</script><img src=x>' }],
            edges: []
        }, 'const value = "</script>";', 'license <text>');
        assert.ok(html.includes('Content-Security-Policy'));
        assert.ok(html.includes("'nonce-"));
        assert.ok(html.includes('\\u003c/script\\u003e'));
        assert.ok(html.includes('<\\/script>'));
        assert.ok(!html.includes('</script><script>alert(1)</script>'));
        assert.ok(!html.includes('</script><img src=x>'));
        assert.ok(html.includes('license &lt;text&gt;'));
    });

    test('projects cross-file, target-source and launch evidence without intra-file symbols', () => {
        const nodes = [
            { id: 'file:a', type: 'FILE', kind: '', label: 'a.cpp', path: 'a.cpp' },
            { id: 'file:b', type: 'FILE', kind: '', label: 'b.cpp', path: 'b.cpp' },
            { id: 'symbol:a', type: 'SYMBOL', kind: 'FUNCTION', label: 'a', path: 'a.cpp' },
            { id: 'symbol:b', type: 'SYMBOL', kind: 'FUNCTION', label: 'b', path: 'b.cpp' },
            { id: 'symbol:c', type: 'SYMBOL', kind: 'FUNCTION', label: 'c', path: 'a.cpp' },
            { id: 'target:exe', type: 'BUILD_TARGET', kind: 'EXECUTABLE', label: 'app', path: 'CMakeLists.txt' },
            { id: 'source:a', type: 'BUILD_TARGET_SOURCE', kind: '', label: 'a.cpp', path: 'a.cpp' },
            { id: 'launch:a', type: 'PROCESS_LAUNCH', kind: '', label: 'app', path: 'a.cpp' }
        ];
        const edges = [
            { id: 'contains', kind: 'CONTAINS', sourceId: 'file:a', targetId: 'symbol:a' },
            { id: 'internal', kind: 'CALLS', sourceId: 'symbol:a', targetId: 'symbol:c' },
            { id: 'cross', kind: 'CALLS', sourceId: 'symbol:a', targetId: 'symbol:b' },
            { id: 'includes', kind: 'INCLUDES', sourceId: 'file:a', targetId: 'file:b' },
            { id: 'declare', kind: 'DECLARES_SOURCE', sourceId: 'target:exe', targetId: 'source:a' },
            { id: 'resolve', kind: 'RESOLVES_TO_FILE', sourceId: 'source:a', targetId: 'file:a' },
            { id: 'launch', kind: 'DECLARES_PROCESS_LAUNCH', sourceId: 'file:b', targetId: 'launch:a' },
            { id: 'launch-target', kind: 'LAUNCHES_TARGET', sourceId: 'launch:a', targetId: 'target:exe' }
        ];
        const snapshot = parseGraphSnapshot({
            query: 'graph-snapshot', status: 'ok', projectId: 1, nodes, edges
        });
        const report = createRelationshipReport('demo', snapshot);
        assert.ok(report.includes('n0 -->|CALLS via symbols| n1'));
        assert.ok(report.includes('n0 -->|INCLUDES| n1'));
        assert.ok(report.includes('DECLARES SOURCE'));
        assert.ok(report.includes('DECLARES LAUNCH'));
        assert.ok(report.includes('EXECUTABLE target#58; app'));
        assert.ok(report.includes('declare, resolve'));
        assert.ok(!report.includes('CONTAINS'));
        assert.ok(!report.includes('symbol&#58;a'));
        assert.ok(!report.includes('| internal |'));
        assert.throws(() => parseGraphSnapshot({
            query: 'graph-snapshot', status: 'ok', projectId: 1, nodes,
            edges: [{ id: 'e', kind: 'CALLS', sourceId: 'missing', targetId: 'symbol:b' }]
        }));
        assert.throws(() => parseGraphSnapshot({
            query: 'graph-snapshot', status: 'ok', projectId: 1, nodes: [nodes[0], nodes[0]], edges: []
        }));
    });

    test('keeps more than 100 edges together and escapes labels', () => {
        const nodes = Array.from({ length: 102 }, (_, index) => ({
            id: `file:${index}`, type: 'FILE', kind: '', label: String(index),
            path: index === 0 ? 'a"]\n```' : `file${index}`
        }));
        const edges = Array.from({ length: 101 }, (_, index) => ({
            id: `edge:${index}`, kind: 'INCLUDES', sourceId: nodes[index].id, targetId: nodes[index + 1].id
        }));
        const report = createRelationshipReport('demo', { nodes, edges });
        const diagrams = [...report.matchAll(/```mermaid\n([\s\S]*?)```/g)].map(match => match[1]);
        assert.strictEqual(diagrams.length, 2);
        assert.strictEqual((diagrams[0].match(/-->/g) ?? []).length, 101);
        assert.strictEqual((diagrams[1].match(/-->/g) ?? []).length, 101);
        assert.ok(report.includes('a#34;#93; #96;#96;#96;'));
        assert.ok(report.includes('edge&#58;100'));
        assert.ok(!report.includes('a"]\n```'));
    });

    test('explains an empty relationship graph', () => {
        const report = createRelationshipReport('empty', { nodes: [], edges: [] });
        assert.ok(report.includes('No indexed inter-file or build-target dependencies were found.'));
        assert.strictEqual((report.match(/```mermaid/g) ?? []).length, 1);
        const isolated = createRelationshipReport('isolated', {
            nodes: [{ id: 'file:a', type: 'FILE', kind: '', label: 'a', path: 'a.cpp' }],
            edges: []
        });
        assert.strictEqual((isolated.match(/```mermaid/g) ?? []).length, 2);
        assert.ok(isolated.includes('n0["a#46;cpp"]'));
        assert.ok(!isolated.includes('-->'));
    });

    test('creates independent root diagrams and handles shared dependencies and cycles', () => {
        const names = ['a', 'b', 'shared', 'isolated', 'cycle1', 'cycle2'];
        const nodes = names.map(name => ({
            id: `file:${name}`, type: 'FILE', kind: '', label: name, path: `${name}.cpp`
        }));
        const edges = [
            { id: 'a-shared', kind: 'INCLUDES', sourceId: 'file:a', targetId: 'file:shared' },
            { id: 'b-shared', kind: 'INCLUDES', sourceId: 'file:b', targetId: 'file:shared' },
            { id: 'cycle-1', kind: 'INCLUDES', sourceId: 'file:cycle1', targetId: 'file:cycle2' },
            { id: 'cycle-2', kind: 'INCLUDES', sourceId: 'file:cycle2', targetId: 'file:cycle1' }
        ];
        const report = createRelationshipReport('demo', { nodes, edges });
        const diagrams = [...report.matchAll(/```mermaid\n([\s\S]*?)```/g)].map(match => match[1]);
        assert.strictEqual(diagrams.length, 4);
        assert.strictEqual((diagrams[0].match(/-->/g) ?? []).length, 4);
        assert.ok(diagrams[1].includes('a#46;cpp') && diagrams[1].includes('shared#46;cpp'));
        assert.ok(!diagrams[1].includes('b#46;cpp'));
        assert.ok(diagrams[2].includes('b#46;cpp') && diagrams[2].includes('shared#46;cpp'));
        assert.ok(diagrams[3].includes('isolated#46;cpp') && !diagrams[3].includes('-->'));
    });

    test('excludes generated and dependency paths from incremental watchers', () => {
        const root = 'E:\\work\\demo';

        assert.strictEqual(
            isIgnoredIncrementalPath(root, 'E:\\work\\demo\\src\\main.cpp'),
            false
        );
        assert.strictEqual(
            isIgnoredIncrementalPath(root, 'E:\\work\\demo\\.codescope\\index.db'),
            true
        );
        assert.strictEqual(
            isIgnoredIncrementalPath(root, 'E:\\work\\demo\\node_modules\\pkg\\index.js'),
            true
        );
        assert.strictEqual(
            isIgnoredIncrementalPath(root, 'E:\\work\\demo\\engine\\build\\main.obj'),
            true
        );
    });

    test('validates graph impact reports', () => {
        const report = parseImpactReport({
            query: 'graph-impact',
            status: 'ok',
            root: 'file:src/main.cpp',
            profile: 'build-targets',
            truncated: false,
            evidence: {
                status: 'no_known_gaps',
                scope: 'project_indexed_static',
                analysisRunStatus: 'completed_clean',
                unparsedSourceFiles: 0,
                unresolvedFileDependencies: 0,
                unresolvedBuildTargetSources: 0,
                unresolvedProcessFileAccesses: 0,
                callSiteResolutionUnavailable: 0,
                inheritanceResolutionUnavailable: 0,
                symbolReferenceResolutionUnavailable: 0,
                unclassifiedEdgeKinds: false
            },
            direct: [],
            indirect: [],
            edges: [],
            targetPaths: []
        });

        assert.strictEqual(report.profile, 'build-targets');
        assert.strictEqual(report.evidence.status, 'no_known_gaps');
        assert.throws(() => parseImpactReport({
            query: 'graph-traverse',
            status: 'ok'
        }));
    });

    test('validates explorer file and symbol records', () => {
        const data = parseExplorerData({
            query: 'explore',
            status: 'ok',
            projectId: 1,
            files: [
                { path: 'src/main.cpp', language: 'C++' }
            ],
            symbols: [{
                id: '1234567890abcdef',
                kind: 'Class',
                name: 'Student',
                qualifiedName: 'Student',
                signature: '',
                isDefinition: true,
                access: 'public',
                startLine: 3,
                startColumn: 0,
                endLine: 8,
                endColumn: 1,
                path: 'src/main.cpp'
            }]
        });

        assert.strictEqual(data.files.length, 1);
        assert.strictEqual(data.symbols.length, 1);
        assert.strictEqual(data.symbols[0].qualifiedName, 'Student');
        assert.throws(() => parseExplorerData({
            query: 'explore',
            status: 'not_found',
            projectId: 1,
            files: [],
            symbols: []
        }));
    });

    test('prevents duplicate analysis runs', () => {
        const guard = new AnalysisRunGuard();

        assert.strictEqual(guard.tryStart(), true);
        assert.strictEqual(guard.isActive, true);
        assert.strictEqual(guard.tryStart(), false);

        guard.finish();
        assert.strictEqual(guard.isActive, false);
        assert.strictEqual(guard.tryStart(), true);
    });

    test('validates engine analysis summaries', () => {
        const summary = parseAnalysisSummary({
            project: 'demo',
            totalFiles: 3,
            unknownFiles: 1,
            languages: { Cpp: 2, Unknown: 1 },
            status: 'completed_clean',
            indexingWarnings: 0
        });

        assert.strictEqual(summary.project, 'demo');
        assert.strictEqual(summary.status, 'completed_clean');
        assert.strictEqual(summary.indexingWarnings, 0);
        assert.throws(() => parseAnalysisSummary({
            project: 'demo',
            totalFiles: 'three',
            unknownFiles: 1,
            languages: {}
        }));
    });
    test('offers an analyze command before a scan completes', () => {
        const provider = new ProjectOverviewProvider();
        const [prompt] = provider.getChildren();

        assert.strictEqual(prompt.contextValue, 'analyze-prompt');
        assert.strictEqual(
            prompt.command?.command,
            'codescope.analyzeWorkspace'
        );
        provider.dispose();
    });

    test('shows file totals and alphabetically ordered language counts', () => {
        const provider = new ProjectOverviewProvider();
        const summary: AnalysisSummary = {
            project: 'demo',
            totalFiles: 12,
            unknownFiles: 2,
            languages: {
                Rust: 3,
                Cpp: 5,
                Python: 2
            }
        };

        provider.update(summary);
        const items = provider.getChildren();
        const languageGroup = items.find(
            item => item.contextValue === 'languages'
        );
        const languages = provider.getChildren(languageGroup);

        assert.deepStrictEqual(items.map(item => item.label), [
            'demo',
            'Files',
            'Languages'
        ]);
        assert.strictEqual(items[1].description, '12 total, 2 unknown');
        assert.deepStrictEqual(
            languages.map(item => [item.label, item.description]),
            [
                ['Cpp', '5'],
                ['Python', '2'],
                ['Rust', '3']
            ]
        );
        provider.dispose();
    });

    test('clears the previous summary when the workspace changes', () => {
        const provider = new ProjectOverviewProvider();
        provider.update({
            project: 'previous',
            totalFiles: 1,
            unknownFiles: 0,
            languages: { Cpp: 1 }
        });

        provider.clear();

        assert.strictEqual(
            provider.getChildren()[0].contextValue,
            'analyze-prompt'
        );
        provider.dispose();
    });
});
