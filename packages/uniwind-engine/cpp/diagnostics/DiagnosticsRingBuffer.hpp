#pragma once

#include "../core/Types.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <vector>

namespace uniwind::engine {

enum class DiagnosticEventKind : uint8_t {
    Mount = 0,
    Unmount,
    ShadowCommit,
    CommitBranch,
    GroupPropagate,
    FrozenDefer,
    FrozenFlush,
    ThemeTransition,
    InsetsUpdate,
    DefaultStyleApply,
};

struct DiagnosticEvent {
    DiagnosticEventKind kind = DiagnosticEventKind::Mount;
    ShadowTag tag = 0;
    uint32_t nodesAffected = 0;
    uint32_t durationUs = 0;
    uint16_t depMask = 0;
    uint64_t timestampUs = 0;
};

struct DiagnosticsStats {
    uint64_t totalMounts = 0;
    uint64_t totalUnmounts = 0;
    uint64_t totalShadowCommits = 0;
    uint64_t totalNodesUpdated = 0;
    uint64_t totalRerendersAvoided = 0;
    uint64_t totalGroupPropagations = 0;
    uint64_t totalFrozenDefers = 0;
    uint64_t totalFrozenFlushes = 0;
    uint32_t activeNodes = 0;
    uint32_t frozenNodes = 0;
    uint32_t lastCommitDurationUs = 0;
    uint32_t peakCommitDurationUs = 0;
};

// Zero-allocation fixed-capacity ring buffer for dev-time Shadow Tree Diagnostics.
// Compiles to zero-cost no-ops when UNIWIND_DIAGNOSTICS == 0.
class DiagnosticsRingBuffer {
public:
    static constexpr size_t kCapacity = 1024;
    static constexpr size_t kMask = kCapacity - 1;

    void setEnabled(bool enabled) noexcept {
        enabled_.store(enabled, std::memory_order_relaxed);
    }

    bool isEnabled() const noexcept {
#if UNIWIND_DIAGNOSTICS
        return enabled_.load(std::memory_order_relaxed);
#else
        return false;
#endif
    }

    void record(
        DiagnosticEventKind kind,
        ShadowTag tag,
        uint32_t nodesAffected = 1,
        uint32_t durationUs = 0,
        uint16_t depMask = 0
    ) noexcept {
#if UNIWIND_DIAGNOSTICS
        updateCounters(kind, nodesAffected, durationUs);
        if (!enabled_.load(std::memory_order_relaxed)) {
            return;
        }
        const uint64_t idx = writeCursor_.fetch_add(1, std::memory_order_relaxed);
        auto& slot = buffer_[idx & kMask];
        slot.kind = kind;
        slot.tag = tag;
        slot.nodesAffected = nodesAffected;
        slot.durationUs = durationUs;
        slot.depMask = depMask;
        slot.timestampUs = nowUs();
#else
        (void)kind; (void)tag; (void)nodesAffected; (void)durationUs; (void)depMask;
#endif
    }

    void setNodeCounts(uint32_t active, uint32_t frozen) noexcept {
#if UNIWIND_DIAGNOSTICS
        activeNodes_.store(active, std::memory_order_relaxed);
        frozenNodes_.store(frozen, std::memory_order_relaxed);
#else
        (void)active; (void)frozen;
#endif
    }

    DiagnosticsStats stats() const noexcept {
        DiagnosticsStats s{};
#if UNIWIND_DIAGNOSTICS
        s.totalMounts = totalMounts_.load(std::memory_order_relaxed);
        s.totalUnmounts = totalUnmounts_.load(std::memory_order_relaxed);
        s.totalShadowCommits = totalShadowCommits_.load(std::memory_order_relaxed);
        s.totalNodesUpdated = totalNodesUpdated_.load(std::memory_order_relaxed);
        s.totalRerendersAvoided = totalRerendersAvoided_.load(std::memory_order_relaxed);
        s.totalGroupPropagations = totalGroupPropagations_.load(std::memory_order_relaxed);
        s.totalFrozenDefers = totalFrozenDefers_.load(std::memory_order_relaxed);
        s.totalFrozenFlushes = totalFrozenFlushes_.load(std::memory_order_relaxed);
        s.activeNodes = activeNodes_.load(std::memory_order_relaxed);
        s.frozenNodes = frozenNodes_.load(std::memory_order_relaxed);
        s.lastCommitDurationUs = lastCommitDurationUs_.load(std::memory_order_relaxed);
        s.peakCommitDurationUs = peakCommitDurationUs_.load(std::memory_order_relaxed);
#endif
        return s;
    }

    std::vector<DiagnosticEvent> drainRecent(size_t maxCount = 128) const {
        std::vector<DiagnosticEvent> out;
#if UNIWIND_DIAGNOSTICS
        const uint64_t total = writeCursor_.load(std::memory_order_relaxed);
        const size_t available = static_cast<size_t>(std::min<uint64_t>(total, kCapacity));
        const size_t count = std::min(available, maxCount);
        out.reserve(count);
        const uint64_t start = total - count;
        for (size_t i = 0; i < count; ++i) {
            out.push_back(buffer_[(start + i) & kMask]);
        }
#else
        (void)maxCount;
#endif
        return out;
    }

    void reset() noexcept {
#if UNIWIND_DIAGNOSTICS
        writeCursor_.store(0, std::memory_order_relaxed);
        totalMounts_.store(0, std::memory_order_relaxed);
        totalUnmounts_.store(0, std::memory_order_relaxed);
        totalShadowCommits_.store(0, std::memory_order_relaxed);
        totalNodesUpdated_.store(0, std::memory_order_relaxed);
        totalRerendersAvoided_.store(0, std::memory_order_relaxed);
        totalGroupPropagations_.store(0, std::memory_order_relaxed);
        totalFrozenDefers_.store(0, std::memory_order_relaxed);
        totalFrozenFlushes_.store(0, std::memory_order_relaxed);
        lastCommitDurationUs_.store(0, std::memory_order_relaxed);
        peakCommitDurationUs_.store(0, std::memory_order_relaxed);
#endif
    }

    static uint64_t nowUs() noexcept {
        using namespace std::chrono;
        return static_cast<uint64_t>(
            duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count()
        );
    }

private:
    void updateCounters(DiagnosticEventKind kind, uint32_t nodesAffected, uint32_t durationUs) noexcept {
        switch (kind) {
            case DiagnosticEventKind::Mount:
                totalMounts_.fetch_add(1, std::memory_order_relaxed);
                break;
            case DiagnosticEventKind::Unmount:
                totalUnmounts_.fetch_add(1, std::memory_order_relaxed);
                break;
            case DiagnosticEventKind::ShadowCommit:
            case DiagnosticEventKind::CommitBranch:
                totalShadowCommits_.fetch_add(1, std::memory_order_relaxed);
                totalNodesUpdated_.fetch_add(nodesAffected, std::memory_order_relaxed);
                totalRerendersAvoided_.fetch_add(nodesAffected, std::memory_order_relaxed);
                lastCommitDurationUs_.store(durationUs, std::memory_order_relaxed);
                {
                    uint32_t prev = peakCommitDurationUs_.load(std::memory_order_relaxed);
                    while (durationUs > prev &&
                           !peakCommitDurationUs_.compare_exchange_weak(prev, durationUs, std::memory_order_relaxed)) {
                    }
                }
                break;
            case DiagnosticEventKind::GroupPropagate:
                totalGroupPropagations_.fetch_add(1, std::memory_order_relaxed);
                totalRerendersAvoided_.fetch_add(nodesAffected, std::memory_order_relaxed);
                break;
            case DiagnosticEventKind::FrozenDefer:
                totalFrozenDefers_.fetch_add(nodesAffected, std::memory_order_relaxed);
                break;
            case DiagnosticEventKind::FrozenFlush:
                totalFrozenFlushes_.fetch_add(nodesAffected, std::memory_order_relaxed);
                break;
            case DiagnosticEventKind::ThemeTransition:
            case DiagnosticEventKind::InsetsUpdate:
            case DiagnosticEventKind::DefaultStyleApply:
                break;
        }
    }

    std::atomic<bool> enabled_{true};
    std::atomic<uint64_t> writeCursor_{0};
    std::array<DiagnosticEvent, kCapacity> buffer_{};

    std::atomic<uint64_t> totalMounts_{0};
    std::atomic<uint64_t> totalUnmounts_{0};
    std::atomic<uint64_t> totalShadowCommits_{0};
    std::atomic<uint64_t> totalNodesUpdated_{0};
    std::atomic<uint64_t> totalRerendersAvoided_{0};
    std::atomic<uint64_t> totalGroupPropagations_{0};
    std::atomic<uint64_t> totalFrozenDefers_{0};
    std::atomic<uint64_t> totalFrozenFlushes_{0};
    std::atomic<uint32_t> activeNodes_{0};
    std::atomic<uint32_t> frozenNodes_{0};
    std::atomic<uint32_t> lastCommitDurationUs_{0};
    std::atomic<uint32_t> peakCommitDurationUs_{0};
};

} // namespace uniwind::engine
