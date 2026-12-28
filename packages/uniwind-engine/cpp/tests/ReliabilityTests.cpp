#include "shadow/ShadowTreeEngine.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

using namespace uniwind::engine;

namespace {

class CaptureDriver final : public IShadowTreeDriver {
public:
    void applyBatchCommit(
        SurfaceId /*surfaceId*/,
        std::span<const ShadowMutation> mutations,
        bool /*useCommitBranching*/
    ) override {
        commitCount++;
        for (const auto& m : mutations) {
            allMutations.push_back(m);
        }
    }

    void triggerNativeThemeTransition(
        const ThemeTransitionConfig& /*config*/,
        const std::function<void()>& commitStylesCallback
    ) override {
        if (commitStylesCallback) commitStylesCallback();
    }

    bool getLastTapOrigin(double& outX, double& outY) const override {
        outX = 100.0;
        outY = 100.0;
        return true;
    }

    void clear() {
        commitCount = 0;
        allMutations.clear();
    }

    int commitCount = 0;
    std::vector<ShadowMutation> allMutations;
};

const ResolvedProp* findProp(const ResolvedStyleList& list, SymbolId propId) {
    for (const auto& p : list) {
        if (p.propId == propId) return &p;
    }
    return nullptr;
}

// 1. Ghost-Prop Prevention: releasing group-active / leaving breakpoint MUST emit Unset
void testNoGhostPropsOnStateRelease() {
    CaptureDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId bgProp = sym.intern("backgroundColor");
    const SymbolId opacityProp = sym.intern("opacity");

    StyleRuleIR activeBg;
    activeBg.classId = sym.intern("group-active:bg-blue");
    activeBg.requiredGroupMask = GroupStateActive;
    activeBg.complexity = 20;
    activeBg.entries.push_back({bgProp, StyleValue::color(0xFF2563EB), false});
    engine.compiler().registerRule(activeBg);

    StyleRuleIR activeOpacity;
    activeOpacity.classId = sym.intern("group-active:opacity-50");
    activeOpacity.requiredGroupMask = GroupStateActive;
    activeOpacity.complexity = 20;
    activeOpacity.entries.push_back({opacityProp, StyleValue::number(0.5), false});
    engine.compiler().registerRule(activeOpacity);

    engine.mountNode(1, 1, ComponentType::Pressable, "", StateNone, kInvalidSymbol, -1, 0, kInvalidSymbol, true);
    engine.mountNode(2, 1, ComponentType::View, "group-active:bg-blue group-active:opacity-50", StateNone, kInvalidSymbol, -1, 1);

    // Mark opacity as Reanimated-owned so engine must NEVER touch or unset it
    const SymbolId owned[] = {opacityProp};
    engine.setReanimatedOwnedProps(2, owned);

    // Press -> bgColor set, opacity skipped
    engine.setGroupState(1, GroupStateActive);
    assert(driver.allMutations.size() == 1);
    assert(findProp(driver.allMutations[0].changedProps, bgProp)->value.u32Val == 0xFF2563EB);
    assert(findProp(driver.allMutations[0].changedProps, opacityProp) == nullptr);

    // Release -> bgColor MUST emit ResolvedKind::Unset (no ghost blue background!), opacity still untouched
    driver.clear();
    engine.setGroupState(1, GroupStateNone);
    assert(driver.allMutations.size() == 1);
    const auto* unsetBg = findProp(driver.allMutations[0].changedProps, bgProp);
    assert(unsetBg != nullptr && unsetBg->value.kind == ResolvedKind::Unset);
    assert(findProp(driver.allMutations[0].changedProps, opacityProp) == nullptr);

    std::printf("[PASS] testNoGhostPropsOnStateRelease\n");
}

// 2. NaN / Infinity / Out-of-Bounds Yoga Safety
void testNaNInfinityAndClampingSafety() {
    CaptureDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId widthProp = sym.intern("width");
    const SymbolId opacityProp = sym.intern("opacity");
    const SymbolId fontSizeProp = sym.intern("fontSize");
    const SymbolId padTopProp = sym.intern("paddingTop");

    StyleRuleIR badRule;
    badRule.classId = sym.intern("bad-values");
    badRule.entries.push_back({widthProp, StyleValue::number(std::numeric_limits<double>::quiet_NaN()), false});
    badRule.entries.push_back({opacityProp, StyleValue::number(4.5), false});
    badRule.entries.push_back({fontSizeProp, StyleValue::number(-12.0), false});
    badRule.entries.push_back({padTopProp, StyleValue::inset(InsetEdge::Top, 1.0, -50.0), false});
    engine.compiler().registerRule(badRule);

    auto res = engine.mountNode(10, 1, ComponentType::Text, "bad-values");
    assert(std::isfinite(findProp(res.props, widthProp)->value.numberVal));
    assert(findProp(res.props, widthProp)->value.numberVal == 0.0);
    assert(findProp(res.props, opacityProp)->value.numberVal == 1.0);
    assert(findProp(res.props, fontSizeProp)->value.numberVal == 0.0);
    assert(findProp(res.props, padTopProp)->value.numberVal == 0.0);

    std::printf("[PASS] testNaNInfinityAndClampingSafety\n");
}

// 3. RN Post-Processing: unitless lineHeight multiplier & borderStyle default borderColor
void testRNPostProcessingLineHeightAndBorder() {
    CaptureDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId fontSizeProp = sym.intern("fontSize");
    const SymbolId lineHeightProp = sym.intern("lineHeight");
    const SymbolId borderStyleProp = sym.intern("borderStyle");
    const SymbolId borderColorProp = sym.intern("borderColor");

    StyleRuleIR textRule;
    textRule.classId = sym.intern("text-20-leading");
    textRule.entries.push_back({fontSizeProp, StyleValue::number(20.0), false});
    textRule.entries.push_back({lineHeightProp, StyleValue::number(1.5), false});
    engine.compiler().registerRule(textRule);

    StyleRuleIR borderRule;
    borderRule.classId = sym.intern("border-dashed");
    borderRule.entries.push_back({borderStyleProp, StyleValue::internedString(sym.intern("dashed")), false});
    engine.compiler().registerRule(borderRule);

    auto r1 = engine.mountNode(20, 1, ComponentType::Text, "text-20-leading border-dashed");
    assert(std::abs(findProp(r1.props, lineHeightProp)->value.numberVal - 30.0) < 0.001);
    assert(findProp(r1.props, borderColorProp)->value.u32Val == 0xFF000000);

    std::printf("[PASS] testRNPostProcessingLineHeightAndBorder\n");
}

// 4. Default Component Style Rank Isolation (even when class complexity == 0)
void testDefaultStyleNeverBeatsExplicitClass() {
    CaptureDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId colorProp = sym.intern("color");

    StyleRuleIR defRule;
    defRule.entries.push_back({colorProp, StyleValue::color(0xFF111111), false});
    engine.compiler().registerDefaultRule(ComponentType::Text, defRule);

    StyleRuleIR classRule;
    classRule.classId = sym.intern("text-red");
    classRule.complexity = 0; // Explicitly 0 to test tie-breaking!
    classRule.entries.push_back({colorProp, StyleValue::color(0xFFEF4444), false});
    engine.compiler().registerRule(classRule);

    auto res = engine.mountNode(30, 1, ComponentType::Text, "text-red");
    assert(findProp(res.props, colorProp)->value.u32Val == 0xFFEF4444);

    std::printf("[PASS] testDefaultStyleNeverBeatsExplicitClass\n");
}

// 5. Circular CSS Variable Reference Safety
void testCircularCSSVariablesDoNotHang() {
    CaptureDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId varA = sym.intern("--a");
    const SymbolId varB = sym.intern("--b");
    const SymbolId bgProp = sym.intern("backgroundColor");

    engine.variables().setGlobalVar(varA, StyleValue::varRef(varB, 0.0, 0xFF123456));
    engine.variables().setGlobalVar(varB, StyleValue::varRef(varA, 0.0, 0xFF654321));

    StyleRuleIR rule;
    rule.classId = sym.intern("bg-loop");
    rule.entries.push_back({bgProp, StyleValue::varRef(varA, 0.0, 0xFFABCDEF), false});
    engine.compiler().registerRule(rule);

    auto res = engine.mountNode(40, 1, ComponentType::View, "bg-loop");
    assert(findProp(res.props, bgProp) != nullptr);
    assert(findProp(res.props, bgProp)->value.kind == ResolvedKind::Color);

    std::printf("[PASS] testCircularCSSVariablesDoNotHang\n");
}

// 6. Parent Group Unmount Resets Orphaned Children (no stuck active state!)
void testParentGroupUnmountResetsChildren() {
    CaptureDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId bgProp = sym.intern("backgroundColor");
    StyleRuleIR activeBg;
    activeBg.classId = sym.intern("group-active:bg-blue");
    activeBg.requiredGroupMask = GroupStateActive;
    activeBg.complexity = 20;
    activeBg.entries.push_back({bgProp, StyleValue::color(0xFF2563EB), false});
    engine.compiler().registerRule(activeBg);

    engine.mountNode(50, 1, ComponentType::Pressable, "", StateNone, kInvalidSymbol, -1, 0, kInvalidSymbol, true);
    engine.mountNode(51, 1, ComponentType::View, "group-active:bg-blue", StateNone, kInvalidSymbol, -1, 50);

    engine.setGroupState(50, GroupStateActive);
    driver.clear();

    // Unmount parent group while pressed -> child 51 MUST reset its backgroundColor via Unset!
    engine.unmountNode(50);
    assert(driver.allMutations.size() == 1);
    assert(driver.allMutations[0].tag == 51);
    assert(findProp(driver.allMutations[0].changedProps, bgProp)->value.kind == ResolvedKind::Unset);

    std::printf("[PASS] testParentGroupUnmountResetsChildren\n");
}

// 7. ScopedTheme & ScopedVariables Isolation (no global cache pollution!)
void testScopedThemeAndScopedVariablesIsolation() {
    CaptureDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId lightId = sym.intern("light");
    const SymbolId darkId = sym.intern("dark");
    const SymbolId bgProp = sym.intern("backgroundColor");
    const SymbolId bgVar = sym.intern("--bg");

    engine.variables().setThemeVar(lightId, bgVar, StyleValue::color(0xFFFFFFFF));
    engine.variables().setThemeVar(darkId, bgVar, StyleValue::color(0xFF000000));

    StyleRuleIR rule;
    rule.classId = sym.intern("bg-token");
    rule.depMask = DepTheme | DepVariables;
    rule.complexity = 10;
    rule.entries.push_back({bgProp, StyleValue::varRef(bgVar), false});
    engine.compiler().registerRule(rule);

    // Node 60: global theme; Node 61: ScopedTheme("dark"); Node 62: ScopedVariables override
    auto n60 = engine.mountNode(60, 1, ComponentType::View, "bg-token");
    auto n61 = engine.mountNode(61, 1, ComponentType::View, "bg-token", StateNone, darkId);
    auto n62 = engine.mountNode(62, 1, ComponentType::View, "bg-token");

    assert(findProp(n60.props, bgProp)->value.u32Val == 0xFFFFFFFF);
    assert(findProp(n61.props, bgProp)->value.u32Val == 0xFF000000);

    VariableMap customVars;
    customVars[bgVar] = StyleValue::color(0xFFFF00FF);
    engine.setNodeScopedVariables(62, customVars);

    // Toggle global theme to dark -> ScopedTheme(61) must NOT be mutated!
    driver.clear();
    engine.setTheme(darkId);
    for (const auto& m : driver.allMutations) {
        assert(m.tag != 61);
        assert(m.tag != 62); // Scoped variable overrides theme var, so resolved value didn't change!
    }
    assert(driver.allMutations.size() == 1 && driver.allMutations[0].tag == 60);

    std::printf("[PASS] testScopedThemeAndScopedVariablesIsolation\n");
}

// 8. Frozen updateNodeClassName Deferral & Synchronous Unfreeze Flush
void testFrozenClassNameUpdateDefersAndFlushes() {
    CaptureDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId padProp = sym.intern("padding");
    StyleRuleIR p4;
    p4.classId = sym.intern("p-4");
    p4.entries.push_back({padProp, StyleValue::number(16.0), false});
    engine.compiler().registerRule(p4);

    StyleRuleIR p8;
    p8.classId = sym.intern("p-8");
    p8.entries.push_back({padProp, StyleValue::number(32.0), false});
    engine.compiler().registerRule(p8);

    engine.mountNode(70, 1, ComponentType::View, "p-4");
    const ShadowTag frozen[] = {70};
    engine.setNodesFrozen(frozen, true);
    driver.clear();

    // Update className while frozen -> 0 commits now!
    engine.updateNodeClassName(70, "p-8");
    assert(driver.commitCount == 0);

    // Unfreeze -> flushes padding: 32 immediately!
    engine.setNodesFrozen(frozen, false);
    assert(driver.commitCount == 1);
    assert(findProp(driver.allMutations[0].changedProps, padProp)->value.numberVal == 32.0);

    std::printf("[PASS] testFrozenClassNameUpdateDefersAndFlushes\n");
}

// 9. High-Churn 10,000-Node Mount/Unmount Memory & Index Integrity Stress Test
void testHighChurnMountUnmountIntegrity() {
    CaptureDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId lightId = sym.intern("light");
    const SymbolId darkId = sym.intern("dark");
    const SymbolId bgProp = sym.intern("backgroundColor");
    const SymbolId bgVar = sym.intern("--bg");
    engine.variables().setThemeVar(lightId, bgVar, StyleValue::color(0xFFFFFFFF));
    engine.variables().setThemeVar(darkId, bgVar, StyleValue::color(0xFF111111));

    StyleRuleIR rule;
    rule.classId = sym.intern("bg-main");
    rule.depMask = DepTheme;
    rule.entries.push_back({bgProp, StyleValue::varRef(bgVar), false});
    engine.compiler().registerRule(rule);

    for (int i = 1; i <= 10000; ++i) {
        engine.mountNode(i, 1, ComponentType::View, "bg-main");
        if (i % 3 == 0) {
            engine.unmountNode(i - 1);
        }
        if (i % 2500 == 0) {
            engine.setTheme((i / 2500) % 2 == 0 ? lightId : darkId);
        }
    }

    // Unmount all remaining nodes
    for (int i = 1; i <= 10000; ++i) {
        engine.unmountNode(i);
    }
    assert(engine.activeNodeCount() == 0);

    std::printf("[PASS] testHighChurnMountUnmountIntegrity\n");
}

} // namespace

int main() {
    testNoGhostPropsOnStateRelease();
    testNaNInfinityAndClampingSafety();
    testRNPostProcessingLineHeightAndBorder();
    testDefaultStyleNeverBeatsExplicitClass();
    testCircularCSSVariablesDoNotHang();
    testParentGroupUnmountResetsChildren();
    testScopedThemeAndScopedVariablesIsolation();
    testFrozenClassNameUpdateDefersAndFlushes();
    testHighChurnMountUnmountIntegrity();
    std::printf("\nAll 9 C++20 Reliability & Edge-Case Regression Tests PASSED!\n");
    return 0;
}
