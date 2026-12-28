#pragma once

#include "../shadow/ShadowTreeEngine.hpp"
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

namespace uniwind::engine {

// Platform callback hooks registered by iOS (UniwindEngineBridge.mm) or Android (UniwindJNI.cpp)
using PlatformTransitionCallback = std::function<void(
    const ThemeTransitionConfig& config,
    const std::function<void()>& commitStylesCallback
)>;

struct TapOrigin {
    std::atomic<double> x{-1.0};
    std::atomic<double> y{-1.0};
    std::atomic<bool> valid{false};
};

// Nitro C++ HybridObject + Platform/Fabric Bridge singleton.
// Exposes thread-safe entrypoints for JS/Nitro, iOS Swift/ObjC++, Android Kotlin/JNI,
// and RN 0.85+ Fabric UIManagerCommitHook.
class HybridUniwindEngine : public IShadowTreeDriver {
public:
    static HybridUniwindEngine& shared();

    HybridUniwindEngine();
    ~HybridUniwindEngine() override = default;

    ShadowTreeEngine& engine() noexcept { return engine_; }
    std::mutex& mutex() noexcept { return engineMutex_; }

    // --- Platform hooks (set by iOS / Android native init) ---
    void setPlatformTransitionHandler(PlatformTransitionCallback handler);
    void recordTapOrigin(double x, double y) noexcept;

    // --- IShadowTreeDriver ---
    void applyBatchCommit(
        SurfaceId surfaceId,
        std::span<const ShadowMutation> mutations,
        bool useCommitBranching
    ) override;

    void triggerNativeThemeTransition(
        const ThemeTransitionConfig& config,
        const std::function<void()>& commitStylesCallback
    ) override;

    bool getLastTapOrigin(double& outX, double& outY) const override;

    // --- Native platform push APIs (called directly from iOS/Android UI thread, zero JS) ---
    uint32_t onNativeInsetsChanged(double top, double right, double bottom, double left, double imeBottom);
    uint32_t onNativeViewportChanged(double width, double height, double fontScale, double pixelRatio);
    uint32_t onNativeMetricsBatch(
        double width,
        double height,
        double top,
        double right,
        double bottom,
        double left,
        double imeBottom,
        double fontScale
    );

#if UNIWIND_HAS_FABRIC_HEADERS
    void attachFabricUIManager(std::shared_ptr<facebook::react::UIManager> uiManager);
    void detachFabricUIManager();
#endif

private:
    std::mutex engineMutex_;
    ShadowTreeEngine engine_;
    PlatformTransitionCallback transitionHandler_;
    TapOrigin lastTap_;

#if UNIWIND_HAS_FABRIC_HEADERS
    class FabricCommitHook;
    std::shared_ptr<facebook::react::UIManager> uiManager_;
    std::shared_ptr<FabricCommitHook> commitHook_;
    std::unordered_map<ShadowTag, std::shared_ptr<const facebook::react::ShadowNodeFamily>> families_;
#endif
};

} // namespace uniwind::engine
