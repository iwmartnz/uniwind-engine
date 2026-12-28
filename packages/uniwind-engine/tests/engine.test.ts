import { beforeEach, describe, expect, it } from 'bun:test'
import {
    clearReanimatedParseCache,
    ComponentType,
    DiagnosticEventKind,
    GroupStateBit,
    parseReanimatedClassName,
    ThemeTransitionPreset,
    UniwindEngine,
} from '../src'

describe('@internal/uniwind-engine', () => {
    beforeEach(() => {
        UniwindEngine.setNativeEngine(null)
        clearReanimatedParseCache()
    })

    it('translates Reanimated 4 CSS transitions, keyframes, and uw-entering/exiting/layout via className', () => {
        const res = parseReanimatedClassName(
            'bg-blue-500 p-4 transition-colors duration-300 delay-50 ease-in-out animate-pulse uw-entering:fade-in/250 uw-exiting:slide-out-down/200 uw-layout:spring',
        )

        expect(res.remainingClassName).toBe('bg-blue-500 p-4')
        expect(res.requiresAnimatedComponent).toBe(true)
        expect(res.animatedStyle.transitionProperty).toEqual([
            'backgroundColor',
            'borderColor',
            'color',
            'tintColor',
        ])
        expect(res.animatedStyle.transitionDuration).toBe(300)
        expect(res.animatedStyle.transitionDelay).toBe(50)
        expect(res.animatedStyle.transitionTimingFunction).toBe('ease-in-out')
        expect(res.animatedStyle.animationIterationCount).toBe('infinite')
        expect(res.reanimatedOwnedProps).toContain('opacity')
        expect(res.entering).toEqual({ type: 'entering', preset: 'fade-in', durationMs: 250 })
        expect(res.exiting).toEqual({ type: 'exiting', preset: 'slide-out-down', durationMs: 200 })
        expect(res.layout).toEqual({ type: 'layout', preset: 'spring' })
    })

    it('propagates group-active and group-focus variants without React Context or re-renders', () => {
        UniwindEngine.native.mountNode(10, 1, ComponentType.Pressable, 'group', 0, '', -1, 0, '', true)
        UniwindEngine.native.mountNode(11, 1, ComponentType.Text, 'group-active:text-blue-500', 0, '', -1, 10, '', false)
        UniwindEngine.native.mountNode(12, 1, ComponentType.Text, 'group-focus:text-green-500', 0, '', -1, 10, '', false)

        const affected = UniwindEngine.setGroupState(10, GroupStateBit.Active)
        expect(affected).toBe(2)

        const stats = UniwindEngine.diagnostics.getStats()
        expect(stats.totalGroupPropagations).toBe(1)
        expect(stats.totalRerendersAvoided).toBe(2)
    })

    it('defers updates on frozen screens and flushes synchronously on unfreeze', () => {
        UniwindEngine.native.mountNode(20, 1, ComponentType.View, 'bg-surface', 0, '', -1, 0, '', false)
        UniwindEngine.native.mountNode(21, 1, ComponentType.View, 'bg-surface', 0, '', -1, 0, '', false)

        UniwindEngine.setSubtreeFrozen([21], true)
        const updated = UniwindEngine.setTheme('dark', {
            preset: ThemeTransitionPreset.CircleFromTap,
            durationMs: 400,
            origin: { x: 180, y: 92 },
        })
        expect(updated).toBe(1)

        let stats = UniwindEngine.diagnostics.getStats()
        expect(stats.frozenNodes).toBe(1)
        expect(stats.totalFrozenDefers).toBe(1)

        UniwindEngine.setSubtreeFrozen([21], false)
        stats = UniwindEngine.diagnostics.getStats()
        expect(stats.frozenNodes).toBe(0)
        expect(stats.totalFrozenFlushes).toBe(1)
    })

    it('applies default styles for RN components and updates native safe area insets', () => {
        UniwindEngine.registerDefaultStyles(ComponentType.Text, { fontSize: 16, color: '#111111' })
        const initial = UniwindEngine.native.mountNode(30, 1, ComponentType.Text, '', 0, '', -1, 0, '', false)
        expect(initial).toEqual({ fontSize: 16, color: '#111111' })

        const updated = UniwindEngine.updateNativeInsets({ top: 47, bottom: 34, imeBottom: 300 })
        expect(updated).toBe(1)

        const events = UniwindEngine.diagnostics.drainEvents(20)
        expect(events.some(e => e.kind === DiagnosticEventKind.DefaultStyleApply)).toBe(true)
        expect(events.some(e => e.kind === DiagnosticEventKind.InsetsUpdate)).toBe(true)
        expect(UniwindEngine.diagnostics.formatSummary()).toContain('Re-renders Avoided')
    })
})
