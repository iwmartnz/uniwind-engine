import type {
    NitroDiagnosticEvent,
    NitroDiagnosticsStats,
    NitroSafeAreaInsets,
    NitroThemeTransitionOptions,
    UniwindEngineSpec,
} from '../specs/UniwindEngine.nitro'
import { DiagnosticEventKind, UniwindDiagnosticsController } from './Diagnostics'

export enum ThemeTransitionPreset {
    None = 0,
    Fade = 1,
    Blur = 2,
    SlideLeft = 3,
    SlideRight = 4,
    SlideUp = 5,
    SlideDown = 6,
    CircleTopLeft = 7,
    CircleTopRight = 8,
    CircleBottomLeft = 9,
    CircleBottomRight = 10,
    CircleCenter = 11,
    CircleFromTap = 12,
}

export enum ComponentType {
    Unknown = 0,
    View = 1,
    Text = 2,
    Pressable = 3,
    TextInput = 4,
    ScrollView = 5,
    Image = 6,
    ImageBackground = 7,
    SafeAreaView = 8,
    FlatList = 9,
    SectionList = 10,
    VirtualizedList = 11,
    Switch = 12,
    ActivityIndicator = 13,
    Modal = 14,
    TouchableOpacity = 15,
    TouchableHighlight = 16,
    TouchableWithoutFeedback = 17,
    Button = 18,
    RefreshControl = 19,
    KeyboardAvoidingView = 20,
    InputAccessoryView = 21,
    Custom = 22,
}

export const GroupStateBit = {
    None: 0,
    Active: 1 << 0,
    Focus: 1 << 1,
    Disabled: 1 << 2,
    Hover: 1 << 3,
} as const

export interface ThemeTransitionOptions {
    preset?: ThemeTransitionPreset
    durationMs?: number
    origin?: { x: number; y: number }
}

interface FallbackNode {
    tag: number
    surfaceId: number
    componentType: number
    className: string
    stateMask: number
    groupMask: number
    parentGroupTag: number
    groupName: string
    isGroupContainer: boolean
    isFrozen: boolean
    appliedEpoch: number
    reanimatedOwnedProps: Set<string>
}

/**
 * Pure-TS ShadowTree engine mirror used automatically in Node/Bun/Jest/Web environments
 * when the native Nitro C++ HybridObject isn't linked. Mirrors exact C++ engine semantics.
 */
class FallbackShadowEngine implements UniwindEngineSpec {
    private nodes = new Map<number, FallbackNode>()
    private groupChildren = new Map<number, Set<number>>()
    private defaultStyles = new Map<number, Record<string, unknown>>()
    private currentTheme = 'light'
    private epoch = 1
    private insets: NitroSafeAreaInsets = { top: 0, right: 0, bottom: 0, left: 0, imeBottom: 0 }
    private diagnosticsEnabled = true
    private events: Array<NitroDiagnosticEvent> = []
    private stats: NitroDiagnosticsStats = {
        totalMounts: 0,
        totalUnmounts: 0,
        totalShadowCommits: 0,
        totalNodesUpdated: 0,
        totalRerendersAvoided: 0,
        totalGroupPropagations: 0,
        totalFrozenDefers: 0,
        totalFrozenFlushes: 0,
        activeNodes: 0,
        frozenNodes: 0,
        lastCommitDurationUs: 0,
        peakCommitDurationUs: 0,
    }

    private recordEvent(kind: DiagnosticEventKind, tag: number, nodesAffected = 1, durationUs = 0, depMask = 0) {
        if (this.diagnosticsEnabled) {
            this.events.push({
                kind,
                tag,
                nodesAffected,
                durationUs,
                depMask,
                timestampUs: Math.round(performance.now() * 1000),
            })
            if (this.events.length > 1024) {
                this.events.shift()
            }
        }
    }

    private syncCounts() {
        let frozen = 0
        for (const n of this.nodes.values()) {
            if (n.isFrozen) frozen++
        }
        this.stats.activeNodes = this.nodes.size
        this.stats.frozenNodes = frozen
    }

    mountNode(
        tag: number,
        surfaceId: number,
        componentType: number,
        className: string,
        stateMask: number,
        _scopedTheme: string,
        _scopedRtl: number,
        parentGroupTag: number,
        groupName: string,
        isGroupContainer: boolean,
    ): Record<string, unknown> {
        const node: FallbackNode = {
            tag,
            surfaceId,
            componentType,
            className,
            stateMask,
            groupMask: 0,
            parentGroupTag,
            groupName,
            isGroupContainer,
            isFrozen: false,
            appliedEpoch: this.epoch,
            reanimatedOwnedProps: new Set(),
        }
        if (parentGroupTag !== 0) {
            let children = this.groupChildren.get(parentGroupTag)
            if (!children) {
                children = new Set()
                this.groupChildren.set(parentGroupTag, children)
            }
            children.add(tag)
            const parent = this.nodes.get(parentGroupTag)
            if (parent) node.groupMask = parent.groupMask
        }
        this.nodes.set(tag, node)
        this.stats.totalMounts++
        this.syncCounts()
        this.recordEvent(DiagnosticEventKind.Mount, tag, 1)
        return { ...(this.defaultStyles.get(componentType) ?? {}) }
    }

    unmountNode(tag: number): void {
        const node = this.nodes.get(tag)
        if (!node) return
        if (node.parentGroupTag !== 0) {
            this.groupChildren.get(node.parentGroupTag)?.delete(tag)
        }
        if (node.isGroupContainer) {
            this.groupChildren.delete(tag)
        }
        this.nodes.delete(tag)
        this.stats.totalUnmounts++
        this.syncCounts()
        this.recordEvent(DiagnosticEventKind.Unmount, tag, 1)
    }

    updateNodeClassName(tag: number, className: string): void {
        const node = this.nodes.get(tag)
        if (node) node.className = className
    }

    updateNodeState(tag: number, stateMask: number): void {
        const node = this.nodes.get(tag)
        if (node) node.stateMask = stateMask
    }

    setReanimatedOwnedProps(tag: number, propNames: Array<string>): void {
        const node = this.nodes.get(tag)
        if (node) {
            node.reanimatedOwnedProps = new Set(propNames)
        }
    }

    setGroupState(groupTag: number, groupMask: number): number {
        const parent = this.nodes.get(groupTag)
        if (parent) parent.groupMask = groupMask
        const children = this.groupChildren.get(groupTag)
        if (!children || children.size === 0) return 0

        let affected = 0
        for (const childTag of children) {
            const child = this.nodes.get(childTag)
            if (!child) continue
            child.groupMask = groupMask
            if (child.isFrozen) {
                this.stats.totalFrozenDefers++
                this.recordEvent(DiagnosticEventKind.FrozenDefer, childTag, 1)
                continue
            }
            affected++
        }
        this.stats.totalGroupPropagations++
        this.stats.totalRerendersAvoided += affected
        this.recordEvent(DiagnosticEventKind.GroupPropagate, groupTag, affected)
        return affected
    }

    setNodesFrozen(tags: Array<number>, frozen: boolean): void {
        let flushed = 0
        for (const tag of tags) {
            const node = this.nodes.get(tag)
            if (!node || node.isFrozen === frozen) continue
            node.isFrozen = frozen
            if (!frozen && node.appliedEpoch !== this.epoch) {
                node.appliedEpoch = this.epoch
                flushed++
            }
        }
        if (flushed > 0) {
            this.stats.totalFrozenFlushes += flushed
            this.recordEvent(DiagnosticEventKind.FrozenFlush, 0, flushed)
        }
        this.syncCounts()
    }

    setTheme(themeName: string, transition: NitroThemeTransitionOptions): number {
        if (themeName === this.currentTheme) return 0
        this.currentTheme = themeName
        this.epoch++

        if (transition.preset !== ThemeTransitionPreset.None) {
            this.recordEvent(DiagnosticEventKind.ThemeTransition, 0, 0, transition.durationMs)
        }

        let updated = 0
        let deferred = 0
        for (const node of this.nodes.values()) {
            if (node.isFrozen) {
                deferred++
            } else {
                node.appliedEpoch = this.epoch
                updated++
            }
        }
        if (deferred > 0) {
            this.stats.totalFrozenDefers += deferred
            this.recordEvent(DiagnosticEventKind.FrozenDefer, 0, deferred)
        }
        this.stats.totalShadowCommits++
        this.stats.totalNodesUpdated += updated
        this.stats.totalRerendersAvoided += updated
        this.recordEvent(DiagnosticEventKind.CommitBranch, 0, updated)
        return updated
    }

    updateInsets(insets: NitroSafeAreaInsets): number {
        this.insets = { ...insets }
        this.epoch++
        let updated = 0
        for (const node of this.nodes.values()) {
            if (!node.isFrozen) {
                node.appliedEpoch = this.epoch
                updated++
            }
        }
        this.stats.totalShadowCommits++
        this.stats.totalNodesUpdated += updated
        this.stats.totalRerendersAvoided += updated
        this.recordEvent(DiagnosticEventKind.InsetsUpdate, 0, updated)
        return updated
    }

    updateDimensions(_width: number, _height: number, _fontScale: number, _pixelRatio: number): number {
        this.epoch++
        return this.nodes.size
    }

    setRtl(_rtl: boolean): number {
        this.epoch++
        return this.nodes.size
    }

    registerDefaultStyles(componentType: number, styles: Record<string, unknown>): void {
        this.defaultStyles.set(componentType, {
            ...(this.defaultStyles.get(componentType) ?? {}),
            ...styles,
        })
        this.recordEvent(DiagnosticEventKind.DefaultStyleApply, componentType, 1)
    }

    setDiagnosticsEnabled(enabled: boolean): void {
        this.diagnosticsEnabled = enabled
    }

    getDiagnosticsStats(): NitroDiagnosticsStats {
        return { ...this.stats }
    }

    drainDiagnosticEvents(maxCount: number): Array<NitroDiagnosticEvent> {
        return this.events.slice(-maxCount)
    }

    resetDiagnostics(): void {
        this.events = []
        this.stats = {
            ...this.stats,
            totalMounts: 0,
            totalUnmounts: 0,
            totalShadowCommits: 0,
            totalNodesUpdated: 0,
            totalRerendersAvoided: 0,
            totalGroupPropagations: 0,
            totalFrozenDefers: 0,
            totalFrozenFlushes: 0,
            lastCommitDurationUs: 0,
            peakCommitDurationUs: 0,
        }
    }

    getCurrentInsets(): NitroSafeAreaInsets {
        return { ...this.insets }
    }
}

let activeNativeEngine: UniwindEngineSpec | null = null

function resolveEngine(): UniwindEngineSpec {
    if (activeNativeEngine !== null) {
        return activeNativeEngine
    }
    // Attempt to bind to compiled Nitro C++ HybridObject in React Native runtime
    try {
        const g = globalThis as Record<string, unknown>
        const nitroProxy = g.__NitroModulesProxy as
            | { createHybridObject?: (name: string) => UniwindEngineSpec }
            | undefined
        if (nitroProxy?.createHybridObject) {
            activeNativeEngine = nitroProxy.createHybridObject('UniwindEngine')
            return activeNativeEngine
        }
    } catch {
        // Fall through to pure-TS mirror in Jest/Bun/Web
    }
    activeNativeEngine = new FallbackShadowEngine()
    return activeNativeEngine
}

export class UniwindProRuntime {
    readonly diagnostics = new UniwindDiagnosticsController(() => this.native)

    get native(): UniwindEngineSpec {
        return resolveEngine()
    }

    /** Override native engine instance (useful for testing or custom Nitro injection) */
    setNativeEngine(engine: UniwindEngineSpec | null): void {
        activeNativeEngine = engine
    }

    setTheme(themeName: string, options?: ThemeTransitionOptions): number {
        const transition: NitroThemeTransitionOptions = {
            preset: options?.preset ?? ThemeTransitionPreset.None,
            durationMs: options?.durationMs ?? 350,
            originX: options?.origin?.x ?? -1,
            originY: options?.origin?.y ?? -1,
            hasExplicitOrigin: options?.origin !== undefined,
        }
        return this.native.setTheme(themeName, transition)
    }

    registerDefaultStyles(componentType: ComponentType, styles: Record<string, unknown>): void {
        this.native.registerDefaultStyles(componentType, styles)
    }

    setGroupState(groupTag: number, groupMask: number): number {
        return this.native.setGroupState(groupTag, groupMask)
    }

    setSubtreeFrozen(tags: Array<number>, frozen: boolean): void {
        this.native.setNodesFrozen(tags, frozen)
    }

    updateNativeInsets(insets: Partial<NitroSafeAreaInsets>): number {
        return this.native.updateInsets({
            top: insets.top ?? 0,
            right: insets.right ?? 0,
            bottom: insets.bottom ?? 0,
            left: insets.left ?? 0,
            imeBottom: insets.imeBottom ?? 0,
        })
    }
}

export const UniwindEngine = new UniwindProRuntime()
