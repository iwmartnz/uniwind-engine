// Nitro Modules C++ HybridObject specification for @internal/uniwind-engine.
// Run `npx nitrogen` when regenerating native Swift/Kotlin/C++ Nitro bindings.

export interface NitroSafeAreaInsets {
    top: number
    right: number
    bottom: number
    left: number
    imeBottom: number
}

export interface NitroThemeTransitionOptions {
    preset: number
    durationMs: number
    originX: number
    originY: number
    hasExplicitOrigin: boolean
}

export interface NitroDiagnosticsStats {
    totalMounts: number
    totalUnmounts: number
    totalShadowCommits: number
    totalNodesUpdated: number
    totalRerendersAvoided: number
    totalGroupPropagations: number
    totalFrozenDefers: number
    totalFrozenFlushes: number
    activeNodes: number
    frozenNodes: number
    lastCommitDurationUs: number
    peakCommitDurationUs: number
}

export interface NitroDiagnosticEvent {
    kind: number
    tag: number
    nodesAffected: number
    durationUs: number
    depMask: number
    timestampUs: number
}

export interface UniwindEngineSpec {
    // Lifecycle
    mountNode(
        tag: number,
        surfaceId: number,
        componentType: number,
        className: string,
        stateMask: number,
        scopedTheme: string,
        scopedRtl: number,
        parentGroupTag: number,
        groupName: string,
        isGroupContainer: boolean,
    ): Record<string, unknown>

    unmountNode(tag: number): void
    updateNodeClassName(tag: number, className: string): void
    updateNodeState(tag: number, stateMask: number): void
    setReanimatedOwnedProps(tag: number, propNames: Array<string>): void

    // Group variants (group-active, group-focus, group-disabled)
    setGroupState(groupTag: number, groupMask: number): number

    // Frozen & suspended screens (react-freeze / Suspense / Activity)
    setNodesFrozen(tags: Array<number>, frozen: boolean): void

    // Native zero-JS-roundtrip updates
    setTheme(themeName: string, transition: NitroThemeTransitionOptions): number
    updateInsets(insets: NitroSafeAreaInsets): number
    updateDimensions(width: number, height: number, fontScale: number, pixelRatio: number): number
    setRtl(rtl: boolean): number

    // Default styles for RN components
    registerDefaultStyles(componentType: number, styles: Record<string, unknown>): void

    // Shadow Tree Diagnostics
    setDiagnosticsEnabled(enabled: boolean): void
    getDiagnosticsStats(): NitroDiagnosticsStats
    drainDiagnosticEvents(maxCount: number): Array<NitroDiagnosticEvent>
    resetDiagnostics(): void
}
