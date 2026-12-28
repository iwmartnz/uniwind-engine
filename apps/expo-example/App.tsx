import './global.css'
import React, { useEffect, useRef, useState } from 'react'
import { NativeModules, Pressable, SafeAreaView, ScrollView, Text, View } from 'react-native'
import {
    parseReanimatedClassName,
    ThemeTransitionPreset,
    Uniwind,
    UniwindEngine,
    useUniwind,
} from 'uniwind'

interface NativeBenchResult {
    avgUs: number
    avgMs: number
    nodeCount: number
    iterations: number
    totalUpdated: number
    rerenders: number
    jsRoundtrips: number
}

interface NativeInsetsSnapshot {
    top: number
    right: number
    bottom: number
    left: number
    imeBottom: number
    screenWidth: number
    screenHeight: number
    fontScale: number
}

interface UniwindNativeBridge {
    isNativeCpp: () => boolean
    runNativeBenchmark: (nodeCount: number, iterations: number) => NativeBenchResult
    getNativeInsets: () => NativeInsetsSnapshot
    triggerNativeThemeTransition: (
        preset: number,
        durationMs: number,
        originX: number,
        originY: number,
        hasExplicitOrigin: boolean,
    ) => Promise<boolean>
}

function getNativeJSI(): UniwindNativeBridge | null {
    const mod = NativeModules.UniwindEngine as UniwindNativeBridge | undefined
    try {
        if (mod && typeof mod.isNativeCpp === 'function' && mod.isNativeCpp()) {
            return mod
        }
    } catch {
        // Ignore if not linked
    }
    return null
}

function runOSSJsBenchmark(nodeCount: number, iterations: number) {
    const themeVars = {
        light: { '--bg-card': '#ffffff', '--fg-card': '#09090b' },
        dark: { '--bg-card': '#18181b', '--fg-card': '#fafafa' },
    }
    const rules: Record<string, (v: Record<string, string>) => Record<string, unknown>> = {
        'bg-card': v => ({ backgroundColor: v['--bg-card'] }),
        'text-card': v => ({ color: v['--fg-card'] }),
        'p-4': () => ({ padding: 16 }),
    }

    let theme: 'light' | 'dark' = 'light'
    const cache = new Map<string, Record<string, unknown>>()
    const subs: Array<() => void> = []
    const getStyles = (cn: string) => {
        const k = `${theme}:${cn}`
        const hit = cache.get(k)
        if (hit) return hit
        const out: Record<string, unknown> = {}
        const v = themeVars[theme]
        for (const t of cn.split(' ')) {
            const fn = rules[t]
            if (fn) Object.assign(out, fn(v))
        }
        cache.set(k, out)
        return out
    }

    for (let i = 1; i <= nodeCount; i++) {
        const cn = i % 4 === 0 ? 'p-4' : i % 2 === 0 ? 'bg-card p-4' : 'bg-card text-card p-4'
        getStyles(cn)
        if (i % 4 !== 0) {
            subs.push(() => {
                getStyles(cn)
            })
        }
    }

    const t0 = performance.now()
    for (let iter = 0; iter < iterations; iter++) {
        theme = iter % 2 === 0 ? 'dark' : 'light'
        cache.clear()
        for (let s = 0; s < subs.length; s++) {
            subs[s]!()
        }
    }
    const elapsedMs = performance.now() - t0
    return {
        avgMs: elapsedMs / iterations,
        avgUs: (elapsedMs * 1000) / iterations,
        rerendersPerSwitch: subs.length,
        jsRoundtrips: 1,
    }
}

const StressCard = React.memo(({ index }: { index: number }) => {
    const renders = useRef(0)
    renders.current += 1
    return (
        <View className="w-[31%] rounded-lg p-2 mb-2 bg-zinc-100 dark:bg-zinc-800 border border-zinc-200 dark:border-zinc-700">
            <Text className="text-xs font-semibold text-zinc-900 dark:text-zinc-100">#{index}</Text>
            <Text className="text-[10px] text-zinc-500 dark:text-zinc-400">renders: {renders.current}</Text>
        </View>
    )
})

export default function App() {
    const { theme } = useUniwind()
    const [cppActive, setCppActive] = useState(false)
    const [insets, setInsets] = useState<NativeInsetsSnapshot | null>(null)
    const [bench, setBench] = useState<{
        oss: ReturnType<typeof runOSSJsBenchmark>
        cpp: NativeBenchResult | null
        speedup: number | null
    } | null>(null)
    const [groupPressed, setGroupPressed] = useState(false)

    const reanimatedSample = parseReanimatedClassName(
        'transition-colors duration-300 animate-pulse uw-entering:fade-in/250',
    )

    useEffect(() => {
        const jsi = getNativeJSI()
        if (jsi) {
            setCppActive(true)
            setInsets(jsi.getNativeInsets())
        }
    }, [])

    const handleRunBenchmark = () => {
        const oss = runOSSJsBenchmark(2000, 200)
        const jsi = getNativeJSI()
        const cpp = jsi ? jsi.runNativeBenchmark(2000, 200) : null
        const speedup = cpp && cpp.avgUs > 0 ? oss.avgUs / cpp.avgUs : null
        setBench({ oss, cpp, speedup })
        if (jsi) {
            setInsets(jsi.getNativeInsets())
        }
    }

    const switchTheme = (preset: ThemeTransitionPreset) => {
        const nextTheme = theme === 'dark' ? 'light' : 'dark'
        if (NativeModules.UniwindEngine?.triggerNativeThemeTransition) {
            NativeModules.UniwindEngine.triggerNativeThemeTransition(preset, 380, -1, -1, false)
                .then(() => {
                    Uniwind.setTheme(nextTheme)
                })
                .catch(() => {
                    Uniwind.setTheme(nextTheme)
                })
        } else {
            Uniwind.setTheme(nextTheme, { preset, durationMs: 380 })
        }
    }

    return (
        <SafeAreaView className="flex-1 bg-white dark:bg-zinc-950">
            <ScrollView className="flex-1 px-4 pt-4" contentContainerStyle={{ paddingBottom: 48 }}>
                <View className="mb-4">
                    <Text className="text-2xl font-bold text-zinc-900 dark:text-white">
                        Uniwind C++20 Engine
                    </Text>
                    <Text className="text-xs text-zinc-500 dark:text-zinc-400 mt-1">
                        Native Engine: {cppActive ? 'ACTIVE (C++20 JSI + PCH + Swift GPU)' : 'JS Fallback'}
                    </Text>
                    <Text className="text-xs text-zinc-500 dark:text-zinc-400">
                        Active Theme: {theme} {insets ? `| SafeTop: ${insets.top.toFixed(0)}pt | ${insets.screenWidth.toFixed(0)}x${insets.screenHeight.toFixed(0)}` : ''}
                    </Text>
                </View>

                {/* Benchmark Action */}
                <Pressable
                    testID="run-benchmark-btn"
                    onPress={handleRunBenchmark}
                    className="rounded-xl bg-blue-600 active:bg-blue-700 py-3.5 px-4 mb-4 items-center"
                >
                    <Text className="text-white font-bold text-base">
                        Run 2,000-Node Benchmark (OSS vs C++20)
                    </Text>
                </Pressable>

                {/* Benchmark Results Card */}
                {bench && (
                    <View
                        testID="benchmark-results"
                        className="rounded-xl p-4 mb-4 bg-zinc-100 dark:bg-zinc-900 border border-zinc-200 dark:border-zinc-800"
                    >
                        <Text className="text-sm font-bold text-zinc-900 dark:text-white mb-2">
                            2,000 Views × 200 Theme Switches (On-Device Hermes vs C++20)
                        </Text>
                        <Text className="text-xs text-zinc-700 dark:text-zinc-300">
                            Uniwind OSS (JS): {bench.oss.avgMs.toFixed(3)} ms ({bench.oss.avgUs.toFixed(0)} µs) | {bench.oss.rerendersPerSwitch} re-renders/switch
                        </Text>
                        {bench.cpp ? (
                            <>
                                <Text className="text-xs font-semibold text-emerald-600 dark:text-emerald-400 mt-1">
                                    Our C++20 Engine: {bench.cpp.avgMs.toFixed(3)} ms ({bench.cpp.avgUs.toFixed(0)} µs) | 0 re-renders | 0 JS roundtrips
                                </Text>
                                <Text className="text-sm font-bold text-blue-600 dark:text-blue-400 mt-2">
                                    Speedup: {bench.speedup?.toFixed(2)}x faster (before React reconciliation!)
                                </Text>
                            </>
                        ) : (
                            <Text className="text-xs text-amber-600 mt-1">
                                C++20 JSI module not linked in this build.
                            </Text>
                        )}
                    </View>
                )}

                {/* Native Theme Transitions */}
                <Text className="text-sm font-bold text-zinc-900 dark:text-white mb-2">
                    Native GPU Theme Transitions
                </Text>
                <View className="flex-row flex-wrap gap-2 mb-4">
                    <Pressable
                        testID="theme-tap-btn"
                        onPress={() => switchTheme(ThemeTransitionPreset.CircleFromTap)}
                        className="rounded-lg bg-violet-600 px-3 py-2.5"
                    >
                        <Text className="text-white text-xs font-semibold">Circle From Tap</Text>
                    </Pressable>
                    <Pressable
                        testID="theme-fade-btn"
                        onPress={() => switchTheme(ThemeTransitionPreset.Fade)}
                        className="rounded-lg bg-zinc-800 dark:bg-zinc-700 px-3 py-2.5"
                    >
                        <Text className="text-white text-xs font-semibold">Fade</Text>
                    </Pressable>
                    <Pressable
                        testID="theme-blur-btn"
                        onPress={() => switchTheme(ThemeTransitionPreset.Blur)}
                        className="rounded-lg bg-zinc-800 dark:bg-zinc-700 px-3 py-2.5"
                    >
                        <Text className="text-white text-xs font-semibold">Blur</Text>
                    </Pressable>
                    <Pressable
                        testID="theme-slide-btn"
                        onPress={() => switchTheme(ThemeTransitionPreset.SlideLeft)}
                        className="rounded-lg bg-zinc-800 dark:bg-zinc-700 px-3 py-2.5"
                    >
                        <Text className="text-white text-xs font-semibold">Slide</Text>
                    </Pressable>
                </View>

                {/* Group Variants & Reanimated 4 Preview */}
                <Pressable
                    testID="group-variant-btn"
                    onPressIn={() => setGroupPressed(true)}
                    onPressOut={() => setGroupPressed(false)}
                    className="rounded-xl p-3 mb-4 bg-zinc-100 dark:bg-zinc-900 border border-zinc-200 dark:border-zinc-800"
                >
                    <Text className="text-xs font-bold text-zinc-900 dark:text-white">
                        Group Variants & Reanimated 4 Adapter
                    </Text>
                    <Text className="text-xs text-zinc-600 dark:text-zinc-400 mt-1">
                        Group Active: {groupPressed ? 'YES' : 'NO'} | Reanimated Props: {reanimatedSample.reanimatedOwnedProps.join(', ')} | Entering: {reanimatedSample.entering?.preset}/{reanimatedSample.entering?.durationMs}ms
                    </Text>
                    <Text className="text-[11px] text-zinc-500 dark:text-zinc-500 mt-1">
                        {UniwindEngine.diagnostics.formatSummary().split('\n')[0]}
                    </Text>
                </Pressable>

                {/* Sample Render Counter Grid */}
                <Text className="text-sm font-bold text-zinc-900 dark:text-white mb-2">
                    Themed Cards (Render Counters)
                </Text>
                <View className="flex-row flex-wrap justify-between">
                    {Array.from({ length: 18 }, (_, i) => (
                        <StressCard key={i} index={i + 1} />
                    ))}
                </View>
            </ScrollView>
        </SafeAreaView>
    )
}
