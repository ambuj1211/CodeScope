export type AnalysisOutcome = 'success' | 'failed' | 'busy';

export class WatcherScheduler {
    private readonly pending = new Set<string>();
    private timer: NodeJS.Timeout | undefined;
    private running = false;
    private generation = 0;
    private disposed = false;

    constructor(
        private readonly isAnalysisActive: () => boolean,
        private readonly runAnalysis: () => Promise<AnalysisOutcome>,
        private readonly onFailure: (error?: unknown) => void,
        private readonly debounceMs = 750
    ) {}

    add(relativePath: string): void {
        if (this.disposed) {
            return;
        }
        this.pending.add(relativePath);
        this.schedule();
    }

    analysisFinished(): void {
        if (!this.disposed && !this.running && this.pending.size > 0) {
            this.schedule();
        }
    }

    private schedule(): void {
        if (this.timer) {
            clearTimeout(this.timer);
        }
        this.timer = setTimeout(() => {
            this.timer = undefined;
            void this.flush();
        }, this.debounceMs);
    }

    async flush(): Promise<void> {
        if (this.timer) {
            clearTimeout(this.timer);
            this.timer = undefined;
        }
        if (this.disposed || this.running || this.isAnalysisActive() || this.pending.size === 0) {
            return;
        }

        const generation = this.generation;
        const paths = [...this.pending];
        this.pending.clear();
        this.running = true;
        let outcome: AnalysisOutcome = 'failed';
        let failure: unknown;
        try {
            outcome = await this.runAnalysis();
        } catch (error) {
            failure = error;
        } finally {
            this.running = false;
        }

        if (this.disposed) {
            return;
        }
        if (generation !== this.generation) {
            this.analysisFinished();
            return;
        }
        if (outcome !== 'success') {
            if (this.timer) {
                clearTimeout(this.timer);
                this.timer = undefined;
            }
            for (const relativePath of paths) {
                this.pending.add(relativePath);
            }
            if (outcome === 'busy') {
                if (!this.isAnalysisActive()) {
                    this.schedule();
                }
            } else {
                this.onFailure(failure);
            }
        } else if (this.pending.size > 0) {
            this.schedule();
        }
    }

    reset(): void {
        this.generation++;
        this.pending.clear();
        if (this.timer) {
            clearTimeout(this.timer);
            this.timer = undefined;
        }
    }

    dispose(): void {
        this.reset();
        this.disposed = true;
    }
}
