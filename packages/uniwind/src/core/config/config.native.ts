import {
    type ComponentType,
    type ThemeTransitionOptions,
    UniwindEngine,
} from '@internal/uniwind-engine'
import type { Insets } from 'react-native'
import { StyleDependency } from '../../common/consts'
import { UniwindListener } from '../listener'
import { Logger } from '../logger'
import { UniwindStore } from '../native'
import { createVarGetter } from '../native/native-utils'
import type { CSSVariables, GenerateStyleSheetsCallback, ThemeName } from '../types'
import { UniwindConfigBuilder as UniwindConfigBuilderBase } from './config.common'

class UniwindConfigBuilder extends UniwindConfigBuilderBase {
    private stylesFingerprint: string | undefined

    constructor() {
        super()
        UniwindStore.runtime.currentThemeName = this.currentTheme
    }

    // oxlint-disable-next-line typescript/no-redundant-type-constituents
    override setTheme(theme: ThemeName | 'system', transition?: ThemeTransitionOptions) {
        if (transition !== undefined) {
            const targetTheme = theme === 'system' ? this.currentTheme : theme
            UniwindEngine.setTheme(targetTheme, transition)
        }
        super.setTheme(theme)
    }

    registerDefaultStyles(componentType: ComponentType, styles: Record<string, unknown>) {
        UniwindEngine.registerDefaultStyles(componentType, styles)
    }

    updateCSSVariables(theme: ThemeName, variables: CSSVariables) {
        Object.entries(variables).forEach(([varName, varValue]) => {
            if (!varName.startsWith('--') && __DEV__) {
                Logger.error(`CSS variable name must start with "--", instead got: ${varName}`)

                return
            }

            UniwindStore.vars[theme] ??= {}
            UniwindStore.vars[theme][varName] = createVarGetter(varValue)
        })

        UniwindListener.notify([StyleDependency.Variables])
    }

    updateInsets(insets: Insets) {
        UniwindStore.runtime.insets.bottom = insets.bottom ?? 0
        UniwindStore.runtime.insets.top = insets.top ?? 0
        UniwindStore.runtime.insets.left = insets.left ?? 0
        UniwindStore.runtime.insets.right = insets.right ?? 0
        UniwindEngine.updateNativeInsets({
            top: insets.top ?? 0,
            right: insets.right ?? 0,
            bottom: insets.bottom ?? 0,
            left: insets.left ?? 0,
        })
        UniwindListener.notify([StyleDependency.Insets])
    }

    protected __reinit(
        generateStyleSheetCallback: GenerateStyleSheetsCallback,
        themes: Array<string>,
        stylesFingerprint?: string,
    ) {
        if (__DEV__ && stylesFingerprint !== undefined && stylesFingerprint === this.stylesFingerprint) {
            return
        }

        super.__reinit(generateStyleSheetCallback, themes)
        UniwindStore.reinit(generateStyleSheetCallback, themes)
        this.stylesFingerprint = stylesFingerprint
    }

    protected onThemeChange() {
        UniwindStore.runtime.currentThemeName = this.currentTheme
        UniwindEngine.setTheme(this.currentTheme)
    }
}

export const Uniwind = new UniwindConfigBuilder()
