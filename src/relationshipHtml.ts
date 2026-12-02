import { randomBytes } from 'crypto';
import type { GraphSnapshot } from './relationshipReport';
import { projectDependencies } from './relationshipReport';

export function createRelationshipHtml(
    projectName: string,
    graph: GraphSnapshot,
    script: string,
    licenses: string,
    scriptUri?: string
): string {
    const nonce = randomBytes(16).toString('base64');
    const data = JSON.stringify({ projectName, graph, overview: projectDependencies(graph) })
        .replace(/[<>&\u2028\u2029]/g, character =>
            `\\u${character.charCodeAt(0).toString(16).padStart(4, '0')}`);
    const scriptTag = scriptUri
        ? `<script nonce="${nonce}" src="${scriptUri.replace(/[&"<>]/g, character =>
            ({ '&': '&amp;', '"': '&quot;', '<': '&lt;', '>': '&gt;' })[character] ?? character)}"></script>`
        : `<script nonce="${nonce}">${script.replace(/<\/script/gi, '<\\/script')}</script>`;
    const safeLicenses = licenses.replace(/[&<>]/g, character =>
        ({ '&': '&amp;', '<': '&lt;', '>': '&gt;' })[character] ?? character);
    return `<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'nonce-${nonce}'; style-src 'unsafe-inline'; img-src data:">
<title>CodeScope Dependency Visualization</title>
<style>
body { font: 14px system-ui, sans-serif; margin: 0; color: var(--vscode-foreground, #24292f); background: var(--vscode-editor-background, #fff); }
header { padding: 16px 24px; border-bottom: 1px solid #8886; }
h1 { margin: 0 0 8px; font-size: 20px; }
p { line-height: 1.5; }
button { cursor: pointer; padding: 7px 12px; }
#status { min-height: 1.5em; }
#diagram { overflow: auto; padding: 24px; }
#diagram svg { max-width: none !important; height: auto; }
#diagram g.node[role="button"] { cursor: pointer; }
#diagram g.node[role="button"]:focus { outline: 2px solid #1877d2; }
.notice { opacity: .8; }
</style>
</head>
<body>
<header>
<h1 id="title"></h1>
<p class="notice">Indexed static evidence only; unresolved or unindexed relationships are omitted. Results may be stale. Targets are declarations, not proof of built binaries.</p>
<button id="back" type="button" hidden>Back to project overview</button>
<p id="status" role="status" aria-live="polite"></p>
</header>
<main id="diagram" aria-label="Dependency diagram"></main>
<details><summary>Third-party licenses</summary><pre>${safeLicenses}</pre></details>
<script id="graph-data" type="application/json">${data}</script>
${scriptTag}
</body>
</html>`;
}
