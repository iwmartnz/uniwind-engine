#pragma once

#include "../core/StyleCompiler.hpp"
#include "../core/Types.hpp"
#include "../diagnostics/DiagnosticsRingBuffer.hpp"
#include <functional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace uniwind::engine {

// Minimal diff mutation sent to React Native Fabric ShadowTree (RN 0.85+ Commit Branching)
struct ShadowMutation {
    ShadowTag tag = 0;
    SurfaceId surfaceId = 0;
    ResolvedStyleList changedProps;
};

// Platform / Fabric ShadowTree driver interface.
// In production RN 0.85+ builds, implemented by FabricShadowTreeDriver (using UIManagerCommitHook
// + ShadowTree::commit branching). In host unit tests/benchmarks, implemented by MockShadowTreeDriver.
class IShadowTreeDriver {
public:
    virtual ~IShadowTreeDriver() = default;

    // Atomically commit batched style mutations to a Fabric surface using RN 0.85+ commit branching.
    virtual void applyBatchCommit(
        SurfaceId surfaceId,
        std::span<const ShadowMutation> mutations,
        bool useCommitBranching
    ) = 0;

    // Capture native GPU snapshot, invoke commitStylesCallback underneath, then run native 120Hz transition.
    virtual void triggerNativeThemeTransition(
        const ThemeTransitionConfig& config,
        const std::function<void()>& commitStylesCallback
    ) = 0;

    // Query last native touch point (screen coordinates) for CircleFromTap transitions.
    virtual bool getLastTapOrigin(double& outX, double& outY) const = 0;
};

struct ShadowNodeBinding {
    ShadowTag tag = 0;
    SurfaceId surfaceId = 0;
    ComponentType componentType = ComponentType::Unknown;

    std::vector<SymbolId> classIds;
    uint64_t classListHash = 0;
    uint16_t depMask = DepNone;

    uint8_t stateMask = StateNone;
    uint8_t groupMask = GroupStateNone;
    SymbolId scopedThemeId = kInvalidSymbol;
    int8_t scopedRtl = -1;
    std::optional<VariableMap> scopedVars;

    // Group variant hierarchy (zero React Context)
    ShadowTag parentGroupTag = 0;
    SymbolId groupNameId = kInvalidSymbol;
    bool isGroupContainer = false;

    // Frozen & Suspended screen tracking (react-freeze / Suspense / Activity)
    bool isFrozen = false;
    RuntimeEpoch appliedEpoch = 0;

    // Reanimated 4 coexistence: props currently animated by Reanimated are not clobbered
    std::unordered_set<SymbolId> reanimatedOwnedProps;

    // Last committed style snapshot for minimal prop-diffing
    ResolvedStyleList lastAppliedStyles;
};

// Core Zero-Re-render C++20 ShadowTree Engine.
// Owns all registered ShadowNodeBindings, evaluates styles natively in C++,
// propagates group-active/group-focus variants without React Context,
// defers & flushes frozen/suspended screens, and batches RN 0.85+ ShadowTree commits.
class ShadowTreeEngine {
public:
    explicit ShadowTreeEngine(IShadowTreeDriver* driver = nullptr);

    void setDriver(IShadowTreeDriver* driver) noexcept { driver_ = driver; }

    StringInterner& interner() noexcept { return interner_; }
    VariableStore& variables() noexcept { return vars_; }
    StyleCompiler& compiler() noexcept { return compiler_; }
    DiagnosticsRingBuffer& diagnostics() noexcept { return diagnostics_; }
    const RuntimeMetrics& metrics() const noexcept { return metrics_; }

    // --- Component Lifecycle ---
    // Register a mounted ShadowNode with its className & metadata; returns initial resolved styles.
    EvalResult mountNode(
        ShadowTag tag,
        SurfaceId surfaceId,
        ComponentType componentType,
        std::string_view className,
        uint8_t stateMask = StateNone,
        SymbolId scopedThemeId = kInvalidSymbol,
        int8_t scopedRtl = -1,
        ShadowTag parentGroupTag = 0,
        SymbolId groupNameId = kInvalidSymbol,
        bool isGroupContainer = false
    );

    void unmountNode(ShadowTag tag);

    // Update a single node's className or interaction state (active/focus/disabled) directly via ShadowTree
    void updateNodeClassName(ShadowTag tag, std::string_view className);
    void updateNodeState(ShadowTag tag, uint8_t newStateMask);
    void setNodeScopedVariables(ShadowTag tag, VariableMap scopedVars);

    // --- Reanimated 4 Coexistence ---
    // Mark style properties owned by Reanimated 4 (worklets or CSS transitions) so ShadowTree
    // theme/inset commits merge cleanly without overriding active animations.
    void setReanimatedOwnedProps(ShadowTag tag, std::span<const SymbolId> propIds);

    // --- Group Variants (group-active, group-focus, group-disabled) ---
    // Propagates parent group state to all registered descendants in C++ with zero re-renders.
    uint32_t setGroupState(ShadowTag groupTag, uint8_t newGroupMask);

    // --- Frozen & Suspended Screens (react-freeze / Suspense / Activity) ---
    void setNodesFrozen(std::span<const ShadowTag> tags, bool frozen);
    // Called by Fabric UIManagerCommitHook when a suspended/frozen tree prepares to commit.
    // Returns mutations that must be injected into the first visible frame.
    std::vector<ShadowMutation> onShadowTreeWillCommit(SurfaceId surfaceId, std::span<const ShadowTag> committingTags);

    // --- Native Runtime Updates (Zero JS Roundtrips, Zero Re-renders) ---
    uint32_t setTheme(SymbolId themeId, const ThemeTransitionConfig& transition = {});
    uint32_t setColorScheme(ColorScheme scheme);
    uint32_t updateInsets(const SafeAreaInsets& insets);
    uint32_t updateDimensions(double width, double height, double fontScale, double pixelRatio);
    uint32_t setRtl(bool rtl);
    uint32_t updateVariable(SymbolId themeId, SymbolId varId, const StyleValue& val);

    // Coalesced batch update for simultaneous metric changes (e.g. device rotation updates dimensions + orientation + insets)
    uint32_t updateMetricsBatch(
        double width,
        double height,
        const SafeAreaInsets& insets,
        double fontScale
    );

    bool isNodeFrozen(ShadowTag tag) const noexcept;
    size_t activeNodeCount() const noexcept { return bindings_.size(); }

private:
    uint32_t commitAffectedNodes(uint16_t changedDepMask);
    bool computeNodeDiff(ShadowNodeBinding& binding, ShadowMutation& outMutation);
    void flushMutations(std::vector<ShadowMutation>& mutations);
    void updateDiagnosticCounts() noexcept;

    IShadowTreeDriver* driver_ = nullptr;
    StringInterner interner_;
    VariableStore vars_;
    StyleCompiler compiler_;
    DiagnosticsRingBuffer diagnostics_;
    RuntimeMetrics metrics_{};

    // Contiguous binding storage + O(1) tag -> index map
    std::vector<ShadowNodeBinding> bindings_;
    std::unordered_map<ShadowTag, size_t> tagToIndex_;

    // Group container tag -> list of descendant child tags
    std::unordered_map<ShadowTag, std::vector<ShadowTag>> groupChildren_;

    // Reusable evaluation scratch result
    EvalResult evalScratch_;
};

} // namespace uniwind::engine
