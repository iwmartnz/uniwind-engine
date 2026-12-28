#include "ShadowTreeEngine.hpp"
#include <algorithm>

namespace uniwind::engine {

ShadowTreeEngine::ShadowTreeEngine(IShadowTreeDriver* driver)
    : driver_(driver), compiler_(interner_, vars_) {
    metrics_.currentThemeId = interner_.intern("light");
    bindings_.reserve(256);
    tagToIndex_.reserve(256);
}

EvalResult ShadowTreeEngine::mountNode(
    ShadowTag tag,
    SurfaceId surfaceId,
    ComponentType componentType,
    std::string_view className,
    uint8_t stateMask,
    SymbolId scopedThemeId,
    int8_t scopedRtl,
    ShadowTag parentGroupTag,
    SymbolId groupNameId,
    bool isGroupContainer
) {
    // If re-mounting an existing tag, cleanly remove old registration first
    if (tagToIndex_.find(tag) != tagToIndex_.end()) {
        unmountNode(tag);
    }

    ShadowNodeBinding binding{};
    binding.tag = tag;
    binding.surfaceId = surfaceId;
    binding.componentType = componentType;
    binding.stateMask = stateMask;
    binding.scopedThemeId = scopedThemeId;
    binding.scopedRtl = scopedRtl;
    binding.parentGroupTag = parentGroupTag;
    binding.groupNameId = groupNameId;
    binding.isGroupContainer = isGroupContainer;

    if (parentGroupTag != 0) {
        auto it = tagToIndex_.find(parentGroupTag);
        if (it != tagToIndex_.end()) {
            binding.groupMask = bindings_[it->second].groupMask;
            if (binding.groupNameId == kInvalidSymbol) {
                binding.groupNameId = bindings_[it->second].groupNameId;
            }
        }
        groupChildren_[parentGroupTag].push_back(tag);
    }

    binding.classListHash = compiler_.tokenizeClassName(className, binding.classIds);

    EvalContext ctx{};
    ctx.componentType = binding.componentType;
    ctx.stateMask = binding.stateMask;
    ctx.groupMask = binding.groupMask;
    ctx.activeGroupNameId = binding.groupNameId;
    ctx.scopedThemeId = binding.scopedThemeId;
    ctx.scopedRtl = binding.scopedRtl;

    EvalResult initial{};
    compiler_.evaluate(binding.classIds, binding.classListHash, ctx, metrics_, initial);
    binding.depMask = initial.depMask;
    binding.appliedEpoch = metrics_.epoch;
    binding.lastAppliedStyles = initial.props;

    const size_t newIdx = bindings_.size();
    bindings_.push_back(std::move(binding));
    tagToIndex_[tag] = newIdx;

    diagnostics_.record(DiagnosticEventKind::Mount, tag, 1, 0, initial.depMask);
    updateDiagnosticCounts();
    return initial;
}

void ShadowTreeEngine::unmountNode(ShadowTag tag) {
    auto it = tagToIndex_.find(tag);
    if (it == tagToIndex_.end()) {
        return;
    }

    const size_t idx = it->second;
    const ShadowTag parentGroup = bindings_[idx].parentGroupTag;
    const bool wasGroup = bindings_[idx].isGroupContainer;

    if (parentGroup != 0) {
        auto git = groupChildren_.find(parentGroup);
        if (git != groupChildren_.end()) {
            auto& children = git->second;
            children.erase(std::remove(children.begin(), children.end(), tag), children.end());
        }
    }
    if (wasGroup) {
        auto git = groupChildren_.find(tag);
        if (git != groupChildren_.end()) {
            std::vector<ShadowMutation> resetBatch;
            for (ShadowTag childTag : git->second) {
                auto cit = tagToIndex_.find(childTag);
                if (cit == tagToIndex_.end()) continue;
                auto& child = bindings_[cit->second];
                child.parentGroupTag = 0;
                if (child.groupMask != GroupStateNone) {
                    child.groupMask = GroupStateNone;
                    if (!child.isFrozen) {
                        ShadowMutation mut{};
                        if (computeNodeDiff(child, mut)) {
                            resetBatch.push_back(std::move(mut));
                        }
                    } else {
                        child.appliedEpoch = 0;
                    }
                }
            }
            groupChildren_.erase(git);
            if (!resetBatch.empty()) {
                flushMutations(resetBatch);
            }
        }
    }

    // O(1) swap-and-pop removal from contiguous bindings_ array
    const size_t lastIdx = bindings_.size() - 1;
    if (idx != lastIdx) {
        bindings_[idx] = std::move(bindings_[lastIdx]);
        tagToIndex_[bindings_[idx].tag] = idx;
    }
    bindings_.pop_back();
    tagToIndex_.erase(it);

    diagnostics_.record(DiagnosticEventKind::Unmount, tag, 1, 0, DepNone);
    updateDiagnosticCounts();
}

void ShadowTreeEngine::updateNodeClassName(ShadowTag tag, std::string_view className) {
    auto it = tagToIndex_.find(tag);
    if (it == tagToIndex_.end()) return;

    auto& binding = bindings_[it->second];
    binding.classListHash = compiler_.tokenizeClassName(className, binding.classIds);

    if (binding.isFrozen) {
        binding.appliedEpoch = 0; // Force synchronous flush on unfreeze
        diagnostics_.record(DiagnosticEventKind::FrozenDefer, tag, 1, 0, DepAll);
        return;
    }

    ShadowMutation mut{};
    if (computeNodeDiff(binding, mut)) {
        std::vector<ShadowMutation> batch;
        batch.push_back(std::move(mut));
        flushMutations(batch);
    }
}

void ShadowTreeEngine::updateNodeState(ShadowTag tag, uint8_t newStateMask) {
    auto it = tagToIndex_.find(tag);
    if (it == tagToIndex_.end()) return;

    auto& binding = bindings_[it->second];
    if (binding.stateMask == newStateMask) return;
    binding.stateMask = newStateMask;

    if (binding.isFrozen) {
        diagnostics_.record(DiagnosticEventKind::FrozenDefer, tag, 1, 0, DepNone);
        return;
    }

    ShadowMutation mut{};
    if (computeNodeDiff(binding, mut)) {
        std::vector<ShadowMutation> batch;
        batch.push_back(std::move(mut));
        flushMutations(batch);
    }
}

void ShadowTreeEngine::setNodeScopedVariables(ShadowTag tag, VariableMap scopedVars) {
    auto it = tagToIndex_.find(tag);
    if (it == tagToIndex_.end()) return;

    auto& binding = bindings_[it->second];
    binding.scopedVars = std::move(scopedVars);

    if (binding.isFrozen) {
        diagnostics_.record(DiagnosticEventKind::FrozenDefer, tag, 1, 0, DepVariables);
        return;
    }

    ShadowMutation mut{};
    if (computeNodeDiff(binding, mut)) {
        std::vector<ShadowMutation> batch;
        batch.push_back(std::move(mut));
        flushMutations(batch);
    }
}

void ShadowTreeEngine::setReanimatedOwnedProps(ShadowTag tag, std::span<const SymbolId> propIds) {
    auto it = tagToIndex_.find(tag);
    if (it == tagToIndex_.end()) return;

    auto& owned = bindings_[it->second].reanimatedOwnedProps;
    owned.clear();
    for (SymbolId id : propIds) {
        owned.insert(id);
    }
}

uint32_t ShadowTreeEngine::setGroupState(ShadowTag groupTag, uint8_t newGroupMask) {
    const uint64_t t0 = DiagnosticsRingBuffer::nowUs();

    auto groupIt = tagToIndex_.find(groupTag);
    if (groupIt != tagToIndex_.end()) {
        bindings_[groupIt->second].groupMask = newGroupMask;
    }

    auto childrenIt = groupChildren_.find(groupTag);
    if (childrenIt == groupChildren_.end() || childrenIt->second.empty()) {
        return 0;
    }

    std::vector<ShadowMutation> batch;
    batch.reserve(childrenIt->second.size());

    for (ShadowTag childTag : childrenIt->second) {
        auto cit = tagToIndex_.find(childTag);
        if (cit == tagToIndex_.end()) continue;

        auto& child = bindings_[cit->second];
        if (child.groupMask == newGroupMask) continue;
        child.groupMask = newGroupMask;

        if (child.isFrozen) {
            diagnostics_.record(DiagnosticEventKind::FrozenDefer, childTag, 1, 0, DepNone);
            continue;
        }

        ShadowMutation mut{};
        if (computeNodeDiff(child, mut)) {
            batch.push_back(std::move(mut));
        }
    }

    const uint32_t affected = static_cast<uint32_t>(batch.size());
    if (!batch.empty()) {
        flushMutations(batch);
    }

    const uint32_t elapsed = static_cast<uint32_t>(DiagnosticsRingBuffer::nowUs() - t0);
    diagnostics_.record(DiagnosticEventKind::GroupPropagate, groupTag, affected, elapsed, DepNone);
    return affected;
}

void ShadowTreeEngine::setNodesFrozen(std::span<const ShadowTag> tags, bool frozen) {
    std::vector<ShadowMutation> flushBatch;

    for (ShadowTag tag : tags) {
        auto it = tagToIndex_.find(tag);
        if (it == tagToIndex_.end()) continue;

        auto& binding = bindings_[it->second];
        if (binding.isFrozen == frozen) continue;
        binding.isFrozen = frozen;

        // Unfreezing: if runtime epoch advanced while frozen, flush fresh styles immediately!
        if (!frozen && binding.appliedEpoch != metrics_.epoch) {
            ShadowMutation mut{};
            if (computeNodeDiff(binding, mut)) {
                flushBatch.push_back(std::move(mut));
            }
            binding.appliedEpoch = metrics_.epoch;
        }
    }

    if (!flushBatch.empty()) {
        const uint32_t count = static_cast<uint32_t>(flushBatch.size());
        flushMutations(flushBatch);
        diagnostics_.record(DiagnosticEventKind::FrozenFlush, 0, count, 0, DepAll);
    }

    updateDiagnosticCounts();
}

std::vector<ShadowMutation> ShadowTreeEngine::onShadowTreeWillCommit(
    SurfaceId surfaceId,
    std::span<const ShadowTag> committingTags
) {
    std::vector<ShadowMutation> injected;
    for (ShadowTag tag : committingTags) {
        auto it = tagToIndex_.find(tag);
        if (it == tagToIndex_.end()) continue;

        auto& binding = bindings_[it->second];
        if (binding.surfaceId != surfaceId) continue;

        // If a suspended/frozen node is committing back into the live tree with stale styles,
        // synchronously inject the up-to-date styles into this very commit!
        if (binding.appliedEpoch != metrics_.epoch) {
            binding.isFrozen = false;
            ShadowMutation mut{};
            if (computeNodeDiff(binding, mut)) {
                injected.push_back(std::move(mut));
            }
            binding.appliedEpoch = metrics_.epoch;
        }
    }

    if (!injected.empty()) {
        diagnostics_.record(
            DiagnosticEventKind::FrozenFlush,
            0,
            static_cast<uint32_t>(injected.size()),
            0,
            DepAll
        );
        updateDiagnosticCounts();
    }
    return injected;
}

uint32_t ShadowTreeEngine::setTheme(SymbolId themeId, const ThemeTransitionConfig& transition) {
    if (themeId == kInvalidSymbol || themeId == metrics_.currentThemeId) {
        return 0;
    }

    ThemeTransitionConfig resolvedTransition = transition;
    if (resolvedTransition.preset == ThemeTransitionPreset::CircleFromTap &&
        !resolvedTransition.hasExplicitOrigin &&
        driver_ != nullptr) {
        double tx = 0.0, ty = 0.0;
        if (driver_->getLastTapOrigin(tx, ty)) {
            resolvedTransition.originX = tx;
            resolvedTransition.originY = ty;
            resolvedTransition.hasExplicitOrigin = true;
        } else {
            resolvedTransition.preset = ThemeTransitionPreset::CircleCenter;
        }
    }

    uint32_t updated = 0;
    auto performCommit = [&]() {
        metrics_.currentThemeId = themeId;
        ++metrics_.epoch;
        updated = commitAffectedNodes(DepTheme | DepVariables);
    };

    if (resolvedTransition.preset != ThemeTransitionPreset::None && driver_ != nullptr) {
        diagnostics_.record(DiagnosticEventKind::ThemeTransition, 0, 0, resolvedTransition.durationMs, DepTheme);
        driver_->triggerNativeThemeTransition(resolvedTransition, performCommit);
    } else {
        performCommit();
    }

    return updated;
}

uint32_t ShadowTreeEngine::setColorScheme(ColorScheme scheme) {
    if (metrics_.colorScheme == scheme) return 0;
    metrics_.colorScheme = scheme;
    ++metrics_.epoch;
    return commitAffectedNodes(DepColorScheme | (metrics_.adaptiveThemes ? DepTheme : DepNone));
}

uint32_t ShadowTreeEngine::updateInsets(const SafeAreaInsets& insets) {
    if (metrics_.insets == insets) return 0;
    metrics_.insets = insets;
    ++metrics_.epoch;
    diagnostics_.record(DiagnosticEventKind::InsetsUpdate, 0, 0, 0, DepInsets);
    return commitAffectedNodes(DepInsets);
}

uint32_t ShadowTreeEngine::updateDimensions(
    double width,
    double height,
    double fontScale,
    double pixelRatio
) {
    uint16_t changed = DepNone;
    if (metrics_.screenWidth != width || metrics_.screenHeight != height) {
        metrics_.screenWidth = width;
        metrics_.screenHeight = height;
        changed |= DepDimensions;
        const Orientation newOrient = width > height ? Orientation::Landscape : Orientation::Portrait;
        if (metrics_.orientation != newOrient) {
            metrics_.orientation = newOrient;
            changed |= DepOrientation;
        }
    }
    if (metrics_.fontScale != fontScale) {
        metrics_.fontScale = fontScale;
        changed |= DepFontScale;
    }
    if (pixelRatio > 0.0 && metrics_.pixelRatio != pixelRatio) {
        metrics_.pixelRatio = pixelRatio;
        metrics_.hairlineWidth = 1.0 / pixelRatio;
    }
    if (changed == DepNone) return 0;

    ++metrics_.epoch;
    return commitAffectedNodes(changed);
}

uint32_t ShadowTreeEngine::setRtl(bool rtl) {
    if (metrics_.rtl == rtl) return 0;
    metrics_.rtl = rtl;
    ++metrics_.epoch;
    return commitAffectedNodes(DepRtl);
}

uint32_t ShadowTreeEngine::updateVariable(SymbolId themeId, SymbolId varId, const StyleValue& val) {
    if (themeId == kInvalidSymbol) {
        vars_.setGlobalVar(varId, val);
    } else {
        vars_.setThemeVar(themeId, varId, val);
    }
    ++metrics_.epoch;
    return commitAffectedNodes(DepVariables);
}

uint32_t ShadowTreeEngine::updateMetricsBatch(
    double width,
    double height,
    const SafeAreaInsets& insets,
    double fontScale
) {
    uint16_t changed = DepNone;
    if (metrics_.screenWidth != width || metrics_.screenHeight != height) {
        metrics_.screenWidth = width;
        metrics_.screenHeight = height;
        changed |= DepDimensions;
        const Orientation newOrient = width > height ? Orientation::Landscape : Orientation::Portrait;
        if (metrics_.orientation != newOrient) {
            metrics_.orientation = newOrient;
            changed |= DepOrientation;
        }
    }
    if (!(metrics_.insets == insets)) {
        metrics_.insets = insets;
        changed |= DepInsets;
    }
    if (metrics_.fontScale != fontScale) {
        metrics_.fontScale = fontScale;
        changed |= DepFontScale;
    }
    if (changed == DepNone) return 0;

    ++metrics_.epoch;
    return commitAffectedNodes(changed);
}

bool ShadowTreeEngine::isNodeFrozen(ShadowTag tag) const noexcept {
    auto it = tagToIndex_.find(tag);
    if (it == tagToIndex_.end()) return false;
    return bindings_[it->second].isFrozen;
}

uint32_t ShadowTreeEngine::commitAffectedNodes(uint16_t changedDepMask) {
    const uint64_t t0 = DiagnosticsRingBuffer::nowUs();

    std::vector<ShadowMutation> mutations;
    mutations.reserve(bindings_.size() / 4 + 8);
    uint32_t deferredFrozen = 0;

    // Contiguous linear scan over bindings_ (cache-line friendly, O(1) bitmask skip)
    for (auto& binding : bindings_) {
        if ((binding.depMask & changedDepMask) == 0) {
            continue;
        }

        if (binding.isFrozen) {
            ++deferredFrozen;
            continue;
        }

        ShadowMutation mut{};
        if (computeNodeDiff(binding, mut)) {
            mutations.push_back(std::move(mut));
        }
        binding.appliedEpoch = metrics_.epoch;
    }

    if (deferredFrozen > 0) {
        diagnostics_.record(DiagnosticEventKind::FrozenDefer, 0, deferredFrozen, 0, changedDepMask);
    }

    const uint32_t affected = static_cast<uint32_t>(mutations.size());
    if (!mutations.empty()) {
        flushMutations(mutations);
    }

    const uint32_t elapsed = static_cast<uint32_t>(DiagnosticsRingBuffer::nowUs() - t0);
    diagnostics_.record(DiagnosticEventKind::CommitBranch, 0, affected, elapsed, changedDepMask);
    return affected;
}

bool ShadowTreeEngine::computeNodeDiff(ShadowNodeBinding& binding, ShadowMutation& outMutation) {
    EvalContext ctx{};
    ctx.componentType = binding.componentType;
    ctx.stateMask = binding.stateMask;
    ctx.groupMask = binding.groupMask;
    ctx.activeGroupNameId = binding.groupNameId;
    ctx.scopedThemeId = binding.scopedThemeId;
    ctx.scopedRtl = binding.scopedRtl;
    ctx.scopedVars = binding.scopedVars ? &(*binding.scopedVars) : nullptr;

    compiler_.evaluate(binding.classIds, binding.classListHash, ctx, metrics_, evalScratch_);
    binding.depMask = evalScratch_.depMask;

    // Minimal sorted prop diff against lastAppliedStyles, respecting Reanimated 4 owned props
    outMutation.tag = binding.tag;
    outMutation.surfaceId = binding.surfaceId;
    outMutation.changedProps.clear();

    const auto& prev = binding.lastAppliedStyles;
    const auto& next = evalScratch_.props;

    size_t i = 0, j = 0;
    while (i < prev.size() && j < next.size()) {
        if (prev[i].propId < next[j].propId) {
            // Prop was removed (e.g. group-active released, responsive breakpoint left, theme rule inactive)
            if (binding.reanimatedOwnedProps.find(prev[i].propId) == binding.reanimatedOwnedProps.end()) {
                outMutation.changedProps.push_back(ResolvedProp{prev[i].propId, ResolvedValue::unset()});
            }
            ++i;
        } else if (next[j].propId < prev[i].propId) {
            if (binding.reanimatedOwnedProps.find(next[j].propId) == binding.reanimatedOwnedProps.end()) {
                outMutation.changedProps.push_back(next[j]);
            }
            ++j;
        } else {
            if (!(prev[i].value == next[j].value)) {
                if (binding.reanimatedOwnedProps.find(next[j].propId) == binding.reanimatedOwnedProps.end()) {
                    outMutation.changedProps.push_back(next[j]);
                }
            }
            ++i;
            ++j;
        }
    }
    while (i < prev.size()) {
        if (binding.reanimatedOwnedProps.find(prev[i].propId) == binding.reanimatedOwnedProps.end()) {
            outMutation.changedProps.push_back(ResolvedProp{prev[i].propId, ResolvedValue::unset()});
        }
        ++i;
    }
    while (j < next.size()) {
        if (binding.reanimatedOwnedProps.find(next[j].propId) == binding.reanimatedOwnedProps.end()) {
            outMutation.changedProps.push_back(next[j]);
        }
        ++j;
    }

    binding.lastAppliedStyles = next;
    return !outMutation.changedProps.empty();
}

void ShadowTreeEngine::flushMutations(std::vector<ShadowMutation>& mutations) {
    if (driver_ == nullptr || mutations.empty()) {
        return;
    }

    // Group mutations by SurfaceId so each Fabric Surface receives 1 atomic branched commit
    std::sort(
        mutations.begin(),
        mutations.end(),
        [](const ShadowMutation& a, const ShadowMutation& b) {
            return a.surfaceId < b.surfaceId;
        }
    );

    size_t start = 0;
    while (start < mutations.size()) {
        const SurfaceId surface = mutations[start].surfaceId;
        size_t end = start + 1;
        while (end < mutations.size() && mutations[end].surfaceId == surface) {
            ++end;
        }
        driver_->applyBatchCommit(
            surface,
            std::span<const ShadowMutation>(mutations.data() + start, end - start),
            /*useCommitBranching=*/true
        );
        start = end;
    }
}

void ShadowTreeEngine::updateDiagnosticCounts() noexcept {
    uint32_t frozen = 0;
    for (const auto& b : bindings_) {
        if (b.isFrozen) ++frozen;
    }
    diagnostics_.setNodeCounts(static_cast<uint32_t>(bindings_.size()), frozen);
}

} // namespace uniwind::engine
