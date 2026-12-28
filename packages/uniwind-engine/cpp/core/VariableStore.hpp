#pragma once

#include "Types.hpp"
#include <unordered_map>

namespace uniwind::engine {

using VariableMap = std::unordered_map<SymbolId, StyleValue>;

// Native C++ CSS variable store & dynamic unit evaluator.
// Resolves var(--token), safe-area insets, vw/vh, rem, and hairlineWidth
// directly in C++ with zero JS roundtrips.
class VariableStore {
public:
    void setGlobalVar(SymbolId varId, const StyleValue& val) {
        globalVars_[varId] = val;
    }

    void setThemeVar(SymbolId themeId, SymbolId varId, const StyleValue& val) {
        themeVars_[themeId][varId] = val;
    }

    void clear() {
        globalVars_.clear();
        themeVars_.clear();
    }

    const StyleValue* lookup(
        SymbolId varId,
        SymbolId themeId,
        const VariableMap* scopedVars = nullptr
    ) const noexcept {
        if (scopedVars != nullptr) {
            auto it = scopedVars->find(varId);
            if (it != scopedVars->end()) {
                return &it->second;
            }
        }

        auto themeIt = themeVars_.find(themeId);
        if (themeIt != themeVars_.end()) {
            auto varIt = themeIt->second.find(varId);
            if (varIt != themeIt->second.end()) {
                return &varIt->second;
            }
        }

        auto globalIt = globalVars_.find(varId);
        if (globalIt != globalVars_.end()) {
            return &globalIt->second;
        }

        return nullptr;
    }

    static double sanitizeFinite(double v) noexcept {
        return std::isfinite(v) ? v : 0.0;
    }

    ResolvedValue evaluate(
        const StyleValue& sv,
        const RuntimeMetrics& metrics,
        SymbolId activeThemeId,
        const VariableMap* scopedVars = nullptr,
        uint8_t depth = 0
    ) const noexcept {
        ResolvedValue out{};
        switch (sv.kind) {
            case ValueKind::Number:
                out.kind = ResolvedKind::Number;
                out.numberVal = sanitizeFinite(sv.numberVal);
                return out;

            case ValueKind::Color:
                out.kind = ResolvedKind::Color;
                out.u32Val = sv.u32Val;
                return out;

            case ValueKind::String:
                out.kind = ResolvedKind::String;
                out.u32Val = sv.u32Val;
                return out;

            case ValueKind::Percent:
                out.kind = ResolvedKind::Percent;
                out.numberVal = sanitizeFinite(sv.numberVal);
                return out;

            case ValueKind::Bool:
                out.kind = ResolvedKind::Bool;
                out.boolVal = sv.flag;
                return out;

            case ValueKind::InsetRef: {
                double edgeVal = 0.0;
                switch (static_cast<InsetEdge>(sv.u32Val)) {
                    case InsetEdge::Top:       edgeVal = metrics.insets.top; break;
                    case InsetEdge::Right:     edgeVal = metrics.insets.right; break;
                    case InsetEdge::Bottom:    edgeVal = metrics.insets.bottom; break;
                    case InsetEdge::Left:      edgeVal = metrics.insets.left; break;
                    case InsetEdge::ImeBottom: edgeVal = metrics.insets.imeBottom; break;
                }
                out.kind = ResolvedKind::Number;
                out.numberVal = std::max(0.0, sanitizeFinite(edgeVal * sv.numberVal + sv.offsetVal));
                return out;
            }

            case ValueKind::ViewportW:
                out.kind = ResolvedKind::Number;
                out.numberVal = std::max(0.0, sanitizeFinite(metrics.screenWidth * (sv.numberVal / 100.0)));
                return out;

            case ValueKind::ViewportH:
                out.kind = ResolvedKind::Number;
                out.numberVal = std::max(0.0, sanitizeFinite(metrics.screenHeight * (sv.numberVal / 100.0)));
                return out;

            case ValueKind::Rem:
                out.kind = ResolvedKind::Number;
                out.numberVal = sanitizeFinite(sv.numberVal * metrics.remBase * (sv.flag ? metrics.fontScale : 1.0));
                return out;

            case ValueKind::Hairline:
                out.kind = ResolvedKind::Number;
                out.numberVal = std::max(0.0, sanitizeFinite(metrics.hairlineWidth * sv.numberVal));
                return out;

            case ValueKind::VarRef: {
                if (depth < 8) {
                    if (const StyleValue* resolved = lookup(sv.u32Val, activeThemeId, scopedVars)) {
                        return evaluate(*resolved, metrics, activeThemeId, scopedVars, depth + 1);
                    }
                }
                if (sv.fallbackU32 != 0) {
                    out.kind = ResolvedKind::Color;
                    out.u32Val = sv.fallbackU32;
                    return out;
                }
                out.kind = ResolvedKind::Number;
                out.numberVal = sanitizeFinite(sv.numberVal);
                return out;
            }
        }
        return out;
    }

private:
    VariableMap globalVars_;
    std::unordered_map<SymbolId, VariableMap> themeVars_;
};

} // namespace uniwind::engine
