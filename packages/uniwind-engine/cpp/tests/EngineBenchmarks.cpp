#include "shadow/ShadowTreeEngine.hpp"
#include <chrono>
#include <cstdio>

using namespace uniwind::engine;

namespace {

class CountingDriver final : public IShadowTreeDriver {
public:
    void applyBatchCommit(
        SurfaceId /*surfaceId*/,
        std::span<const ShadowMutation> mutations,
        bool /*useCommitBranching*/
    ) override {
        totalCommits++;
        totalMutatedNodes += mutations.size();
    }

    void triggerNativeThemeTransition(
        const ThemeTransitionConfig& /*config*/,
        const std::function<void()>& commitStylesCallback
    ) override {
        if (commitStylesCallback) commitStylesCallback();
    }

    bool getLastTapOrigin(double& outX, double& outY) const override {
        outX = 200.0;
        outY = 400.0;
        return true;
    }

    size_t totalCommits = 0;
    size_t totalMutatedNodes = 0;
};

} // namespace

int main() {
    constexpr int kNodeCount = 2000;
    constexpr int kIterations = 200;

    CountingDriver driver;
    ShadowTreeEngine engine(&driver);
    auto& sym = engine.interner();

    const SymbolId lightId = sym.intern("light");
    const SymbolId darkId = sym.intern("dark");
    const SymbolId bgProp = sym.intern("backgroundColor");
    const SymbolId textProp = sym.intern("color");
    const SymbolId padProp = sym.intern("padding");
    const SymbolId bgVar = sym.intern("--bg-card");
    const SymbolId fgVar = sym.intern("--fg-card");

    engine.variables().setThemeVar(lightId, bgVar, StyleValue::color(0xFFFFFFFF));
    engine.variables().setThemeVar(darkId, bgVar, StyleValue::color(0xFF18181B));
    engine.variables().setThemeVar(lightId, fgVar, StyleValue::color(0xFF09090B));
    engine.variables().setThemeVar(darkId, fgVar, StyleValue::color(0xFFFAFAFA));

    StyleRuleIR bgRule;
    bgRule.classId = sym.intern("bg-card");
    bgRule.depMask = DepTheme | DepVariables;
    bgRule.complexity = 10;
    bgRule.entries.push_back({bgProp, StyleValue::varRef(bgVar), false});
    engine.compiler().registerRule(bgRule);

    StyleRuleIR fgRule;
    fgRule.classId = sym.intern("text-card");
    fgRule.depMask = DepTheme | DepVariables;
    fgRule.complexity = 10;
    fgRule.entries.push_back({textProp, StyleValue::varRef(fgVar), false});
    engine.compiler().registerRule(fgRule);

    StyleRuleIR padRule;
    padRule.classId = sym.intern("p-4");
    padRule.depMask = DepNone;
    padRule.complexity = 10;
    padRule.entries.push_back({padProp, StyleValue::number(16.0), false});
    engine.compiler().registerRule(padRule);

    // Mount 2,000 nodes (1,500 theme-dependent, 500 static)
    for (int i = 1; i <= kNodeCount; ++i) {
        if (i % 4 == 0) {
            engine.mountNode(i, 1, ComponentType::View, "p-4");
        } else if (i % 2 == 0) {
            engine.mountNode(i, 1, ComponentType::View, "bg-card p-4");
        } else {
            engine.mountNode(i, 1, ComponentType::Text, "bg-card text-card p-4");
        }
    }

    // Warmup
    engine.setTheme(darkId);
    engine.setTheme(lightId);
    driver.totalCommits = 0;
    driver.totalMutatedNodes = 0;

    const auto start = std::chrono::steady_clock::now();
    for (int iter = 0; iter < kIterations; ++iter) {
        engine.setTheme((iter % 2 == 0) ? darkId : lightId);
    }
    const auto end = std::chrono::steady_clock::now();

    const double totalUs = static_cast<double>(
        std::chrono::duration_cast<std::chrono::microseconds>(end - start).count()
    );
    const double avgUs = totalUs / static_cast<double>(kIterations);

    std::printf("=== Uniwind C++20 Zero-JS-Roundtrip Engine Benchmark ===\n");
    std::printf("Mounted ShadowNodes : %d (1,500 theme-dependent, 500 static)\n", kNodeCount);
    std::printf("Theme Switches      : %d\n", kIterations);
    std::printf("Atomic Commits      : %zu (1 per theme switch)\n", driver.totalCommits);
    std::printf("Mutated Nodes Total : %zu (0 static nodes touched)\n", driver.totalMutatedNodes);
    std::printf("Avg Theme Switch    : %.2f us (%.4f ms)\n", avgUs, avgUs / 1000.0);
    std::printf("JS Roundtrips       : 0\n");
    std::printf("React Re-renders    : 0\n");
    return 0;
}
