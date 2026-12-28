import UIKit

/// Observes UIWindow safeAreaInsets, keyboard (IME) height, screen bounds/rotation,
/// and Dynamic Type fontScale, pushing coalesced updates directly to C++ with zero JS hops.
@objc(UniwindNativeInsetsObserver)
public final class UniwindNativeInsetsObserver: NSObject {
    @objc public static let shared = UniwindNativeInsetsObserver()

    public typealias MetricsCallback = (
        _ width: Double,
        _ height: Double,
        _ top: Double,
        _ right: Double,
        _ bottom: Double,
        _ left: Double,
        _ imeBottom: Double,
        _ fontScale: Double
    ) -> Void

    private var callback: MetricsCallback?
    private var currentImeBottom: Double = 0.0
    private var isObserving = false

    @objc public func startObserving(callback: @escaping MetricsCallback) {
        self.callback = callback
        guard !isObserving else {
            emitCurrentMetrics()
            return
        }
        isObserving = true

        let nc = NotificationCenter.default
        nc.addObserver(self, selector: #selector(onLayoutOrTraitChange), name: UIDevice.orientationDidChangeNotification, object: nil)
        nc.addObserver(self, selector: #selector(onLayoutOrTraitChange), name: UIContentSizeCategory.didChangeNotification, object: nil)
        nc.addObserver(self, selector: #selector(onKeyboardChange(_:)), name: UIResponder.keyboardWillChangeFrameNotification, object: nil)
        nc.addObserver(self, selector: #selector(onKeyboardHide), name: UIResponder.keyboardWillHideNotification, object: nil)

        emitCurrentMetrics()
    }

    @objc public func stopObserving() {
        guard isObserving else { return }
        NotificationCenter.default.removeObserver(self)
        isObserving = false
        callback = nil
    }

    @objc public func emitCurrentMetrics() {
        DispatchQueue.main.async { [weak self] in
            guard let self, let cb = self.callback else { return }
            let window = UIApplication.shared.connectedScenes
                .compactMap { $0 as? UIWindowScene }
                .flatMap { $0.windows }
                .first { $0.isKeyWindow }

            let bounds = window?.bounds ?? UIScreen.main.bounds
            let insets = window?.safeAreaInsets ?? .zero
            let fontScale = Double(UIFontMetrics.default.scaledValue(for: 16.0) / 16.0)

            cb(
                Double(bounds.width),
                Double(bounds.height),
                Double(insets.top),
                Double(insets.right),
                Double(insets.bottom),
                Double(insets.left),
                self.currentImeBottom,
                fontScale
            )
        }
    }

    @objc private func onLayoutOrTraitChange() {
        emitCurrentMetrics()
    }

    @objc private func onKeyboardChange(_ note: Notification) {
        guard let frame = note.userInfo?[UIResponder.keyboardFrameEndUserInfoKey] as? CGRect else {
            return
        }
        let screenHeight = UIScreen.main.bounds.height
        currentImeBottom = max(0.0, Double(screenHeight - frame.origin.y))
        emitCurrentMetrics()
    }

    @objc private func onKeyboardHide() {
        currentImeBottom = 0.0
        emitCurrentMetrics()
    }
}
