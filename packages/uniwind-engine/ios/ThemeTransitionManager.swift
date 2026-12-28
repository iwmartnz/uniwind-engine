import UIKit
import QuartzCore

@objc(UniwindThemeTransitionPreset)
public enum UniwindThemeTransitionPreset: Int {
    case none = 0
    case fade = 1
    case blur = 2
    case slideLeft = 3
    case slideRight = 4
    case slideUp = 5
    case slideDown = 6
    case circleTopLeft = 7
    case circleTopRight = 8
    case circleBottomLeft = 9
    case circleBottomRight = 10
    case circleCenter = 11
    case circleFromTap = 12
}

/// Captures a GPU-accelerated snapshot of the active UIWindow, commits the C++ ShadowTree
/// theme update underneath, and animates the reveal on the 120Hz CoreAnimation render server.
@objc(UniwindThemeTransitionManager)
public final class UniwindThemeTransitionManager: NSObject {
    @objc public static let shared = UniwindThemeTransitionManager()

    private var lastTouchPoint: CGPoint = .zero
    private var hasTouchPoint: Bool = false
    private weak var activeSnapshotView: UIView?

    @objc public func recordTouchPoint(_ point: CGPoint) {
        lastTouchPoint = point
        hasTouchPoint = true
    }

    @objc public func getLastTouchPoint() -> CGPoint {
        return lastTouchPoint
    }

    @objc public func hasRecordedTouchPoint() -> Bool {
        return hasTouchPoint
    }

    @objc public func performTransition(
        preset: UniwindThemeTransitionPreset,
        durationMs: UInt32,
        originX: Double,
        originY: Double,
        hasExplicitOrigin: Bool,
        commitBlock: @escaping () -> Void
    ) {
        let execute = {
            // Cancel any in-flight transition overlay so rapid double-taps never snapshot a half-masked view
            if let existing = self.activeSnapshotView {
                existing.layer.removeAllAnimations()
                existing.layer.mask?.removeAllAnimations()
                existing.removeFromSuperview()
                self.activeSnapshotView = nil
            }

            guard preset != .none, let window = Self.activeKeyWindow() else {
                commitBlock()
                return
            }

            // 1. Zero-copy GPU snapshot of the current theme before mutating ShadowTree
            guard let snapshotView = window.snapshotView(afterScreenUpdates: false) else {
                commitBlock()
                return
            }
            snapshotView.frame = window.bounds
            snapshotView.isUserInteractionEnabled = false
            window.addSubview(snapshotView)
            self.activeSnapshotView = snapshotView

            // 2. Commit new theme directly into C++ Fabric ShadowTree underneath
            commitBlock()

            let duration = TimeInterval(durationMs) / 1000.0
            let bounds = window.bounds

            switch preset {
            case .none:
                snapshotView.removeFromSuperview()

            case .fade:
                UIView.animate(
                    withDuration: duration,
                    delay: 0,
                    options: [.curveEaseInOut, .allowUserInteraction],
                    animations: { snapshotView.alpha = 0.0 },
                    completion: { _ in snapshotView.removeFromSuperview() }
                )

            case .blur:
                let blurView = UIVisualEffectView(effect: nil)
                blurView.frame = bounds
                snapshotView.addSubview(blurView)
                UIView.animate(
                    withDuration: duration * 0.45,
                    delay: 0,
                    options: [.curveEaseIn, .allowUserInteraction],
                    animations: {
                        blurView.effect = UIBlurEffect(style: .systemMaterial)
                    },
                    completion: { _ in
                        UIView.animate(
                            withDuration: duration * 0.55,
                            delay: 0,
                            options: [.curveEaseOut, .allowUserInteraction],
                            animations: { snapshotView.alpha = 0.0 },
                            completion: { _ in snapshotView.removeFromSuperview() }
                        )
                    }
                )

            case .slideLeft, .slideRight, .slideUp, .slideDown:
                let dx: CGFloat = preset == .slideLeft ? -bounds.width : (preset == .slideRight ? bounds.width : 0)
                let dy: CGFloat = preset == .slideUp ? -bounds.height : (preset == .slideDown ? bounds.height : 0)
                UIView.animate(
                    withDuration: duration,
                    delay: 0,
                    options: [.curveEaseInOut, .allowUserInteraction],
                    animations: {
                        snapshotView.transform = CGAffineTransform(translationX: dx, y: dy)
                    },
                    completion: { _ in snapshotView.removeFromSuperview() }
                )

            case .circleTopLeft, .circleTopRight, .circleBottomLeft, .circleBottomRight, .circleCenter, .circleFromTap:
                let origin = self.resolveOrigin(
                    preset: preset,
                    bounds: bounds,
                    originX: originX,
                    originY: originY,
                    hasExplicitOrigin: hasExplicitOrigin
                )
                self.animateCircularReveal(snapshotView: snapshotView, bounds: bounds, origin: origin, duration: duration)
            }
        }

        if Thread.isMainThread {
            execute()
        } else {
            DispatchQueue.main.sync(execute: execute)
        }
    }

    private func resolveOrigin(
        preset: UniwindThemeTransitionPreset,
        bounds: CGRect,
        originX: Double,
        originY: Double,
        hasExplicitOrigin: Bool
    ) -> CGPoint {
        if hasExplicitOrigin {
            return CGPoint(x: originX, y: originY)
        }
        switch preset {
        case .circleTopLeft:     return CGPoint(x: 0, y: 0)
        case .circleTopRight:    return CGPoint(x: bounds.width, y: 0)
        case .circleBottomLeft:  return CGPoint(x: 0, y: bounds.height)
        case .circleBottomRight: return CGPoint(x: bounds.width, y: bounds.height)
        case .circleFromTap:
            if hasTouchPoint {
                return lastTouchPoint
            }
            return CGPoint(x: bounds.midX, y: bounds.midY)
        default:
            return CGPoint(x: bounds.midX, y: bounds.midY)
        }
    }

    /// Inverted circular mask on the old-theme snapshot expands from `origin` to the farthest
    /// corner, revealing the new C++-committed theme underneath at native 120Hz.
    private func animateCircularReveal(
        snapshotView: UIView,
        bounds: CGRect,
        origin: CGPoint,
        duration: TimeInterval
    ) {
        let maxX = max(origin.x, bounds.width - origin.x)
        let maxY = max(origin.y, bounds.height - origin.y)
        let maxRadius = hypot(maxX, maxY) + 4.0

        let startHole = UIBezierPath(rect: bounds)
        startHole.append(UIBezierPath(arcCenter: origin, radius: 1.0, startAngle: 0, endAngle: .pi * 2, clockwise: false))

        let endHole = UIBezierPath(rect: bounds)
        endHole.append(UIBezierPath(arcCenter: origin, radius: maxRadius, startAngle: 0, endAngle: .pi * 2, clockwise: false))

        let maskLayer = CAShapeLayer()
        maskLayer.fillRule = .evenOdd
        maskLayer.path = endHole.cgPath
        snapshotView.layer.mask = maskLayer

        CATransaction.begin()
        CATransaction.setCompletionBlock {
            snapshotView.removeFromSuperview()
        }

        let anim = CABasicAnimation(keyPath: "path")
        anim.fromValue = startHole.cgPath
        anim.toValue = endHole.cgPath
        anim.duration = duration
        anim.timingFunction = CAMediaTimingFunction(name: .easeInEaseOut)
        maskLayer.add(anim, forKey: "uniwindCircularReveal")

        CATransaction.commit()
    }

    private static func activeKeyWindow() -> UIWindow? {
        return UIApplication.shared.connectedScenes
            .compactMap { $0 as? UIWindowScene }
            .flatMap { $0.windows }
            .first { $0.isKeyWindow }
    }
}
