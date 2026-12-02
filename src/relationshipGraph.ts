import type { GraphEdge, GraphNode, GraphSnapshot } from './relationshipReport';

export function focusedFileGraph(graph: GraphSnapshot, fileId: string): {
    file: GraphNode;
    nodes: GraphNode[];
    edges: GraphEdge[];
} {
    const file = graph.nodes.find(node => node.id === fileId && node.type === 'FILE');
    if (!file) {
        throw new Error('The selected file is not in the indexed graph.');
    }
    const symbols = graph.nodes.filter(node => node.type === 'SYMBOL');
    const selected = new Set(symbols.filter(node => node.path === file.path).map(node => node.id));
    const symbolIds = new Set(symbols.map(node => node.id));
    const edges = graph.edges.filter(edge =>
        symbolIds.has(edge.sourceId) && symbolIds.has(edge.targetId) &&
        (selected.has(edge.sourceId) || selected.has(edge.targetId))
    );
    const visible = new Set(selected);
    for (const edge of edges) {
        visible.add(edge.sourceId);
        visible.add(edge.targetId);
    }
    return { file, nodes: symbols.filter(node => visible.has(node.id)), edges };
}
