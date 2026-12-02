import * as vscode from 'vscode';
import { spawn } from 'child_process';

export interface ImpactNode {
    id: string;
    type: string;
    kind: string;
    label: string;
    path: string;
    depth: number;
}

export interface ImpactEdge {
    id: string;
    kind: string;
    sourceId: string;
    targetId: string;
}

export interface ImpactEvidence {
    status: string;
    scope: string;
    analysisRunStatus: string;
    unparsedSourceFiles: number;
    unresolvedFileDependencies: number;
    unresolvedBuildTargetSources: number;
    unresolvedProcessFileAccesses: number;
    callSiteResolutionUnavailable: number;
    inheritanceResolutionUnavailable: number;
    symbolReferenceResolutionUnavailable: number;
    unclassifiedEdgeKinds: boolean;
}

export interface ImpactTargetPath {
    targetId: string;
    depth: number;
    nodes: Array<Omit<ImpactNode, 'depth'>>;
    edges: ImpactEdge[];
}

export interface ImpactProcessPath {
    launchId: string;
    accessId: string | null;
    fileId: string | null;
    fileResolution: string;
    nodes: Array<Omit<ImpactNode, 'depth'>>;
    edges: ImpactEdge[];
}

export interface ImpactReport {
    status: string;
    root: string;
    profile: string;
    truncated: boolean;
    evidence: ImpactEvidence;
    direct: ImpactNode[];
    indirect: ImpactNode[];
    edges: ImpactEdge[];
    targetPaths: ImpactTargetPath[];
    processPaths: ImpactProcessPath[];
}

export class ImpactItem extends vscode.TreeItem {
    constructor(
        label: string,
        contextValue: string,
        collapsibleState = vscode.TreeItemCollapsibleState.None
    ) {
        super(label, collapsibleState);
        this.contextValue = contextValue;
    }
}

export class ImpactViewProvider
implements vscode.TreeDataProvider<ImpactItem>, vscode.Disposable {
    private report: ImpactReport | undefined;
    private readonly emitter =
        new vscode.EventEmitter<ImpactItem | undefined>();
    readonly onDidChangeTreeData = this.emitter.event;

    constructor(private readonly getEnginePath: () => string | undefined) {}

    getTreeItem(element: ImpactItem): vscode.TreeItem {
        return element;
    }

    getChildren(element?: ImpactItem): ImpactItem[] {
        if (!element) {
            if (!this.report) {
                const prompt = new ImpactItem(
                    'Select a file or symbol to analyze',
                    'impact-prompt'
                );
                prompt.command = {
                    command: 'codescope.analyzeImpact',
                    title: 'Analyze Impact'
                };
                return [prompt];
            }

            const status = new ImpactItem(
                this.report.status === 'ok'
                    ? 'Impact analysis'
                    : `Impact status: ${this.report.status}`,
                'impact-status'
            );
            status.description =
                `${this.report.profile}${this.report.truncated ? ' · truncated' : ''}`;

            const evidence = new ImpactItem(
                `Evidence: ${this.report.evidence.status}`,
                'impact-evidence',
                vscode.TreeItemCollapsibleState.Collapsed
            );
            evidence.description = this.report.evidence.analysisRunStatus;

            const direct = new ImpactItem(
                'Direct dependents',
                'impact-direct',
                vscode.TreeItemCollapsibleState.Collapsed
            );
            direct.description = String(this.report.direct.length);

            const indirect = new ImpactItem(
                'Indirect dependents',
                'impact-indirect',
                vscode.TreeItemCollapsibleState.Collapsed
            );
            indirect.description = String(this.report.indirect.length);

            const relationships = new ImpactItem(
                'Relationship evidence',
                'impact-edges',
                vscode.TreeItemCollapsibleState.Collapsed
            );
            relationships.description = String(this.report.edges.length);

            const items = [status, evidence, direct, indirect, relationships];
            if (this.report.targetPaths.length > 0) {
                const targets = new ImpactItem(
                    'Affected CMake targets',
                    'impact-targets',
                    vscode.TreeItemCollapsibleState.Collapsed
                );
                targets.description = String(this.report.targetPaths.length);
                items.push(targets);
            }
            if (this.report.processPaths.length > 0) {
                const processes = new ImpactItem(
                    'Process impact paths',
                    'impact-processes',
                    vscode.TreeItemCollapsibleState.Collapsed
                );
                processes.description = String(this.report.processPaths.length);
                items.push(processes);
            }
            return items;
        }

        if (element.contextValue === 'impact-evidence') {
            const evidence = this.report?.evidence;
            if (!evidence) {
                return [];
            }
            return [
                ['Analysis run', evidence.analysisRunStatus],
                ['Unparsed source files', String(evidence.unparsedSourceFiles)],
                ['Unresolved file dependencies', String(evidence.unresolvedFileDependencies)],
                ['Unresolved CMake sources', String(evidence.unresolvedBuildTargetSources)],
                ['Unresolved process file accesses', String(evidence.unresolvedProcessFileAccesses)],
                ['Unavailable call sites', String(evidence.callSiteResolutionUnavailable)],
                ['Unavailable inheritance sites', String(evidence.inheritanceResolutionUnavailable)],
                ['Unavailable reference sites', String(evidence.symbolReferenceResolutionUnavailable)]
            ].map(([label, count]) => {
                const item = new ImpactItem(label, 'evidence-detail');
                item.description = count;
                return item;
            });
        }

        if (
            element.contextValue === 'impact-direct' ||
            element.contextValue === 'impact-indirect'
        ) {
            const nodes =
                element.contextValue === 'impact-direct'
                    ? this.report?.direct ?? []
                    : this.report?.indirect ?? [];
            return nodes.map(node => this.nodeItem(node));
        }

        if (element.contextValue === 'impact-targets') {
            return (this.report?.targetPaths ?? []).map(path => {
                const item = new ImpactItem(
                    path.targetId,
                    'impact-target'
                );
                item.description = `depth ${path.depth} · ${path.nodes.length} nodes`;
                item.tooltip = path.nodes.map(node => node.label).join(' -> ');
                return item;
            });
        }

        if (element.contextValue === 'impact-processes') {
            return (this.report?.processPaths ?? []).map(path => {
                const item = new ImpactItem(
                    path.launchId,
                    'impact-process'
                );
                item.description =
                    `${path.fileResolution}${path.accessId ? ` · ${path.accessId}` : ''}`;
                item.tooltip = path.nodes.map(node => node.label).join(' -> ');
                return item;
            });
        }

        if (element.contextValue === 'impact-edges') {
            return (this.report?.edges ?? []).map(edge => {
                const item = new ImpactItem(
                    edge.kind,
                    'impact-edge'
                );
                item.description = `${edge.sourceId} -> ${edge.targetId}`;
                item.tooltip = edge.id;
                return item;
            });
        }

        return [];
    }

    private nodeItem(node: ImpactNode): ImpactItem {
        const item = new ImpactItem(
            node.label,
            'impact-node',
            node.path
                ? vscode.TreeItemCollapsibleState.None
                : vscode.TreeItemCollapsibleState.None
        );
        item.description =
            `${node.type}${node.kind ? ` · ${node.kind}` : ''} · depth ${node.depth}`;
        item.tooltip = node.path
            ? `${node.label}\n${node.path}`
            : node.id;
        if (node.path) {
            item.command = {
                command: 'codescope.openExplorerLocation',
                title: 'Open Impacted Entity',
                arguments: [node.path, 1, 1]
            };
        }
        return item;
    }

    clear(): void {
        this.report = undefined;
        this.emitter.fire(undefined);
    }

    async refresh(
        workspacePath: string,
        rootId: string,
        profile: string
    ): Promise<void> {
        const enginePath = this.getEnginePath();
        if (!enginePath) {
            throw new Error('CodeScope engine not found');
        }
        this.report = await new Promise<ImpactReport>((resolve, reject) => {
            const child = spawn(
                enginePath,
                [
                    '--graph-impact',
                    workspacePath,
                    rootId,
                    profile,
                    '6',
                    '500',
                    '1000'
                ],
                { cwd: workspacePath, windowsHide: true }
            );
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
                    resolve(parseImpactReport(JSON.parse(stdout) as unknown));
                } catch (error) {
                    reject(error);
                }
            });
        });
        this.emitter.fire(undefined);
    }

    dispose(): void {
        this.emitter.dispose();
    }
}

export function parseImpactReport(value: unknown): ImpactReport {
    if (typeof value !== 'object' || value === null) {
        throw new Error('impact result is not an object');
    }
    const report = value as Record<string, unknown>;
    if (
        report.query !== 'graph-impact' ||
        typeof report.status !== 'string' ||
        typeof report.root !== 'string' ||
        typeof report.profile !== 'string' ||
        typeof report.truncated !== 'boolean' ||
        typeof report.evidence !== 'object' ||
        report.evidence === null ||
        !Array.isArray(report.direct) ||
        !Array.isArray(report.indirect) ||
        !Array.isArray(report.edges)
    ) {
        throw new Error('impact result has an invalid response');
    }

    const evidenceValue = report.evidence as Record<string, unknown>;
    const evidenceFields = [
        'analysisRunStatus',
        'scope',
        'status'
    ];
    if (evidenceFields.some(field => typeof evidenceValue[field] !== 'string')) {
        throw new Error('impact evidence has invalid text fields');
    }
    const countFields = [
        'unparsedSourceFiles',
        'unresolvedFileDependencies',
        'unresolvedBuildTargetSources',
        'unresolvedProcessFileAccesses',
        'callSiteResolutionUnavailable',
        'inheritanceResolutionUnavailable',
        'symbolReferenceResolutionUnavailable'
    ];
    if (
        countFields.some(field => typeof evidenceValue[field] !== 'number') ||
        typeof evidenceValue.unclassifiedEdgeKinds !== 'boolean'
    ) {
        throw new Error('impact evidence has invalid counts');
    }

    const evidence = evidenceValue as unknown as ImpactEvidence;
    const direct = report.direct as ImpactNode[];
    const indirect = report.indirect as ImpactNode[];
    const edges = report.edges as ImpactEdge[];
    const targetPaths = Array.isArray(report.targetPaths)
        ? report.targetPaths as ImpactTargetPath[]
        : [];
    const processPaths = Array.isArray(report.processPaths)
        ? report.processPaths as ImpactProcessPath[]
        : [];

    return {
        status: report.status,
        root: report.root,
        profile: report.profile,
        truncated: report.truncated,
        evidence,
        direct,
        indirect,
        edges,
        targetPaths,
        processPaths
    };
}
