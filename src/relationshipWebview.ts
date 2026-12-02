import { focusedFileGraph } from './relationshipGraph';
import type { Dependency, GraphNode, GraphSnapshot } from './relationshipReport';

interface VisualizationData {
    projectName: string;
    graph: GraphSnapshot;
    overview: { nodes: GraphNode[]; edges: Dependency[] };
}

const dataElement = document.getElementById('graph-data');
const title = document.getElementById('title');
const status = document.getElementById('status');
const diagram = document.getElementById('diagram');
const back = document.getElementById('back');
if (!dataElement || !title || !status || !diagram || !(back instanceof HTMLButtonElement)) {
    throw new Error('Relationship visualization is missing required elements.');
}
const data = JSON.parse(dataElement.textContent ?? '') as VisualizationData;
const mermaid = import('mermaid').then(module => module.default);

function label(value: string): string {
    return Array.from(value.replace(/[\u0000-\u001f\u007f]/g, ' '), character =>
        /[\p{L}\p{N} ]/u.test(character) ? character : `#${character.codePointAt(0)};`
    ).join('');
}

let renderId = 0;
async function render(fileId?: string): Promise<void> {
    if (!title || !status || !diagram || !(back instanceof HTMLButtonElement)) {
        throw new Error('Relationship visualization is missing required elements.');
    }
    const generation = ++renderId;
    try {
        const focus = fileId ? focusedFileGraph(data.graph, fileId) : undefined;
        const view = focus ?? data.overview;
        title.textContent = focus ? `File: ${focus.file.path}` : `${data.projectName} - Project Overview`;
        back.hidden = !focus;
        status.textContent = focus
            ? 'Showing symbols in this file and directly connected external symbols.'
            : 'Select a file to see its symbols and direct external connections.';
        diagram.replaceChildren();
        if (view.nodes.length === 0) {
            status.textContent = focus ? 'No indexed symbols in this file.' : 'No indexed files or build targets.';
            return;
        }
        const aliases = new Map(view.nodes.map((node, index) => [node.id, `n${index}`]));
        const lines = ['flowchart LR'];
        for (const node of view.nodes) {
            const text = node.type === 'FILE' ? node.path
                : node.type === 'BUILD_TARGET' ? `${node.kind} target: ${node.label} (${node.path})`
                    : `${node.label} (${node.path})`;
            lines.push(`${aliases.get(node.id)}["${label(text)}"]`);
        }
        for (const edge of view.edges) {
            lines.push(`${aliases.get(edge.sourceId)} -->|${label(edge.kind)}| ${aliases.get(edge.targetId)}`);
        }
        const definition = lines.join('\n');
        const renderer = await mermaid;
        renderer.initialize({
            startOnLoad: false,
            securityLevel: 'strict',
            flowchart: { htmlLabels: false },
            maxEdges: Math.max(500, view.edges.length),
            maxTextSize: Math.max(50000, definition.length + 1)
        });
        const result = await renderer.render(`codescope-graph-${generation}`, definition);
        if (generation !== renderId) {
            return;
        }
        diagram.innerHTML = result.svg;
        if (!focus) {
            for (const node of view.nodes.filter(item => item.type === 'FILE')) {
                const alias = aliases.get(node.id);
                const element = diagram.querySelector<SVGGElement>(
                    `g.node[id^="codescope-graph-${generation}-flowchart-${alias}-"]`
                );
                if (!element) {
                    throw new Error(`Could not make indexed file selectable: ${node.path}`);
                }
                element.setAttribute('role', 'button');
                element.setAttribute('tabindex', '0');
                element.setAttribute('aria-label', `Show symbols in ${node.path}`);
                element.addEventListener('click', () => { void render(node.id); });
                element.addEventListener('keydown', event => {
                    if (event.key === 'Enter' || event.key === ' ') {
                        event.preventDefault();
                        void render(node.id);
                    }
                });
            }
        }
    } catch (error) {
        if (generation === renderId) {
            diagram.replaceChildren();
            status.textContent = `Unable to render the dependency diagram: ${String(error)}`;
        }
    }
}
back.addEventListener('click', () => { void render(); });
void render();
