import type { NitroDiagnosticEvent, NitroDiagnosticsStats, UniwindEngineSpec } from '../specs/UniwindEngine.nitro'

export enum DiagnosticEventKind {
    Mount = 0,
    Unmount = 1,
    ShadowCommit = 2,
    CommitBranch = 3,
    GroupPropagate = 4,
    FrozenDefer = 5,
    FrozenFlush = 6,
    ThemeTransition = 7,
    InsetsUpdate = 8,
    DefaultStyleApply = 9,
}

const EVENT_LABELS: Record<DiagnosticEventKind, string> = {
    [DiagnosticEventKind.Mount]: 'MOUNT',
    [DiagnosticEventKind.Unmount]: 'UNMOUNT',
    [DiagnosticEventKind.ShadowCommit]: 'SHADOW_COMMIT',
    [DiagnosticEventKind.CommitBranch]: 'COMMIT_BRANCH',
    [DiagnosticEventKind.GroupPropagate]: 'GROUP_PROPAGATE',
    [DiagnosticEventKind.FrozenDefer]: 'FROZEN_DEFER',
    [DiagnosticEventKind.FrozenFlush]: 'FROZEN_FLUSH',
    [DiagnosticEventKind.ThemeTransition]: 'THEME_TRANSITION',
    [DiagnosticEventKind.InsetsUpdate]: 'INSETS_UPDATE',
    [DiagnosticEventKind.DefaultStyleApply]: 'DEFAULT_STYLE_APPLY',
}

export type DiagnosticsListener = (event: NitroDiagnosticEvent) => void

export class UniwindDiagnosticsController {
    private listeners = new Set<DiagnosticsListener>()
    private getEngine: () => UniwindEngineSpec

    constructor(getEngine: () => UniwindEngineSpec) {
        this.getEngine = getEngine
    }

    setEnabled(enabled: boolean): void {
        this.getEngine().setDiagnosticsEnabled(enabled)
    }

    getStats(): NitroDiagnosticsStats {
        return this.getEngine().getDiagnosticsStats()
    }

    drainEvents(maxCount = 128): Array<NitroDiagnosticEvent> {
        return this.getEngine().drainDiagnosticEvents(maxCount)
    }

    reset(): void {
        this.getEngine().resetDiagnostics()
    }

    subscribe(listener: DiagnosticsListener): () => void {
        this.listeners.add(listener)
        return () => {
            this.listeners.delete(listener)
        }
    }

    emitLocal(event: NitroDiagnosticEvent): void {
        for (const listener of this.listeners) {
            listener(event)
        }
    }

    formatEvent(event: NitroDiagnosticEvent): string {
        const label = EVENT_LABELS[event.kind as DiagnosticEventKind] ?? `EVENT_${event.kind}`
        return `[Uniwind ShadowTree] ${label} tag=${event.tag} affected=${event.nodesAffected} duration=${event.durationUs}us depMask=0x${event.depMask.toString(16)}`
    }

    formatSummary(): string {
        const s = this.getStats()
        return [
            `Uniwind ShadowTree Diagnostics:`,
            `  Active Nodes        : ${s.activeNodes} (Frozen: ${s.frozenNodes})`,
            `  Shadow Commits      : ${s.totalShadowCommits}`,
            `  Nodes Mutated       : ${s.totalNodesUpdated}`,
            `  Re-renders Avoided  : ${s.totalRerendersAvoided}`,
            `  Group Propagations  : ${s.totalGroupPropagations}`,
            `  Frozen Defer/Flush  : ${s.totalFrozenDefers} / ${s.totalFrozenFlushes}`,
            `  Last / Peak Commit  : ${s.lastCommitDurationUs}us / ${s.peakCommitDurationUs}us`,
        ].join('\n')
    }
}
