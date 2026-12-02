import * as vscode from 'vscode';

export interface AnalysisSummary {
    project: string;
    totalFiles: number;
    unknownFiles: number;
    languages: Record<string, number>;
    status?: 'completed_clean' | 'completed_with_errors';
    indexingWarnings?: number;
    incremental?: boolean;
    affectedFiles?: number;
}

export class ProjectOverviewItem extends vscode.TreeItem {
    constructor(
        label: string,
        contextValue: string,
        collapsibleState = vscode.TreeItemCollapsibleState.None
    ) {
        super(label, collapsibleState);
        this.contextValue = contextValue;
    }
}

export class ProjectOverviewProvider
implements vscode.TreeDataProvider<ProjectOverviewItem>, vscode.Disposable {
    private summary: AnalysisSummary | undefined;
    private readonly treeChangeEmitter =
        new vscode.EventEmitter<ProjectOverviewItem | undefined>();

    readonly onDidChangeTreeData = this.treeChangeEmitter.event;

    getTreeItem(element: ProjectOverviewItem): vscode.TreeItem {
        return element;
    }

    getChildren(element?: ProjectOverviewItem): ProjectOverviewItem[] {
        if (element?.contextValue === 'languages') {
            return Object.entries(this.summary?.languages ?? {})
                .sort(([left], [right]) => {
                    if (left < right) {
                        return -1;
                    }
                    return left > right ? 1 : 0;
                })
                .map(([language, count]) => {
                    const item = new ProjectOverviewItem(language, 'language');
                    item.description = String(count);
                    return item;
                });
        }

        if (element) {
            return [];
        }

        if (!this.summary) {
            const prompt = new ProjectOverviewItem(
                'Run CodeScope: Analyze Workspace',
                'analyze-prompt'
            );
            prompt.command = {
                command: 'codescope.analyzeWorkspace',
                title: 'Analyze Workspace'
            };
            return [prompt];
        }

        const languageCount = Object.keys(this.summary.languages).length;
        const files = new ProjectOverviewItem('Files', 'file-summary');
        files.description =
            `${this.summary.totalFiles} total, ` +
            `${this.summary.unknownFiles} unknown`;

        const languages = new ProjectOverviewItem(
            'Languages',
            'languages',
            vscode.TreeItemCollapsibleState.Expanded
        );
        languages.description = String(languageCount);

        return [
            new ProjectOverviewItem(this.summary.project, 'project'),
            files,
            languages
        ];
    }

    update(summary: AnalysisSummary): void {
        this.summary = summary;
        this.treeChangeEmitter.fire(undefined);
    }

    clear(): void {
        this.summary = undefined;
        this.treeChangeEmitter.fire(undefined);
    }

    dispose(): void {
        this.treeChangeEmitter.dispose();
    }
}
