// Reanimated 4 via className compiler/adapter.
// Translates Tailwind transition, keyframe animation, and uw-entering/uw-exiting/uw-layout
// classes directly into Reanimated 4 CSS transition/animation style props & layout descriptors,
// without any manual useAnimatedStyle() or shared-value boilerplate.

export interface ReanimatedCSSStyleProps {
    transitionProperty?: string | Array<string>
    transitionDuration?: number | string
    transitionDelay?: number | string
    transitionTimingFunction?: string
    animationName?: Record<string, Record<string, unknown>> | string
    animationDuration?: number | string
    animationDelay?: number | string
    animationIterationCount?: number | 'infinite'
    animationTimingFunction?: string
}

export interface ReanimatedLayoutDescriptor {
    type: 'entering' | 'exiting' | 'layout'
    preset: string
    durationMs?: number
    delayMs?: number
}

export interface ReanimatedClassNameResult {
    /** Remaining Tailwind classes to pass to the C++ ShadowTree engine */
    remainingClassName: string
    /** Reanimated 4 native CSS transition/animation style props */
    animatedStyle: ReanimatedCSSStyleProps
    /** Parsed uw-entering / uw-exiting / uw-layout descriptors */
    entering?: ReanimatedLayoutDescriptor
    exiting?: ReanimatedLayoutDescriptor
    layout?: ReanimatedLayoutDescriptor
    /** Style prop names driven by Reanimated so C++ ShadowTree won't clobber them */
    reanimatedOwnedProps: Array<string>
    /** True if the component should be rendered with Animated.<Component> */
    requiresAnimatedComponent: boolean
}

const TRANSITION_PROPERTY_MAP: Record<string, Array<string>> = {
    'transition': ['backgroundColor', 'borderColor', 'color', 'opacity', 'shadowColor', 'transform'],
    'transition-all': ['all'],
    'transition-colors': ['backgroundColor', 'borderColor', 'color', 'tintColor'],
    'transition-opacity': ['opacity'],
    'transition-shadow': ['shadowColor', 'shadowOpacity', 'shadowRadius', 'elevation'],
    'transition-transform': ['transform'],
    'transition-none': ['none'],
}

const EASING_MAP: Record<string, string> = {
    'ease-linear': 'linear',
    'ease-in': 'ease-in',
    'ease-out': 'ease-out',
    'ease-in-out': 'ease-in-out',
}

const BUILTIN_KEYFRAMES: Record<
    string,
    {
        keyframes: Record<string, Record<string, unknown>>
        durationMs: number
        timing: string
        iterations: number | 'infinite'
        ownedProps: Array<string>
    }
> = {
    'animate-spin': {
        keyframes: {
            from: { transform: [{ rotate: '0deg' }] },
            to: { transform: [{ rotate: '360deg' }] },
        },
        durationMs: 1000,
        timing: 'linear',
        iterations: 'infinite',
        ownedProps: ['transform'],
    },
    'animate-pulse': {
        keyframes: {
            '0%': { opacity: 1 },
            '50%': { opacity: 0.5 },
            '100%': { opacity: 1 },
        },
        durationMs: 2000,
        timing: 'ease-in-out',
        iterations: 'infinite',
        ownedProps: ['opacity'],
    },
    'animate-bounce': {
        keyframes: {
            '0%': { transform: [{ translateY: -8 }] },
            '50%': { transform: [{ translateY: 0 }] },
            '100%': { transform: [{ translateY: -8 }] },
        },
        durationMs: 1000,
        timing: 'ease-in-out',
        iterations: 'infinite',
        ownedProps: ['transform'],
    },
    'animate-ping': {
        keyframes: {
            '0%': { transform: [{ scale: 1 }], opacity: 1 },
            '75%': { transform: [{ scale: 2 }], opacity: 0 },
            '100%': { transform: [{ scale: 2 }], opacity: 0 },
        },
        durationMs: 1000,
        timing: 'ease-out',
        iterations: 'infinite',
        ownedProps: ['transform', 'opacity'],
    },
}

const parseLayoutPreset = (
    type: 'entering' | 'exiting' | 'layout',
    raw: string,
): ReanimatedLayoutDescriptor => {
    // Supports e.g. "fade-in", "slide-in-up/300", "zoom-in/250/50"
    const [preset, durStr, delayStr] = raw.split('/')
    const descriptor: ReanimatedLayoutDescriptor = { type, preset: preset ?? raw }
    if (durStr !== undefined && !Number.isNaN(Number(durStr))) {
        descriptor.durationMs = Number(durStr)
    }
    if (delayStr !== undefined && !Number.isNaN(Number(delayStr))) {
        descriptor.delayMs = Number(delayStr)
    }
    return descriptor
}

const parseCache = new Map<string, ReanimatedClassNameResult>()

/**
 * Extracts Reanimated 4 CSS transition/animation & uw-entering/uw-exiting/uw-layout tokens
 * from a Tailwind className string in O(tokens) with memoized caching.
 */
export function parseReanimatedClassName(className: string | undefined): ReanimatedClassNameResult {
    if (!className) {
        return {
            remainingClassName: '',
            animatedStyle: {},
            reanimatedOwnedProps: [],
            requiresAnimatedComponent: false,
        }
    }

    const cached = parseCache.get(className)
    if (cached !== undefined) {
        return cached
    }

    const tokens = className.trim().split(/\s+/)
    const remaining: Array<string> = []
    const animatedStyle: ReanimatedCSSStyleProps = {}
    const ownedProps = new Set<string>()
    let entering: ReanimatedLayoutDescriptor | undefined
    let exiting: ReanimatedLayoutDescriptor | undefined
    let layout: ReanimatedLayoutDescriptor | undefined
    let requiresAnimated = false

    for (const token of tokens) {
        if (!token) continue

        // 1. Transition property
        const transProps = TRANSITION_PROPERTY_MAP[token]
        if (transProps !== undefined) {
            animatedStyle.transitionProperty = transProps.length === 1 ? transProps[0] : transProps
            if (transProps[0] !== 'none') {
                animatedStyle.transitionDuration ??= 150
                animatedStyle.transitionTimingFunction ??= 'ease-in-out'
                requiresAnimated = true
            }
            continue
        }

        // 2. Duration: duration-300 or duration-[450ms]
        if (token.startsWith('duration-')) {
            const val = token.slice('duration-'.length)
            const ms = val.startsWith('[') && val.endsWith(']')
                ? Number.parseFloat(val.slice(1, -1))
                : Number.parseFloat(val)
            if (!Number.isNaN(ms)) {
                animatedStyle.transitionDuration = ms
                if (animatedStyle.animationName !== undefined) {
                    animatedStyle.animationDuration = ms
                }
                requiresAnimated = true
                continue
            }
        }

        // 3. Delay: delay-150 or delay-[200ms]
        if (token.startsWith('delay-')) {
            const val = token.slice('delay-'.length)
            const ms = val.startsWith('[') && val.endsWith(']')
                ? Number.parseFloat(val.slice(1, -1))
                : Number.parseFloat(val)
            if (!Number.isNaN(ms)) {
                animatedStyle.transitionDelay = ms
                requiresAnimated = true
                continue
            }
        }

        // 4. Easing: ease-in-out or ease-[cubic-bezier(0.4,0,0.2,1)]
        if (token in EASING_MAP) {
            animatedStyle.transitionTimingFunction = EASING_MAP[token]
            requiresAnimated = true
            continue
        }
        if (token.startsWith('ease-[') && token.endsWith(']')) {
            animatedStyle.transitionTimingFunction = token.slice(6, -1)
            requiresAnimated = true
            continue
        }

        // 5. Built-in keyframe animations
        if (token === 'animate-none') {
            animatedStyle.animationName = 'none'
            continue
        }
        const builtinAnim = BUILTIN_KEYFRAMES[token]
        if (builtinAnim !== undefined) {
            animatedStyle.animationName = builtinAnim.keyframes
            animatedStyle.animationDuration = animatedStyle.animationDuration ?? builtinAnim.durationMs
            animatedStyle.animationTimingFunction = builtinAnim.timing
            animatedStyle.animationIterationCount = builtinAnim.iterations
            builtinAnim.ownedProps.forEach(p => ownedProps.add(p))
            requiresAnimated = true
            continue
        }

        // 6. Uniwind Pro layout animation prefixes: uw-entering:*, uw-exiting:*, uw-layout:*
        if (token.startsWith('uw-entering:')) {
            entering = parseLayoutPreset('entering', token.slice('uw-entering:'.length))
            requiresAnimated = true
            continue
        }
        if (token.startsWith('uw-exiting:')) {
            exiting = parseLayoutPreset('exiting', token.slice('uw-exiting:'.length))
            requiresAnimated = true
            continue
        }
        if (token.startsWith('uw-layout:')) {
            layout = parseLayoutPreset('layout', token.slice('uw-layout:'.length))
            requiresAnimated = true
            continue
        }

        remaining.push(token)
    }

    const result: ReanimatedClassNameResult = {
        remainingClassName: remaining.join(' '),
        animatedStyle,
        entering,
        exiting,
        layout,
        reanimatedOwnedProps: Array.from(ownedProps),
        requiresAnimatedComponent: requiresAnimated,
    }

    if (parseCache.size < 2048) {
        parseCache.set(className, result)
    }
    return result
}

export function clearReanimatedParseCache(): void {
    parseCache.clear()
}
