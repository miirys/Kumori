package app.kumori.link

import android.os.Build
import android.os.CombinedVibration
import android.os.Handler
import android.os.HandlerThread
import android.os.SystemClock
import android.os.VibrationEffect
import android.os.Vibrator
import android.view.InputDevice

/**
 * The motors of every controller, run on a thread of their own: a game can change its rumble
 * sixty times a second, and each change is a USB write or a call into Android that would
 * otherwise hold up the controllers' own input on the main thread.
 *
 * [usb] drives a pad read over USB, by the driver's key.
 */
class Motors(private val usb: (key: String, low: Int, high: Int) -> Unit) {
    /** One pad: its Android device id, and the driver's key when it is read over USB. */
    data class Target(val deviceId: Int, val usbKey: String?)

    private class Run(val low: Int, val high: Int, val until: Long, val stop: Runnable)

    private val thread = HandlerThread("rumble").apply { start() }
    private val handler = Handler(thread.looper)
    /** What is running now. Only touched on the rumble thread. */
    private val running = HashMap<Target, Run>()

    /** The newest rumble per pad. One that comes while an older one still waits replaces it. */
    private val wanted = LinkedHashMap<Target, IntArray>()

    /**
     * Runs [target]'s motors for [ms] milliseconds: [low] is the heavy left one and [high] the
     * light right one, 0 to 255. Zero for both, or for the time, stops them.
     */
    fun set(target: Target, low: Int, high: Int, ms: Int) {
        val post = synchronized(wanted) {
            wanted[target] = intArrayOf(low, high, ms)
            wanted.size == 1
        }
        if (post) handler.post(::apply)
    }

    /** Lights a USB pad's player light, on this thread because it is a USB write too. */
    fun light(key: String, slot: Int, write: (String, Int) -> Unit) { handler.post { write(key, slot) } }

    /** Stops everything and ends the thread. */
    fun close() {
        handler.post {
            synchronized(wanted) { wanted.clear() }
            for (target in running.keys.toList()) off(target)
            thread.quitSafely()
        }
    }

    private fun apply() {
        val all = synchronized(wanted) { wanted.entries.map { it.key to it.value }.also { wanted.clear() } }
        for ((target, r) in all) {
            val (low, high, ms) = r
            if (low == 0 && high == 0 || ms == 0) off(target) else on(target, low, high, ms.coerceAtMost(MAX_MS).toLong())
        }
    }

    private fun on(target: Target, low: Int, high: Int, ms: Long) {
        val now = SystemClock.uptimeMillis()
        val before = running[target]
        before?.let { handler.removeCallbacks(it.stop) }
        val stop = Runnable { off(target) }
        // Games send the same rumble again every frame. Starting it over each time makes some
        // motors stutter, so a pad that already does this is only told again when Android
        // would otherwise end it.
        val same = before != null && before.low == low && before.high == high
        if (target.usbKey != null) {
            // USB pads hold their motors until told otherwise.
            if (!same) usb(target.usbKey, low, high)
            running[target] = Run(low, high, now + ms, stop)
        } else if (same && before!!.until >= now + ms) {
            running[target] = Run(low, high, before.until, stop)
        } else {
            // Longer than asked, so the next one can arrive without a gap. [stop] ends it on time.
            vibrate(target.deviceId, low, high, ms + SPARE_MS)
            running[target] = Run(low, high, now + ms + SPARE_MS, stop)
        }
        handler.postDelayed(stop, ms)
    }

    private fun off(target: Target) {
        val run = running.remove(target) ?: return
        handler.removeCallbacks(run.stop)
        if (target.usbKey != null) usb(target.usbKey, 0, 0) else vibrate(target.deviceId, 0, 0, 0)
    }

    private fun vibrate(deviceId: Int, low: Int, high: Int, ms: Long) = runCatching {
        val dev = InputDevice.getDevice(deviceId) ?: return@runCatching
        if (Build.VERSION.SDK_INT >= 31) {
            val manager = dev.vibratorManager
            val ids = manager.vibratorIds
            if (ids.size >= 2) {
                if (low == 0 && high == 0) { manager.cancel(); return@runCatching }
                // Android lists a pad's heavy motor first.
                val both = CombinedVibration.startParallel()
                if (low > 0) both.addVibrator(ids[0], VibrationEffect.createOneShot(ms, low))
                if (high > 0) both.addVibrator(ids[1], VibrationEffect.createOneShot(ms, high))
                manager.vibrate(both.combine())
                return@runCatching
            }
        }
        @Suppress("DEPRECATION")
        val one: Vibrator = dev.vibrator
        if (!one.hasVibrator()) return@runCatching
        val level = maxOf(low, high)
        when {
            level == 0 -> one.cancel()
            Build.VERSION.SDK_INT >= 26 -> one.vibrate(VibrationEffect.createOneShot(ms, level))
            else -> @Suppress("DEPRECATION") one.vibrate(ms)
        }
    }

    private companion object {
        const val MAX_MS = 5000
        const val SPARE_MS = 1000L
    }
}
