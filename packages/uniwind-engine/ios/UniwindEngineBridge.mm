#import <React/RCTBridgeModule.h>
#import <UIKit/UIKit.h>
#import <objc/runtime.h>
#include <chrono>
#include "bridge/HybridUniwindEngine.hpp"

#if __has_include("UniwindEngine-Swift.h")
#import "UniwindEngine-Swift.h"
#endif

// Lightweight UIWindow touch-origin capture so `ThemeTransitionPreset.CircleFromTap`
// automatically knows the exact tap coordinate with zero JS overhead.
@implementation UIWindow (UniwindTapOrigin)

+ (void)load {
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        Method original = class_getInstanceMethod(self, @selector(sendEvent:));
        Method swizzled = class_getInstanceMethod(self, @selector(uniwind_sendEvent:));
        if (original && swizzled) {
            method_exchangeImplementations(original, swizzled);
        }
    });
}

- (void)uniwind_sendEvent:(UIEvent *)event {
    if (event.type == UIEventTypeTouches) {
        UITouch *touch = event.allTouches.anyObject;
        if (touch && touch.phase == UITouchPhaseBegan) {
            CGPoint pt = [touch locationInView:self];
            uniwind::engine::HybridUniwindEngine::shared().recordTapOrigin(pt.x, pt.y);
#if __has_include("UniwindEngine-Swift.h")
            [[UniwindThemeTransitionManager shared] recordTouchPoint:pt];
#endif
        }
    }
    [self uniwind_sendEvent:event];
}

@end

@interface UniwindEngineModule : NSObject <RCTBridgeModule>
@end

@implementation UniwindEngineModule

RCT_EXPORT_MODULE(UniwindEngine);

+ (BOOL)requiresMainQueueSetup {
    return YES;
}

- (instancetype)init {
    if (self = [super init]) {
        static dispatch_once_t onceToken;
        dispatch_once(&onceToken, ^{
            auto& hybrid = uniwind::engine::HybridUniwindEngine::shared();

#if __has_include("UniwindEngine-Swift.h")
            hybrid.setPlatformTransitionHandler(
                [](const uniwind::engine::ThemeTransitionConfig& config,
                   const std::function<void()>& commitStylesCallback) {
                    auto preset = static_cast<UniwindThemeTransitionPreset>(config.preset);
                    [[UniwindThemeTransitionManager shared]
                        performTransitionWithPreset:preset
                                         durationMs:config.durationMs
                                            originX:config.originX
                                            originY:config.originY
                                  hasExplicitOrigin:config.hasExplicitOrigin
                                        commitBlock:^{
                                            if (commitStylesCallback) {
                                                commitStylesCallback();
                                            }
                                        }];
                }
            );

            [[UniwindNativeInsetsObserver shared]
                startObservingWithCallback:^(double width, double height, double top, double right,
                                             double bottom, double left, double imeBottom, double fontScale) {
                    uniwind::engine::HybridUniwindEngine::shared().onNativeMetricsBatch(
                        width, height, top, right, bottom, left, imeBottom, fontScale
                    );
                }];
#endif
        });
    }
    return self;
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(isNativeCpp) {
    return @(YES);
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(runNativeBenchmark:(nonnull NSNumber *)nodeCountNum
                                       iterations:(nonnull NSNumber *)iterationsNum) {
    using namespace uniwind::engine;
    const int nodeCount = nodeCountNum.intValue > 0 ? nodeCountNum.intValue : 2000;
    const int iterations = iterationsNum.intValue > 0 ? iterationsNum.intValue : 200;

    ShadowTreeEngine benchEngine(nullptr);
    auto& sym = benchEngine.interner();
    const SymbolId lightId = sym.intern("light");
    const SymbolId darkId = sym.intern("dark");
    const SymbolId bgProp = sym.intern("backgroundColor");
    const SymbolId textProp = sym.intern("color");
    const SymbolId padProp = sym.intern("padding");
    const SymbolId bgVar = sym.intern("--bg-card");
    const SymbolId fgVar = sym.intern("--fg-card");

    benchEngine.variables().setThemeVar(lightId, bgVar, StyleValue::color(0xFFFFFFFF));
    benchEngine.variables().setThemeVar(darkId, bgVar, StyleValue::color(0xFF18181B));
    benchEngine.variables().setThemeVar(lightId, fgVar, StyleValue::color(0xFF09090B));
    benchEngine.variables().setThemeVar(darkId, fgVar, StyleValue::color(0xFFFAFAFA));

    StyleRuleIR bgRule;
    bgRule.classId = sym.intern("bg-card");
    bgRule.depMask = DepTheme | DepVariables;
    bgRule.complexity = 10;
    bgRule.entries.push_back({bgProp, StyleValue::varRef(bgVar), false});
    benchEngine.compiler().registerRule(bgRule);

    StyleRuleIR fgRule;
    fgRule.classId = sym.intern("text-card");
    fgRule.depMask = DepTheme | DepVariables;
    fgRule.complexity = 10;
    fgRule.entries.push_back({textProp, StyleValue::varRef(fgVar), false});
    benchEngine.compiler().registerRule(fgRule);

    StyleRuleIR padRule;
    padRule.classId = sym.intern("p-4");
    padRule.depMask = DepNone;
    padRule.complexity = 10;
    padRule.entries.push_back({padProp, StyleValue::number(16.0), false});
    benchEngine.compiler().registerRule(padRule);

    for (int i = 1; i <= nodeCount; ++i) {
        if (i % 4 == 0) {
            benchEngine.mountNode(i, 1, ComponentType::View, "p-4");
        } else if (i % 2 == 0) {
            benchEngine.mountNode(i, 1, ComponentType::View, "bg-card p-4");
        } else {
            benchEngine.mountNode(i, 1, ComponentType::Text, "bg-card text-card p-4");
        }
    }

    benchEngine.setTheme(darkId);
    benchEngine.setTheme(lightId);

    const auto t0 = std::chrono::steady_clock::now();
    uint64_t totalUpdated = 0;
    for (int iter = 0; iter < iterations; ++iter) {
        totalUpdated += benchEngine.setTheme((iter % 2 == 0) ? darkId : lightId);
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double totalUs = static_cast<double>(
        std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count()
    );
    const double avgUs = totalUs / static_cast<double>(iterations);

    return @{
        @"avgUs": @(avgUs),
        @"avgMs": @(avgUs / 1000.0),
        @"nodeCount": @(nodeCount),
        @"iterations": @(iterations),
        @"totalUpdated": @(totalUpdated),
        @"rerenders": @(0),
        @"jsRoundtrips": @(0),
    };
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(getNativeInsets) {
    auto& hybrid = uniwind::engine::HybridUniwindEngine::shared();
    std::lock_guard lock(hybrid.mutex());
    const auto& m = hybrid.engine().metrics();
    return @{
        @"top": @(m.insets.top),
        @"right": @(m.insets.right),
        @"bottom": @(m.insets.bottom),
        @"left": @(m.insets.left),
        @"imeBottom": @(m.insets.imeBottom),
        @"screenWidth": @(m.screenWidth),
        @"screenHeight": @(m.screenHeight),
        @"fontScale": @(m.fontScale),
    };
}

RCT_EXPORT_METHOD(triggerNativeThemeTransition:(NSInteger)preset
                  durationMs:(NSInteger)durationMs
                  originX:(double)originX
                  originY:(double)originY
                  hasExplicitOrigin:(BOOL)hasExplicitOrigin
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
#if __has_include("UniwindEngine-Swift.h")
    [[UniwindThemeTransitionManager shared]
        performTransitionWithPreset:static_cast<UniwindThemeTransitionPreset>(preset)
                         durationMs:static_cast<uint32_t>(durationMs)
                            originX:originX
                            originY:originY
                  hasExplicitOrigin:hasExplicitOrigin
                        commitBlock:^{
                            resolve(@(YES));
                        }];
#else
    resolve(@(NO));
#endif
}

@end
