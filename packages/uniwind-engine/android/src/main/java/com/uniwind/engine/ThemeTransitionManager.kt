package com.uniwind.engine

import android.animation.Animator
import android.animation.AnimatorListenerAdapter
import android.animation.ValueAnimator
import android.app.Activity
import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Path
import android.graphics.RenderEffect
import android.graphics.Shader
import android.os.Build
import android.view.View
import android.view.ViewGroup
import android.view.animation.PathInterpolator
import kotlin.math.hypot
import kotlin.math.max

/**
 * Hardware-accelerated Android native theme transition overlay.
 * Captures the DecorView bitmap, commits the C++ Fabric ShadowTree theme underneath,
 * and animates fade, API 31+ RenderEffect blur, directional slides, or circular reveal
 * from the exact tap point at native display refresh rate (60–120Hz).
 */
object ThemeTransitionManager {
    private val easeInOut = PathInterpolator(0.4f, 0.0f, 0.2f, 1.0f)

    @Volatile var lastTapX: Float = -1f
    @Volatile var lastTapY: Float = -1f
    @Volatile var hasTapOrigin: Boolean = false

    private var activeOverlay: View? = null
    private var activeAnimator: Animator? = null
    private var activeBitmap: Bitmap? = null

    private fun cancelActiveTransition(decor: ViewGroup?) {
        activeAnimator?.cancel()
        activeAnimator = null
        activeOverlay?.let { overlay ->
            overlay.animate().cancel()
            decor?.removeView(overlay)
        }
        activeOverlay = null
        activeBitmap?.let { bmp ->
            if (!bmp.isRecycled) bmp.recycle()
        }
        activeBitmap = null
    }

    fun recordTap(x: Float, y: Float) {
        lastTapX = x
        lastTapY = y
        hasTapOrigin = true
    }

    fun performTransition(
        activity: Activity,
        preset: Int,
        durationMs: Int,
        originX: Float,
        originY: Float,
        hasExplicitOrigin: Boolean,
        commitStyles: () -> Unit
    ) {
        activity.runOnUiThread {
            val decor = activity.window?.decorView as? ViewGroup
            cancelActiveTransition(decor)

            if (preset == 0 || decor == null || decor.width <= 0 || decor.height <= 0) {
                commitStyles()
                return@runOnUiThread
            }

            // 1. Capture snapshot of current theme before mutating ShadowTree
            val snapshot = Bitmap.createBitmap(decor.width, decor.height, Bitmap.Config.ARGB_8888)
            val canvas = Canvas(snapshot)
            decor.draw(canvas)

            val overlay = RevealOverlayView(activity, snapshot)
            overlay.layoutParams = ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT
            )
            decor.addView(overlay)
            activeOverlay = overlay
            activeBitmap = snapshot

            // 2. Commit new theme directly into C++ ShadowTree underneath
            commitStyles()

            val cleanup = {
                if (activeOverlay === overlay) {
                    activeOverlay = null
                    activeAnimator = null
                    activeBitmap = null
                }
                decor.removeView(overlay)
                if (!snapshot.isRecycled) {
                    snapshot.recycle()
                }
            }

            val dur = durationMs.toLong().coerceAtLeast(16L)
            when (preset) {
                1 -> { // Fade
                    overlay.animate()
                        .alpha(0f)
                        .setDuration(dur)
                        .setInterpolator(easeInOut)
                        .withEndAction(cleanup)
                        .start()
                }
                2 -> { // Blur (API 31+ GPU RenderEffect)
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                        overlay.setRenderEffect(
                            RenderEffect.createBlurEffect(24f, 24f, Shader.TileMode.CLAMP)
                        )
                    }
                    overlay.animate()
                        .alpha(0f)
                        .setDuration(dur)
                        .setInterpolator(easeInOut)
                        .withEndAction(cleanup)
                        .start()
                }
                3, 4, 5, 6 -> { // Slide Left/Right/Up/Down
                    val tx = when (preset) {
                        3 -> -decor.width.toFloat()
                        4 -> decor.width.toFloat()
                        else -> 0f
                    }
                    val ty = when (preset) {
                        5 -> -decor.height.toFloat()
                        6 -> decor.height.toFloat()
                        else -> 0f
                    }
                    overlay.animate()
                        .translationX(tx)
                        .translationY(ty)
                        .setDuration(dur)
                        .setInterpolator(easeInOut)
                        .withEndAction(cleanup)
                        .start()
                }
                else -> { // Circular reveal (corners, center, or CircleFromTap)
                    val cx: Float
                    val cy: Float
                    if (hasExplicitOrigin) {
                        cx = originX
                        cy = originY
                    } else {
                        when (preset) {
                            7 -> { cx = 0f; cy = 0f }
                            8 -> { cx = decor.width.toFloat(); cy = 0f }
                            9 -> { cx = 0f; cy = decor.height.toFloat() }
                            10 -> { cx = decor.width.toFloat(); cy = decor.height.toFloat() }
                            12 -> {
                                if (hasTapOrigin) {
                                    cx = lastTapX; cy = lastTapY
                                } else {
                                    cx = decor.width / 2f; cy = decor.height / 2f
                                }
                            }
                            else -> { cx = decor.width / 2f; cy = decor.height / 2f }
                        }
                    }

                    val maxRadius = hypot(
                        max(cx, decor.width - cx).toDouble(),
                        max(cy, decor.height - cy).toDouble()
                    ).toFloat() + 4f

                    overlay.setCircleOrigin(cx, cy)
                    ValueAnimator.ofFloat(0f, maxRadius).apply {
                        duration = dur
                        interpolator = easeInOut
                        addUpdateListener { anim ->
                            overlay.setHoleRadius(anim.animatedValue as Float)
                        }
                        addListener(object : AnimatorListenerAdapter() {
                            override fun onAnimationEnd(animation: Animator) = cleanup()
                            override fun onAnimationCancel(animation: Animator) = cleanup()
                        })
                        start()
                    }
                }
            }
        }
    }

    private class RevealOverlayView(context: Context, private val bitmap: Bitmap) : View(context) {
        private var cx = 0f
        private var cy = 0f
        private var holeRadius = 0f
        private val clipPath = Path()

        fun setCircleOrigin(x: Float, y: Float) {
            cx = x
            cy = y
        }

        fun setHoleRadius(r: Float) {
            holeRadius = r
            invalidate()
        }

        override fun onDraw(canvas: Canvas) {
            if (holeRadius > 0f) {
                canvas.save()
                clipPath.reset()
                clipPath.addCircle(cx, cy, holeRadius, Path.Direction.CW)
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    canvas.clipOutPath(clipPath)
                }
                canvas.drawBitmap(bitmap, 0f, 0f, null)
                canvas.restore()
            } else {
                canvas.drawBitmap(bitmap, 0f, 0f, null)
            }
        }
    }
}
