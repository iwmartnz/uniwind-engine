#pragma once

#include "StringInterner.hpp"
#include "Types.hpp"
#include "VariableStore.hpp"
#include <unordered_map>
#include <vector>

namespace uniwind::engine {

struct EvalContext {
    ComponentType componentType = ComponentType::Unknown;
    uint8_t stateMask = StateNone;
    uint8_t groupMask = GroupStateNone;
    SymbolId activeGroupNameId = kInvalidSymbol;
    SymbolId scopedThemeId = kInvalidSymbol;
    int8_t scopedRtl = -1; // -1 inherit, 0 LTR, 1 RTL
    const VariableMap* scopedVars = nullptr;
};

struct EvalResult {
    ResolvedStyleList props;
    uint16_t depMask = DepNone;
};

// Zero-JS-roundtrip C++20 Style Compiler & Evaluator.
// Stores flat compiled rules indexed directly by interned SymbolId (O(1) array access)
// and resolves cascade precedence, media queries, group/state bitmasks, default component
// styles, and CSS variables natively in C++.
class StyleCompiler {
public:
    explicit StyleCompiler(StringInterner& interner, VariableStore& vars);

    void registerRule(StyleRuleIR rule);
    void registerDefaultRule(ComponentType type, StyleRuleIR rule);
    void clearRules();

    // Parse a space-separated className string into interned SymbolIds + 64-bit hash
    uint64_t tokenizeClassName(std::string_view className, std::vector<SymbolId>& outIds);

    // Evaluate all matching rules (default component styles + class rules) into outResult.
    // Uses L1 cache when no scopedVars are present so repeated list items resolve in O(1).
    void evaluate(
        std::span<const SymbolId> classIds,
        uint64_t classListHash,
        const EvalContext& ctx,
        const RuntimeMetrics& metrics,
        EvalResult& outResult
    );

    void invalidateCache() noexcept {
        l1Cache_.clear();
    }

    size_t ruleCount() const noexcept { return totalRules_; }

private:
    struct RankedEntry {
        SymbolId propId = kInvalidSymbol;
        uint32_t rank = 0;
        const StyleValue* value = nullptr;
    };

    bool matchesRule(
        const StyleRuleIR& rule,
        const EvalContext& ctx,
        const RuntimeMetrics& metrics,
        SymbolId effectiveThemeId,
        bool effectiveRtl
    ) const noexcept;

    void applyRuleEntries(
        const StyleRuleIR& rule,
        bool isDefaultRule,
        std::vector<RankedEntry>& scratch
    ) const;

    void postProcessRNStyles(ResolvedStyleList& props) const;

    StringInterner& interner_;
    VariableStore& vars_;

    // Pre-interned RN prop IDs for zero-allocation post-processing & Yoga safety
    SymbolId propLineHeight_ = kInvalidSymbol;
    SymbolId propFontSize_ = kInvalidSymbol;
    SymbolId propOpacity_ = kInvalidSymbol;
    SymbolId propBorderStyle_ = kInvalidSymbol;
    SymbolId propBorderColor_ = kInvalidSymbol;

    // Direct-indexed by SymbolId for O(1) lookup without hashing
    std::vector<std::vector<StyleRuleIR>> rulesByClass_;
    // Default component styles (lowest cascade rank = 0)
    std::array<std::vector<StyleRuleIR>, 32> defaultRulesByComponent_{};

    // Thread-local-like reusable scratch buffer to avoid heap allocations per node
    std::vector<RankedEntry> evalScratch_;

    // L1 cache keyed by (classListHash ^ state/group/theme/component/epoch)
    std::unordered_map<uint64_t, EvalResult> l1Cache_;
    RuntimeEpoch l1CacheEpoch_ = 0;
    size_t totalRules_ = 0;
};

} // namespace uniwind::engine
