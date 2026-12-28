#include "StyleCompiler.hpp"
#include <algorithm>

namespace uniwind::engine {

namespace {

inline uint64_t mixHash(uint64_t h, uint64_t v) noexcept {
    h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    return h;
}

} // namespace

StyleCompiler::StyleCompiler(StringInterner& interner, VariableStore& vars)
    : interner_(interner),
      vars_(vars),
      propLineHeight_(interner.intern("lineHeight")),
      propFontSize_(interner.intern("fontSize")),
      propOpacity_(interner.intern("opacity")),
      propBorderStyle_(interner.intern("borderStyle")),
      propBorderColor_(interner.intern("borderColor")) {}

void StyleCompiler::registerRule(StyleRuleIR rule) {
    if (rule.classId == kInvalidSymbol) {
        return;
    }
    if (rule.classId >= rulesByClass_.size()) {
        rulesByClass_.resize(static_cast<size_t>(rule.classId) + 64);
    }
    rulesByClass_[rule.classId].push_back(std::move(rule));
    ++totalRules_;
    l1Cache_.clear();
}

void StyleCompiler::registerDefaultRule(ComponentType type, StyleRuleIR rule) {
    const size_t idx = static_cast<size_t>(type);
    if (idx >= defaultRulesByComponent_.size()) {
        return;
    }
    // Default component styles always sit at rank 0 so any className rule (>= 1) cleanly wins
    rule.complexity = 0;
    defaultRulesByComponent_[idx].push_back(std::move(rule));
    ++totalRules_;
    l1Cache_.clear();
}

void StyleCompiler::clearRules() {
    rulesByClass_.clear();
    for (auto& vec : defaultRulesByComponent_) {
        vec.clear();
    }
    l1Cache_.clear();
    totalRules_ = 0;
}

uint64_t StyleCompiler::tokenizeClassName(std::string_view className, std::vector<SymbolId>& outIds) {
    outIds.clear();
    uint64_t hash = 14695981039346656037ULL;

    size_t i = 0;
    const size_t n = className.size();
    while (i < n) {
        while (i < n && (className[i] == ' ' || className[i] == '\t' || className[i] == '\n' || className[i] == '\r')) {
            ++i;
        }
        if (i >= n) break;
        const size_t start = i;
        while (i < n && className[i] != ' ' && className[i] != '\t' && className[i] != '\n' && className[i] != '\r') {
            ++i;
        }
        const std::string_view token = className.substr(start, i - start);
        const SymbolId id = interner_.intern(token);
        if (id != kInvalidSymbol) {
            outIds.push_back(id);
            hash = mixHash(hash, id);
        }
    }
    return hash;
}

bool StyleCompiler::matchesRule(
    const StyleRuleIR& rule,
    const EvalContext& ctx,
    const RuntimeMetrics& metrics,
    SymbolId effectiveThemeId,
    bool effectiveRtl
) const noexcept {
    // 1. Component interaction state bitmask (active/focus/disabled/hover)
    if (rule.requiredStateMask != StateNone) {
        if ((ctx.stateMask & rule.requiredStateMask) != rule.requiredStateMask) {
            return false;
        }
    }

    // 2. Group interaction state bitmask (group-active, group-focus, group-disabled)
    if (rule.requiredGroupMask != GroupStateNone) {
        if ((ctx.groupMask & rule.requiredGroupMask) != rule.requiredGroupMask) {
            return false;
        }
        if (rule.groupNameId != kInvalidSymbol && rule.groupNameId != ctx.activeGroupNameId) {
            return false;
        }
    }

    // 3. Theme predicate
    if (rule.media.themeId != kInvalidSymbol && rule.media.themeId != effectiveThemeId) {
        return false;
    }

    // 4. Media / environment predicates
    const auto& m = rule.media;
    if (m.minWidth >= 0.0 && metrics.screenWidth < m.minWidth) return false;
    if (m.maxWidth >= 0.0 && metrics.screenWidth > m.maxWidth) return false;
    if (m.minHeight >= 0.0 && metrics.screenHeight < m.minHeight) return false;
    if (m.maxHeight >= 0.0 && metrics.screenHeight > m.maxHeight) return false;
    if (m.orientation >= 0 && static_cast<int8_t>(metrics.orientation) != m.orientation) return false;
    if (m.colorScheme >= 0 && static_cast<int8_t>(metrics.colorScheme) != m.colorScheme) return false;
    if (m.rtl >= 0 && static_cast<int8_t>(effectiveRtl ? 1 : 0) != m.rtl) return false;

    return true;
}

void StyleCompiler::applyRuleEntries(
    const StyleRuleIR& rule,
    bool isDefaultRule,
    std::vector<RankedEntry>& scratch
) const {
    for (const auto& entry : rule.entries) {
        uint32_t rank = entry.isImportant ? rule.importantComplexity : rule.complexity;
        if (isDefaultRule) {
            rank = 0;
        } else if (rank == 0) {
            // Ensure class rules always strictly outrank default component styles
            rank = 1;
        }
        bool found = false;
        for (auto& existing : scratch) {
            if (existing.propId == entry.propId) {
                if (rank >= existing.rank) {
                    existing.rank = rank;
                    existing.value = &entry.value;
                }
                found = true;
                break;
            }
        }
        if (!found) {
            scratch.push_back(RankedEntry{entry.propId, rank, &entry.value});
        }
    }
}

void StyleCompiler::postProcessRNStyles(ResolvedStyleList& props) const {
    double resolvedFontSize = 14.0; // React Native default fontSize
    bool hasBorderStyle = false;
    bool hasBorderColor = false;
    ResolvedProp* lineHeightProp = nullptr;

    for (auto& p : props) {
        if (p.propId == propFontSize_ && p.value.kind == ResolvedKind::Number) {
            p.value.numberVal = std::max(0.0, p.value.numberVal);
            resolvedFontSize = p.value.numberVal > 0.0 ? p.value.numberVal : 14.0;
        } else if (p.propId == propOpacity_ && p.value.kind == ResolvedKind::Number) {
            p.value.numberVal = std::clamp(p.value.numberVal, 0.0, 1.0);
        } else if (p.propId == propLineHeight_ && p.value.kind == ResolvedKind::Number) {
            lineHeightProp = &p;
        } else if (p.propId == propBorderStyle_) {
            hasBorderStyle = true;
        } else if (p.propId == propBorderColor_) {
            hasBorderColor = true;
        }
    }

    // Resolve unitless CSS line-height multiplier (< 6) into RN absolute pixel height
    if (lineHeightProp != nullptr) {
        const double lh = std::max(0.0, lineHeightProp->value.numberVal);
        lineHeightProp->value.numberVal = (lh > 0.0 && lh < 6.0) ? (lh * resolvedFontSize) : lh;
    }

    // Prevent invisible/crashing borders on Android when borderStyle is set without borderColor
    if (hasBorderStyle && !hasBorderColor) {
        ResolvedValue black{};
        black.kind = ResolvedKind::Color;
        black.u32Val = 0xFF000000;
        props.push_back(ResolvedProp{propBorderColor_, black});
    }
}

void StyleCompiler::evaluate(
    std::span<const SymbolId> classIds,
    uint64_t classListHash,
    const EvalContext& ctx,
    const RuntimeMetrics& metrics,
    EvalResult& outResult
) {
    const SymbolId effectiveThemeId =
        ctx.scopedThemeId != kInvalidSymbol ? ctx.scopedThemeId : metrics.currentThemeId;
    const bool effectiveRtl =
        ctx.scopedRtl >= 0 ? (ctx.scopedRtl != 0) : metrics.rtl;

    // Fast L1 cache lookup for repeated identical nodes (e.g. FlatList rows)
    const bool cacheable = (ctx.scopedVars == nullptr);
    uint64_t cacheKey = 0;
    if (cacheable) {
        if (l1CacheEpoch_ != metrics.epoch) {
            l1Cache_.clear();
            l1CacheEpoch_ = metrics.epoch;
        }
        cacheKey = classListHash;
        cacheKey = mixHash(cacheKey, static_cast<uint64_t>(ctx.componentType));
        cacheKey = mixHash(cacheKey, static_cast<uint64_t>(ctx.stateMask) | (static_cast<uint64_t>(ctx.groupMask) << 8));
        cacheKey = mixHash(cacheKey, static_cast<uint64_t>(effectiveThemeId) | (static_cast<uint64_t>(effectiveRtl ? 1 : 0) << 32));
        cacheKey = mixHash(cacheKey, static_cast<uint64_t>(ctx.activeGroupNameId));

        auto it = l1Cache_.find(cacheKey);
        if (it != l1Cache_.end()) {
            outResult = it->second;
            return;
        }
    }

    evalScratch_.clear();
    uint16_t depMask = DepNone;
    const bool isScopedTheme = (ctx.scopedThemeId != kInvalidSymbol);

    // 1. Apply Default Styles for built-in RN component type (rank 0)
    const size_t compIdx = static_cast<size_t>(ctx.componentType);
    if (compIdx < defaultRulesByComponent_.size()) {
        for (const auto& rule : defaultRulesByComponent_[compIdx]) {
            uint16_t rDeps = rule.depMask;
            if (isScopedTheme) {
                rDeps &= static_cast<uint16_t>(~DepTheme);
            }
            depMask |= rDeps;
            if (matchesRule(rule, ctx, metrics, effectiveThemeId, effectiveRtl)) {
                applyRuleEntries(rule, /*isDefaultRule=*/true, evalScratch_);
            }
        }
    }

    // 2. Apply className rules in O(1) per classId (rank >= 1)
    for (const SymbolId classId : classIds) {
        if (classId >= rulesByClass_.size()) {
            continue;
        }
        const auto& rules = rulesByClass_[classId];
        for (const auto& rule : rules) {
            uint16_t rDeps = rule.depMask;
            if (isScopedTheme) {
                rDeps &= static_cast<uint16_t>(~DepTheme);
            }
            depMask |= rDeps;

            if (matchesRule(rule, ctx, metrics, effectiveThemeId, effectiveRtl)) {
                applyRuleEntries(rule, /*isDefaultRule=*/false, evalScratch_);
            }
        }
    }

    // 3. Resolve values natively in C++ (vars, insets, vw/vh, rem, hairline)
    outResult.props.clear();
    outResult.props.reserve(evalScratch_.size() + 1);
    for (const auto& item : evalScratch_) {
        outResult.props.push_back(ResolvedProp{
            item.propId,
            vars_.evaluate(*item.value, metrics, effectiveThemeId, ctx.scopedVars),
        });
    }

    // 4. Deterministic RN post-processing & Yoga safety pass
    postProcessRNStyles(outResult.props);

    // 5. Sort by propId for O(N) deterministic minimal diffing against previous commit
    std::sort(
        outResult.props.begin(),
        outResult.props.end(),
        [](const ResolvedProp& a, const ResolvedProp& b) { return a.propId < b.propId; }
    );

    outResult.depMask = depMask;

    if (cacheable && l1Cache_.size() < 4096) {
        l1Cache_.emplace(cacheKey, outResult);
    }
}

} // namespace uniwind::engine
