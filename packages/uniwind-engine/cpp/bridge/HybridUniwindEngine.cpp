#include "HybridUniwindEngine.hpp"
#include <cstdio>

namespace uniwind::engine {

#if UNIWIND_HAS_FABRIC_HEADERS

namespace {

folly::dynamic resolvedPropsToDynamic(
    const ResolvedStyleList& props,
    const StringInterner& interner
) {
    folly::dynamic obj = folly::dynamic::object();
    for (const auto& p : props) {
        const std::string key(interner.resolve(p.propId));
        switch (p.value.kind) {
            case ResolvedKind::Number:
                obj[key] = p.value.numberVal;
                break;
            case ResolvedKind::Color:
                obj[key] = static_cast<int64_t>(p.value.u32Val);
                break;
            case ResolvedKind::String:
                obj[key] = std::string(interner.resolve(p.value.u32Val));
                break;
            case ResolvedKind::Percent: {
                char buf[48];
                std::snprintf(buf, sizeof(buf), "%.4g%%", p.value.numberVal);
                obj[key] = std::string(buf);
                break;
            }
            case ResolvedKind::Bool:
                obj[key] = p.value.boolVal;
                break;
            case ResolvedKind::Unset:
                obj[key] = nullptr;
                break;
        }
    }
    return obj;
}

} // namespace

// React Native 0.85+ UIManagerCommitHook for:
// 1. Synchronous Frozen/Suspended Screen flushing on first unfreeze commit
// 2. Coexistence window with Reanimated 4 ShadowTree commits
class HybridUniwindEngine::FabricCommitHook final : public facebook::react::UIManagerCommitHook {
public:
    explicit FabricCommitHook(HybridUniwindEngine& owner) : owner_(owner) {}

    void commitHookWasRegistered(const facebook::react::UIManager& /*uiManager*/) const noexcept override {}
    void commitHookWasUnregistered(const facebook::react::UIManager& /*uiManager*/) const noexcept override {}

    facebook::react::RootShadowNode::Unshared shadowTreeWillCommit(
        const facebook::react::ShadowTree& shadowTree,
        const facebook::react::RootShadowNode::Shared& /*oldRootShadowNode*/,
        const facebook::react::RootShadowNode::Unshared& newRootShadowNode
    ) noexcept override {
        std::lock_guard lock(owner_.mutex());
        // Collect tags of any committing nodes that were previously frozen/suspended
        std::vector<ShadowTag> committingTags;
        std::function<void(const facebook::react::ShadowNode&)> collect =
            [&](const facebook::react::ShadowNode& node) {
                const ShadowTag tag = node.getTag();
                if (owner_.engine().isNodeFrozen(tag)) {
                    committingTags.push_back(tag);
                }
                for (const auto& child : node.getChildren()) {
                    collect(*child);
                }
            };
        collect(*newRootShadowNode);

        if (committingTags.empty()) {
            return newRootShadowNode;
        }

        auto mutations = owner_.engine().onShadowTreeWillCommit(
            shadowTree.getSurfaceId(),
            committingTags
        );
        if (mutations.empty()) {
            return newRootShadowNode;
        }

        // Apply synchronous frozen-flush mutations into the committing root node
        auto currentRoot = newRootShadowNode;
        for (const auto& mut : mutations) {
            auto famIt = owner_.families_.find(mut.tag);
            if (famIt == owner_.families_.end()) continue;
            const auto& family = *famIt->second;
            const auto dynamicProps = resolvedPropsToDynamic(mut.changedProps, owner_.engine().interner());
            auto cloned = currentRoot->cloneTree(
                family,
                [&](const facebook::react::ShadowNode& oldNode) {
                    facebook::react::PropsParserContext parserContext{
                        family.getSurfaceId(),
                        *owner_.uiManager_->getContextContainer()
                    };
                    auto newProps = oldNode.getComponentDescriptor().cloneProps(
                        parserContext,
                        oldNode.getProps(),
                        facebook::react::RawProps(dynamicProps)
                    );
                    return oldNode.clone({.props = newProps});
                }
            );
            if (cloned != nullptr) {
                currentRoot = std::static_pointer_cast<facebook::react::RootShadowNode>(cloned);
            }
        }
        return currentRoot;
    }

private:
    HybridUniwindEngine& owner_;
};

#endif // UNIWIND_HAS_FABRIC_HEADERS

HybridUniwindEngine& HybridUniwindEngine::shared() {
    static HybridUniwindEngine instance;
    return instance;
}

HybridUniwindEngine::HybridUniwindEngine() : engine_(this) {}

void HybridUniwindEngine::setPlatformTransitionHandler(PlatformTransitionCallback handler) {
    std::lock_guard lock(engineMutex_);
    transitionHandler_ = std::move(handler);
}

void HybridUniwindEngine::recordTapOrigin(double x, double y) noexcept {
    lastTap_.x.store(x, std::memory_order_relaxed);
    lastTap_.y.store(y, std::memory_order_relaxed);
    lastTap_.valid.store(true, std::memory_order_release);
}

bool HybridUniwindEngine::getLastTapOrigin(double& outX, double& outY) const {
    if (!lastTap_.valid.load(std::memory_order_acquire)) {
        return false;
    }
    outX = lastTap_.x.load(std::memory_order_relaxed);
    outY = lastTap_.y.load(std::memory_order_relaxed);
    return true;
}

void HybridUniwindEngine::applyBatchCommit(
    SurfaceId surfaceId,
    std::span<const ShadowMutation> mutations,
    bool useCommitBranching
) {
#if UNIWIND_HAS_FABRIC_HEADERS
    if (!uiManager_ || mutations.empty()) {
        return;
    }

    // RN 0.85+ Shadow Tree Commit Branching:
    // Perform a single atomic commit on the target SurfaceId, selectively cloning only
    // the ancestor paths of mutated ShadowNodeFamilies.
    uiManager_->getShadowTreeRegistry().visit(
        surfaceId,
        [&](const facebook::react::ShadowTree& shadowTree) {
            shadowTree.commit(
                [&](const facebook::react::RootShadowNode& oldRoot)
                    -> facebook::react::RootShadowNode::Unshared {
                    auto nextRoot = std::static_pointer_cast<facebook::react::RootShadowNode>(
                        oldRoot.ShadowNode::clone({})
                    );
                    for (const auto& mut : mutations) {
                        auto famIt = families_.find(mut.tag);
                        if (famIt == families_.end()) continue;
                        const auto& family = *famIt->second;
                        const auto dynamicProps = resolvedPropsToDynamic(
                            mut.changedProps,
                            engine_.interner()
                        );
                        auto cloned = nextRoot->cloneTree(
                            family,
                            [&](const facebook::react::ShadowNode& oldNode) {
                                facebook::react::PropsParserContext parserContext{
                                    surfaceId,
                                    *uiManager_->getContextContainer()
                                };
                                auto newProps = oldNode.getComponentDescriptor().cloneProps(
                                    parserContext,
                                    oldNode.getProps(),
                                    facebook::react::RawProps(dynamicProps)
                                );
                                return oldNode.clone({.props = newProps});
                            }
                        );
                        if (cloned != nullptr) {
                            nextRoot = std::static_pointer_cast<facebook::react::RootShadowNode>(cloned);
                        }
                    }
                    return nextRoot;
                },
                {
                    .enableStateReconciliation = true,
                    .mountSynchronously = useCommitBranching,
                }
            );
        }
    );
#else
    (void)surfaceId;
    (void)mutations;
    (void)useCommitBranching;
#endif
}

void HybridUniwindEngine::triggerNativeThemeTransition(
    const ThemeTransitionConfig& config,
    const std::function<void()>& commitStylesCallback
) {
    if (transitionHandler_) {
        transitionHandler_(config, commitStylesCallback);
    } else if (commitStylesCallback) {
        commitStylesCallback();
    }
}

uint32_t HybridUniwindEngine::onNativeInsetsChanged(
    double top,
    double right,
    double bottom,
    double left,
    double imeBottom
) {
    std::lock_guard lock(engineMutex_);
    return engine_.updateInsets(SafeAreaInsets{top, right, bottom, left, imeBottom});
}

uint32_t HybridUniwindEngine::onNativeViewportChanged(
    double width,
    double height,
    double fontScale,
    double pixelRatio
) {
    std::lock_guard lock(engineMutex_);
    return engine_.updateDimensions(width, height, fontScale, pixelRatio);
}

uint32_t HybridUniwindEngine::onNativeMetricsBatch(
    double width,
    double height,
    double top,
    double right,
    double bottom,
    double left,
    double imeBottom,
    double fontScale
) {
    std::lock_guard lock(engineMutex_);
    return engine_.updateMetricsBatch(
        width,
        height,
        SafeAreaInsets{top, right, bottom, left, imeBottom},
        fontScale
    );
}

#if UNIWIND_HAS_FABRIC_HEADERS
void HybridUniwindEngine::attachFabricUIManager(
    std::shared_ptr<facebook::react::UIManager> uiManager
) {
    std::lock_guard lock(engineMutex_);
    uiManager_ = std::move(uiManager);
    if (uiManager_) {
        commitHook_ = std::make_shared<FabricCommitHook>(*this);
        uiManager_->registerCommitHook(*commitHook_);
    }
}

void HybridUniwindEngine::detachFabricUIManager() {
    std::lock_guard lock(engineMutex_);
    if (uiManager_ && commitHook_) {
        uiManager_->unregisterCommitHook(*commitHook_);
    }
    commitHook_.reset();
    uiManager_.reset();
}
#endif

} // namespace uniwind::engine
