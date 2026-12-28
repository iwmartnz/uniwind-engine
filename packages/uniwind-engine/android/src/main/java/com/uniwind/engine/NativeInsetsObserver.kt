package com.uniwind.engine

import android.app.Activity
import android.view.MotionEvent
import android.view.Window
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat

/**
 * Observes Android WindowInsetsCompat (systemBars + displayCutout + IME) and
 * screen configuration changes, pushing coalesced metrics directly to C++ via JNI.
 * Also installs a lightweight Window.Callback to capture last tap coordinates.
 */
object NativeInsetsObserver {
    init {
        System.loadLibrary("uniwind_engine")
    }

    @JvmStatic
    external fun nativeOnMetricsBatch(
        width: Double,
        height: Double,
        top: Double,
        right: Double,
        bottom: Double,
        left: Double,
        imeBottom: Double,
        fontScale: Double
    ): Int

    @JvmStatic
    external fun nativeRecordTapOrigin(x: Double, y: Double)

    fun attach(activity: Activity) {
        val decor = activity.window?.decorView ?: return
        val density = activity.resources.displayMetrics.density.toDouble().coerceAtLeast(1.0)

        // Wrap Window.Callback to capture tap coordinates for CircleFromTap transitions
        val existingCallback = activity.window.callback
        if (existingCallback != null && existingCallback !is TapCaptureWindowCallback) {
            activity.window.callback = TapCaptureWindowCallback(existingCallback)
        }

        ViewCompat.setOnApplyWindowInsetsListener(decor) { view, insets ->
            val safe = insets.getInsets(
                WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout()
            )
            val ime = insets.getInsets(WindowInsetsCompat.Type.ime())
            val fontScale = activity.resources.configuration.fontScale.toDouble()

            nativeOnMetricsBatch(
                view.width / density,
                view.height / density,
                safe.top / density,
                safe.right / density,
                safe.bottom / density,
                safe.left / density,
                ime.bottom / density,
                fontScale
            )
            insets
        }
        ViewCompat.requestApplyInsets(decor)
    }

    private class TapCaptureWindowCallback(
        private val delegate: Window.Callback
    ) : Window.Callback by delegate {
        override fun dispatchTouchEvent(event: MotionEvent): Boolean {
            if (event.action == MotionEvent.ACTION_DOWN) {
                ThemeTransitionManager.recordTap(event.rawX, event.rawY)
                nativeRecordTapOrigin(event.rawX.toDouble(), event.rawY.toDouble())
            }
            return delegate.dispatchTouchEvent(event)
        }
    }
}
