#include "bridge/HybridUniwindEngine.hpp"
#include "shadow/ShadowTreeEngine.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace uniwind::engine;

namespace {

class MockShadowTreeDriver final : public IShadowTreeDriver {
public:
    struct CommitRecord {
        SurfaceId surfaceId = 0;
        bool usedBranching = false;
        std::vector<ShadowMutation> mutations;
    };

    void applyBatchCommit(
        SurfaceId surfaceId,
        std::span<const ShadowMutation> mutations,
        bool useCommitBranching
    ) override {
        CommitRecord rec;
        rec.surfaceId = surfaceId;
        rec.usedBranching = useCommitBranching;
        rec.mutations.assign(mutations.begin(), mutations.end());
        commits.push_back(std::move(rec));
    }

    void triggerNativeThemeTransition(
        const ThemeTransitionConfig& config,
        const std::function<void()>& commitStylesCallback
    ) override {
        lastTransition = config;
        transitionTriggeredCount++;
        if (commitStylesCallback) {
            commitStylesCallback();
        }
    }

    bool getLastTapOrigin(double& outX, double& outY) const override {
        if (!hasTap) return false;
        outX = tapX;
        outY = tapY;
        return true;
    }

    void reset() {
        commits.clear();
        transitionTriggeredCount = 0;
        lastTransition = {};
    }

    std::vector<CommitRecord> commits;
    ThemeTransitionConfig lastTransition{};
    int transitionTriggeredCount = 0;
    bool hasTap = false;
    double tapX = 0.0;
    double tapY = 0.0;
};

const ResolvedProp* findProp(const ResolvedStyleList& list, SymbolId propId) {
    for (const auto& p : list) {
        if (p.propId == propId) return &p;
    }
    return nullptr;
}

void testZeroRerenderThemeAndVars() {
    MockShadowTreeDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId lightId = sym.intern("light");
    const SymbolId darkId = sym.intern("dark");
    const SymbolId bgProp = sym.intern("backgroundColor");
    const SymbolId bgVar = sym.intern("--color-surface");
    const SymbolId clsBgSurface = sym.intern("bg-surface");
    const SymbolId clsStatic = sym.intern("p-4");
    const SymbolId padProp = sym.intern("padding");

    engine.variables().setThemeVar(lightId, bgVar, StyleValue::color(0xFFFFFFFF));
    engine.variables().setThemeVar(darkId, bgVar, StyleValue::color(0xFF111827));

    StyleRuleIR themeRule;
    themeRule.classId = clsBgSurface;
    themeRule.depMask = DepTheme | DepVariables;
    themeRule.complexity = 10;
    themeRule.entries.push_back({bgProp, StyleValue::varRef(bgVar), false});
    engine.compiler().registerRule(themeRule);

    StyleRuleIR staticRule;
    staticRule.classId = clsStatic;
    staticRule.depMask = DepNone;
    staticRule.complexity = 10;
    staticRule.entries.push_back({padProp, StyleValue::number(16.0), false});
    engine.compiler().registerRule(staticRule);

    // Mount 2 nodes: node 1 depends on theme, node 2 is static
    auto res1 = engine.mountNode(101, 1, ComponentType::View, "bg-surface p-4");
    auto res2 = engine.mountNode(102, 1, ComponentType::View, "p-4");

    assert(findProp(res1.props, bgProp)->value.u32Val == 0xFFFFFFFF);
    assert(findProp(res2.props, padProp)->value.numberVal == 16.0);

    // Switch theme -> ONLY node 101 should receive a ShadowTree commit!
    const uint32_t updated = engine.setTheme(darkId);
    assert(updated == 1);
    assert(driver.commits.size() == 1);
    assert(driver.commits[0].usedBranching == true);
    assert(driver.commits[0].mutations.size() == 1);
    assert(driver.commits[0].mutations[0].tag == 101);
    assert(findProp(driver.commits[0].mutations[0].changedProps, bgProp)->value.u32Val == 0xFF111827);

    std::printf("[PASS] testZeroRerenderThemeAndVars\n");
}

void testTapPointNativeThemeTransition() {
    MockShadowTreeDriver driver;
    driver.hasTap = true;
    driver.tapX = 312.5;
    driver.tapY = 78.0;

    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId darkId = sym.intern("dark");
    ThemeTransitionConfig cfg;
    cfg.preset = ThemeTransitionPreset::CircleFromTap;
    cfg.durationMs = 420;

    engine.setTheme(darkId, cfg);

    assert(driver.transitionTriggeredCount == 1);
    assert(driver.lastTransition.preset == ThemeTransitionPreset::CircleFromTap);
    assert(driver.lastTransition.hasExplicitOrigin == true);
    assert(std::abs(driver.lastTransition.originX - 312.5) < 0.001);
    assert(std::abs(driver.lastTransition.originY - 78.0) < 0.001);
    assert(driver.lastTransition.durationMs == 420);

    std::printf("[PASS] testTapPointNativeThemeTransition\n");
}

void testGroupVariantsPropagation() {
    MockShadowTreeDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId textColorProp = sym.intern("color");
    const SymbolId clsBase = sym.intern("text-gray");
    const SymbolId clsGroupActive = sym.intern("group-active:text-blue");
    const SymbolId clsGroupFocus = sym.intern("group-focus:text-green");

    StyleRuleIR baseRule;
    baseRule.classId = clsBase;
    baseRule.complexity = 10;
    baseRule.entries.push_back({textColorProp, StyleValue::color(0xFF6B7280), false});
    engine.compiler().registerRule(baseRule);

    StyleRuleIR groupActiveRule;
    groupActiveRule.classId = clsGroupActive;
    groupActiveRule.requiredGroupMask = GroupStateActive;
    groupActiveRule.complexity = 20;
    groupActiveRule.entries.push_back({textColorProp, StyleValue::color(0xFF2563EB), false});
    engine.compiler().registerRule(groupActiveRule);

    StyleRuleIR groupFocusRule;
    groupFocusRule.classId = clsGroupFocus;
    groupFocusRule.requiredGroupMask = GroupStateFocus;
    groupFocusRule.complexity = 25;
    groupFocusRule.entries.push_back({textColorProp, StyleValue::color(0xFF16A34A), false});
    engine.compiler().registerRule(groupFocusRule);

    // Mount parent Pressable as group container (tag 200) and two children (201, 202)
    engine.mountNode(200, 1, ComponentType::Pressable, "", StateNone, kInvalidSymbol, -1, 0, kInvalidSymbol, true);
    auto child1 = engine.mountNode(201, 1, ComponentType::Text, "text-gray group-active:text-blue group-focus:text-green", StateNone, kInvalidSymbol, -1, 200);
    auto child2 = engine.mountNode(202, 1, ComponentType::Text, "text-gray", StateNone, kInvalidSymbol, -1, 200);

    assert(findProp(child1.props, textColorProp)->value.u32Val == 0xFF6B7280);
    assert(findProp(child2.props, textColorProp)->value.u32Val == 0xFF6B7280);

    // Press parent group -> ONLY child 201 mutates, zero React Context!
    uint32_t affected = engine.setGroupState(200, GroupStateActive);
    assert(affected == 1);
    assert(driver.commits.size() == 1);
    assert(driver.commits[0].mutations[0].tag == 201);
    assert(findProp(driver.commits[0].mutations[0].changedProps, textColorProp)->value.u32Val == 0xFF2563EB);

    // Focus parent group -> child 201 transitions to green
    driver.reset();
    affected = engine.setGroupState(200, GroupStateFocus);
    assert(affected == 1);
    assert(findProp(driver.commits[0].mutations[0].changedProps, textColorProp)->value.u32Val == 0xFF16A34A);

    std::printf("[PASS] testGroupVariantsPropagation\n");
}

void testFrozenAndSuspendedScreens() {
    MockShadowTreeDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId lightId = sym.intern("light");
    const SymbolId darkId = sym.intern("dark");
    const SymbolId bgProp = sym.intern("backgroundColor");
    const SymbolId bgVar = sym.intern("--bg");
    const SymbolId clsBg = sym.intern("bg-app");

    engine.variables().setThemeVar(lightId, bgVar, StyleValue::color(0xFFFAFAFA));
    engine.variables().setThemeVar(darkId, bgVar, StyleValue::color(0xFF09090B));

    StyleRuleIR rule;
    rule.classId = clsBg;
    rule.depMask = DepTheme | DepVariables;
    rule.complexity = 10;
    rule.entries.push_back({bgProp, StyleValue::varRef(bgVar), false});
    engine.compiler().registerRule(rule);

    engine.mountNode(301, 1, ComponentType::View, "bg-app");
    engine.mountNode(302, 1, ComponentType::View, "bg-app");

    // Freeze screen containing node 302 (e.g. inactive tab via react-freeze / Suspense)
    const ShadowTag frozenTags[] = {302};
    engine.setNodesFrozen(frozenTags, true);
    assert(engine.isNodeFrozen(302) == true);

    // Switch theme while 302 is frozen -> only active node 301 commits now
    uint32_t updated = engine.setTheme(darkId);
    assert(updated == 1);
    assert(driver.commits.size() == 1);
    assert(driver.commits[0].mutations[0].tag == 301);

    // Unfreeze via Fabric onShadowTreeWillCommit -> 302 synchronously gets dark theme on first frame!
    auto injected = engine.onShadowTreeWillCommit(1, frozenTags);
    assert(injected.size() == 1);
    assert(injected[0].tag == 302);
    assert(findProp(injected[0].changedProps, bgProp)->value.u32Val == 0xFF09090B);
    assert(engine.isNodeFrozen(302) == false);

    std::printf("[PASS] testFrozenAndSuspendedScreens\n");
}

void testNativeInsetsAndViewportUnits() {
    MockShadowTreeDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId padTopProp = sym.intern("paddingTop");
    const SymbolId widthProp = sym.intern("width");
    const SymbolId clsPtSafe = sym.intern("pt-safe");
    const SymbolId clsHalfVw = sym.intern("w-50vw");

    StyleRuleIR insetRule;
    insetRule.classId = clsPtSafe;
    insetRule.depMask = DepInsets;
    insetRule.complexity = 10;
    insetRule.entries.push_back({padTopProp, StyleValue::inset(InsetEdge::Top, 1.0, 8.0), false});
    engine.compiler().registerRule(insetRule);

    StyleRuleIR vwRule;
    vwRule.classId = clsHalfVw;
    vwRule.depMask = DepDimensions;
    vwRule.complexity = 10;
    vwRule.entries.push_back({widthProp, StyleValue::vw(50.0), false});
    engine.compiler().registerRule(vwRule);

    auto init = engine.mountNode(401, 1, ComponentType::View, "pt-safe w-50vw");
    assert(std::abs(findProp(init.props, padTopProp)->value.numberVal - 8.0) < 0.001);
    assert(std::abs(findProp(init.props, widthProp)->value.numberVal - 195.0) < 0.001);

    // Rotate device: coalesced single-commit batch updates both inset and vw!
    const uint32_t updated = engine.updateMetricsBatch(
        844.0, 390.0, SafeAreaInsets{47.0, 34.0, 21.0, 34.0, 0.0}, 1.0
    );
    assert(updated == 1);
    assert(driver.commits.size() == 1);
    assert(std::abs(findProp(driver.commits[0].mutations[0].changedProps, padTopProp)->value.numberVal - 55.0) < 0.001);
    assert(std::abs(findProp(driver.commits[0].mutations[0].changedProps, widthProp)->value.numberVal - 422.0) < 0.001);

    std::printf("[PASS] testNativeInsetsAndViewportUnits\n");
}

void testDefaultComponentStylesAndReanimatedCoexistence() {
    MockShadowTreeDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId fontSizeProp = sym.intern("fontSize");
    const SymbolId colorProp = sym.intern("color");
    const SymbolId opacityProp = sym.intern("opacity");
    const SymbolId clsBig = sym.intern("text-xl");
    const SymbolId clsFade = sym.intern("opacity-50");

    // Default style for all <Text> components
    StyleRuleIR defaultText;
    defaultText.depMask = DepTheme;
    defaultText.entries.push_back({fontSizeProp, StyleValue::number(15.0), false});
    defaultText.entries.push_back({colorProp, StyleValue::color(0xFF111111), false});
    engine.compiler().registerDefaultRule(ComponentType::Text, defaultText);

    // Class override for fontSize
    StyleRuleIR bigRule;
    bigRule.classId = clsBig;
    bigRule.complexity = 10;
    bigRule.entries.push_back({fontSizeProp, StyleValue::number(24.0), false});
    engine.compiler().registerRule(bigRule);

    StyleRuleIR fadeRule;
    fadeRule.classId = clsFade;
    fadeRule.depMask = DepTheme;
    fadeRule.complexity = 10;
    fadeRule.entries.push_back({opacityProp, StyleValue::number(0.5), false});
    engine.compiler().registerRule(fadeRule);

    // Mount Text with no className -> gets default styles
    auto resDefault = engine.mountNode(501, 1, ComponentType::Text, "");
    assert(findProp(resDefault.props, fontSizeProp)->value.numberVal == 15.0);
    assert(findProp(resDefault.props, colorProp)->value.u32Val == 0xFF111111);

    // Mount Text with text-xl -> overrides fontSize but keeps default color
    auto resOverride = engine.mountNode(502, 1, ComponentType::Text, "text-xl");
    assert(findProp(resOverride.props, fontSizeProp)->value.numberVal == 24.0);
    assert(findProp(resOverride.props, colorProp)->value.u32Val == 0xFF111111);

    // Reanimated 4 coexistence: mark opacity as Reanimated-owned on node 502
    const SymbolId owned[] = {opacityProp};
    engine.setReanimatedOwnedProps(502, owned);
    engine.updateNodeClassName(502, "text-xl opacity-50");
    // Opacity change must be filtered out so Reanimated's animation is not clobbered!
    assert(driver.commits.empty());

    std::printf("[PASS] testDefaultComponentStylesAndReanimatedCoexistence\n");
}

void testDiagnosticsRingBuffer() {
    MockShadowTreeDriver driver;
    ShadowTreeEngine engine(&driver);
    engine.diagnostics().reset();
    engine.diagnostics().setEnabled(true);

    engine.mountNode(601, 1, ComponentType::View, "");
    engine.unmountNode(601);

    const auto stats = engine.diagnostics().stats();
    assert(stats.totalMounts == 1);
    assert(stats.totalUnmounts == 1);
    assert(stats.activeNodes == 0);

    const auto events = engine.diagnostics().drainRecent(10);
    assert(events.size() == 2);
    assert(events[0].kind == DiagnosticEventKind::Mount);
    assert(events[1].kind == DiagnosticEventKind::Unmount);

    std::printf("[PASS] testDiagnosticsRingBuffer\n");
}

} // namespace

int main() {
    testZeroRerenderThemeAndVars();
    testTapPointNativeThemeTransition();
    testGroupVariantsPropagation();
    testFrozenAndSuspendedScreens();
    testNativeInsetsAndViewportUnits();
    testDefaultComponentStylesAndReanimatedCoexistence();
    testDiagnosticsRingBuffer();
    std::printf("\nAll C++20 Uniwind Engine tests PASSED!\n");
    return 0;
}
