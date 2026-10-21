package com.bimo.mirror

import android.accessibilityservice.AccessibilityService
import android.accessibilityservice.GestureDescription
import android.graphics.Path
import android.view.accessibility.AccessibilityEvent

/**
 * Injects taps / swipes / global keys requested by the display. Enabled once by
 * the user under Settings > Accessibility > BIMO Mirror.
 */
class TouchService : AccessibilityService() {
    companion object { @Volatile var instance: TouchService? = null }

    private var downX = 0f; private var downY = 0f; private var downT = 0L
    private val path = Path(); private var moved = false

    override fun onServiceConnected() { instance = this }
    override fun onDestroy() { instance = null; super.onDestroy() }
    override fun onAccessibilityEvent(event: AccessibilityEvent?) {}
    override fun onInterrupt() {}

    /** nx,ny normalized 0..1 of the mirrored screen; s: 1 down, 2 move, 0 up */
    fun touch(nx: Double, ny: Double, s: Int) {
        val dm = resources.displayMetrics
        val x = (nx * dm.widthPixels).toFloat(); val y = (ny * dm.heightPixels).toFloat()
        when (s) {
            1 -> { downX = x; downY = y; downT = System.currentTimeMillis(); path.reset(); path.moveTo(x, y); moved = false }
            2 -> { if (Math.abs(x - downX) > 8 || Math.abs(y - downY) > 8) moved = true; path.lineTo(x, y) }
            0 -> {
                val dur = (System.currentTimeMillis() - downT).coerceIn(40, 2000)
                if (!moved) { path.reset(); path.moveTo(downX, downY); path.lineTo(downX + 1, downY + 1) }
                val g = GestureDescription.Builder()
                    .addStroke(GestureDescription.StrokeDescription(path, 0, if (moved) dur else 60L)).build()
                dispatchGesture(g, null, null)
            }
        }
    }

    fun key(k: String) {
        when (k) {
            "back" -> performGlobalAction(GLOBAL_ACTION_BACK)
            "home" -> performGlobalAction(GLOBAL_ACTION_HOME)
            "recent" -> performGlobalAction(GLOBAL_ACTION_RECENTS)
            "power" -> performGlobalAction(GLOBAL_ACTION_LOCK_SCREEN)
            "notifications" -> performGlobalAction(GLOBAL_ACTION_NOTIFICATIONS)
            "volup", "voldown" -> {
                val am = getSystemService(AUDIO_SERVICE) as android.media.AudioManager
                am.adjustVolume(if (k == "volup") android.media.AudioManager.ADJUST_RAISE else android.media.AudioManager.ADJUST_LOWER,
                    android.media.AudioManager.FLAG_SHOW_UI)
            }
        }
    }
}
