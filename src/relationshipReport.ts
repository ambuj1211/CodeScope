import { spawn } from 'child_process';

export interface GraphNode {
    id: string;
    type: string;
    kind: string;
    label: string;
    path: string;
}

export interface GraphEdge {
    id: string;
    kind: string;
    sourceId: string;
    targetId: string;
}

export interface GraphSnapshot {
    nodes: GraphNode[];
    edges: GraphEdge[];
}

function stringRecord(value: unknown, fields: string[]): Record<string, string> {
    if (typeof value !== 'object' || value === null || Array.isArray(value)) {
        throw new Error('Invalid graph record');
    }
    const record = value as Record<string, unknown>;
    const result: Record<string, string> = {};
    for (const field of fields) {
        if (typeof record[field] !== 'string') {
            throw new Error(`Invalid graph field: ${field}`);
        }
        result[field] = record[field];
    }
    return result;
}

export function parseGraphSnapshot(value: unknown): GraphSnapshot {
    if (typeof value !== 'object' || value === null || Array.isArray(value)) {
        throw new Error('Invalid graph snapshot');
    }
    const response = value as Record<string, unknown>;
    if (response.query !== 'graph-snapshot' || response.status !== 'ok' ||
        !Number.isSafeInteger(response.projectId) || Number(response.projectId) <= 0 ||
        !Array.isArray(response.nodes) || !Array.isArray(response.edges)) {
        throw new Error('Invalid graph snapshot response');
    }
    const nodes = response.nodes.map((item: unknown) => {
        const node = stringRecord(item, ['id', 'type', 'kind', 'label', 'path']);
        return { id: node.id, type: node.type, kind: node.kind, label: node.label, path: node.path };
    });
    const edges = response.edges.map((item: unknown) => {
        const edge = stringRecord(item, ['id', 'kind', 'sourceId', 'targetId']);
        return { id: edge.id, kind: edge.kind, sourceId: edge.sourceId, targetId: edge.targetId };
    });
    const nodeIds = new Set(nodes.map(node => node.id));
    const edgeIds = new Set(edges.map(edge => edge.id));
    if (nodeIds.size !== nodes.length || nodeIds.has('') ||
        edgeIds.size !== edges.length || edgeIds.has('') ||
        edges.some(edge => !nodeIds.has(edge.sourceId) || !nodeIds.has(edge.targetId))) {
        throw new Error('Graph snapshot contains duplicate IDs or missing endpoints');
    }
    return { nodes, edges };
}

export async function loadGraphSnapshot(enginePath: string, workspacePath: string): Promise<GraphSnapshot> {
    return new Promise((resolve, reject) => {
        const child = spawn(enginePath, ['--graph-snapshot', workspacePath], {
            cwd: workspacePath, windowsHide: true
        });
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
                resolve(parseGraphSnapshot(JSON.parse(stdout) as unknown));
            } catch (error) {
                reject(error);
            }
        });
    });
}

function safeText(value: string): string {
    return Array.from(value.replace(/[\u0000-\u001f\u007f]/g, ' '), character =>
        /[\p{L}\p{N} ]/u.test(character)
            ? character
            : `&#${character.codePointAt(0)};`
    ).join('');
}

function mermaidText(value: string): string {
    return safeText(value).replace(/&#(\d+);/g, '#$1;');
}

export interface Dependency {
    sourceId: string;
    targetId: string;
    kind: string;
    evidence: string[];
}

export function projectDependencies(graph: GraphSnapshot): { nodes: GraphNode[]; edges: Dependency[] } {
    const nodes = graph.nodes.filter(node => node.type === 'FILE' || node.type === 'BUILD_TARGET');
    const allNodes = new Map(graph.nodes.map(node => [node.id, node]));
    const filesByPath = new Map(nodes.filter(node => node.type === 'FILE').map(node => [node.path, node]));
    const outgoing = new Map<string, GraphEdge[]>();
    for (const edge of graph.edges) {
        const group = outgoing.get(edge.sourceId) ?? [];
        group.push(edge);
        outgoing.set(edge.sourceId, group);
    }
    const dependencies = new Map<string, Dependency>();
    const add = (sourceId: string, targetId: string, kind: string, evidence: string[]) => {
        if (sourceId === targetId) {
            return;
        }
        const key = JSON.stringify([sourceId, targetId, kind]);
        const dependency = dependencies.get(key);
        if (dependency) {
            dependency.evidence.push(...evidence.filter(id => !dependency.evidence.includes(id)));
        } else {
            dependencies.set(key, { sourceId, targetId, kind, evidence: [...evidence] });
        }
    };
    for (const edge of graph.edges) {
        const source = allNodes.get(edge.sourceId);
        const target = allNodes.get(edge.targetId);
        if (!source || !target) {
            throw new Error('Graph contains a missing endpoint');
        }
        if (source.type === 'FILE' && target.type === 'FILE') {
            add(source.id, target.id, edge.kind, [edge.id]);
        } else if (source.type === 'SYMBOL' && target.type === 'SYMBOL') {
            const sourceFile = filesByPath.get(source.path);
            const targetFile = filesByPath.get(target.path);
            if (sourceFile && targetFile) {
                add(sourceFile.id, targetFile.id, `${edge.kind} via symbols`, [edge.id]);
            }
        } else if (
            (source.type === 'BUILD_TARGET' && target.type === 'BUILD_TARGET_SOURCE' && edge.kind === 'DECLARES_SOURCE') ||
            (source.type === 'FILE' && target.type === 'PROCESS_LAUNCH' && edge.kind === 'DECLARES_PROCESS_LAUNCH') ||
            (source.type === 'FILE' && target.type === 'BUILD_INVOCATION' && edge.kind === 'DECLARES_BUILD_INVOCATION')
        ) {
            for (const next of outgoing.get(target.id) ?? []) {
                const endpoint = allNodes.get(next.targetId);
                if (target.type === 'BUILD_TARGET_SOURCE' && next.kind === 'RESOLVES_TO_FILE' && endpoint?.type === 'FILE') {
                    add(source.id, endpoint.id, 'DECLARES SOURCE', [edge.id, next.id]);
                } else if (target.type === 'PROCESS_LAUNCH' && next.kind === 'LAUNCHES_TARGET' && endpoint?.type === 'BUILD_TARGET') {
                    add(source.id, endpoint.id, 'DECLARES LAUNCH', [edge.id, next.id]);
                } else if (target.type === 'BUILD_INVOCATION' && next.kind === 'ASSOCIATED_WITH_TARGET' && endpoint?.type === 'BUILD_TARGET') {
                    add(source.id, endpoint.id, 'ASSOCIATED BUILD INVOCATION', [edge.id, next.id]);
                }
            }
        }
    }
    return { nodes, edges: [...dependencies.values()] };
}

function renderDiagram(nodes: GraphNode[], edges: Dependency[]): string[] {
    const lines = ['```mermaid', 'flowchart LR'];
    const ids = new Map<string, string>();
    for (const node of nodes) {
        const alias = `n${ids.size}`;
        ids.set(node.id, alias);
        const label = node.type === 'BUILD_TARGET'
            ? `${node.kind} target: ${node.label} (${node.path})`
            : node.path;
        lines.push(`    ${alias}["${mermaidText(label)}"]`);
    }
    for (const edge of edges) {
        const source = ids.get(edge.sourceId);
        const target = ids.get(edge.targetId);
        if (!source || !target) {
            throw new Error('Dependency diagram contains a missing endpoint');
        }
        lines.push(`    ${source} -->|${mermaidText(edge.kind)}| ${target}`);
    }
    lines.push('```', '');
    return lines;
}

export function createRelationshipReport(projectName: string, graph: GraphSnapshot): string {
    const projection = projectDependencies(graph);
    const lines = [
        `# ${safeText(projectName)} - Indexed File and Build Dependencies`,
        '',
        `Indexed files and build targets: ${projection.nodes.length} | Projected relationships: ${projection.edges.length}`,
        '',
        'This report reflects the existing local index at export time, not necessarily the current workspace.',
        'Relationships are statically indexed evidence, not proof of runtime behavior or completeness.',
        'Unresolved relationships are omitted. Run a full analysis before exporting for the most current index.',
        'Same-file symbol relationships are excluded; cross-file symbol relationships are projected to their files.',
        'Build targets are declarations, not proof that an executable or library file exists.',
        'Arrows from targets to files mean the target declares the source. Launch and build-invocation arrows describe recorded declarations.',
        'Python and many other languages do not currently resolve call sites into CALLS edges. Library linking and general cross-language calls are not resolved.',
        '',
        '## Complete dependency diagram',
        '',
        'This diagram includes all indexed files and build targets and all projected dependencies. Large diagrams may exceed the Mermaid renderer limits.',
        ''
    ];
    if (projection.edges.length === 0) {
        lines.push('No indexed inter-file or build-target dependencies were found.', '');
    }
    for (const line of renderDiagram(projection.nodes, projection.edges)) {
        lines.push(line);
    }
    lines.push(
        '## Independent starting files',
        '',
        'Each diagram starts at an indexed file with no incoming projected dependency and follows outgoing arrows. Isolated files appear alone.',
        'Cycles without a starting file and target-only components appear only in the complete diagram.',
        ''
    );
    const incoming = new Set(projection.edges.map(edge => edge.targetId));
    const outgoing = new Map<string, Dependency[]>();
    for (const edge of projection.edges) {
        const group = outgoing.get(edge.sourceId) ?? [];
        group.push(edge);
        outgoing.set(edge.sourceId, group);
    }
    const roots = projection.nodes.filter(node => node.type === 'FILE' && !incoming.has(node.id));
    if (roots.length === 0) {
        lines.push('No independent starting files were found.', '');
    }
    for (const root of roots) {
        const reachable = new Set([root.id]);
        const queue = [root.id];
        for (let index = 0; index < queue.length; index++) {
            for (const edge of outgoing.get(queue[index]) ?? []) {
                if (!reachable.has(edge.targetId)) {
                    reachable.add(edge.targetId);
                    queue.push(edge.targetId);
                }
            }
        }
        lines.push(`### ${safeText(root.path)}`, '');
        for (const line of renderDiagram(
            projection.nodes.filter(node => reachable.has(node.id)),
            projection.edges.filter(edge => reachable.has(edge.sourceId))
        )) {
            lines.push(line);
        }
    }
    lines.push('## Indexed files and build targets', '', '| ID | Type | Kind | Label | Path or declaring configuration |', '| --- | --- | --- | --- | --- |');
    for (const node of projection.nodes) {
        lines.push(`| ${safeText(node.id)} | ${safeText(node.type)} | ${safeText(node.kind)} | ${safeText(node.label)} | ${safeText(node.path)} |`);
    }
    lines.push('', '## Dependency evidence', '', '| Kind | Source ID | Target ID | Indexed edge IDs |', '| --- | --- | --- | --- |');
    for (const edge of projection.edges) {
        lines.push(`| ${safeText(edge.kind)} | ${safeText(edge.sourceId)} | ${safeText(edge.targetId)} | ${edge.evidence.map(safeText).join(', ')} |`);
    }
    lines.push('');
    return lines.join('\n');
}
