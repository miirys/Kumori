package app.kumori.link

import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import kotlin.math.abs
import kotlin.math.roundToInt
import kotlin.math.sqrt

/** XInput button bits. These go on the wire unchanged and match Kumori's InputEncoder. */
object Btn {
    const val UP = 0x0001; const val DOWN = 0x0002; const val LEFT = 0x0004; const val RIGHT = 0x0008
    const val START = 0x0010; const val BACK = 0x0020; const val LS = 0x0040; const val RS = 0x0080
    const val LB = 0x0100; const val RB = 0x0200; const val GUIDE = 0x0400
    const val A = 0x1000; const val B = 0x2000; const val X = 0x4000; const val Y = 0x8000
}

class Pad(val deviceId: Int, val name: String, val slot: Int, val vendor: Int, val product: Int, val positional: Boolean, val sticksOnRx: Boolean, val usb: Boolean = false, val backIsView: Boolean = false) {
    var keys = 0
    var hat = 0
    var l2Key = false
    var r2Key = false
    var lt = 0f; var rt = 0f
    var lx = 0f; var ly = 0f; var rx = 0f; var ry = 0f
    var events = 0L
    /** Every button held since the screen last looked, so a tap shorter than a frame still shows. */
    @Volatile var touched = 0
    /** Its first state has been sent. */
    var known = false

    /**
     * True once the trigger has reported how far it is pulled. Many pads (DualShock, DualSense)
     * send a button as well, from the first few percent of the pull: taking that for a full
     * pull made every light touch a hard one.
     */
    var analogLt = false
    var analogRt = false

    /** The trigger axes have said anything but 0. Only for pads whose triggers rest at -1. */
    var heardLt = false
    var heardRt = false

    /** The sticks as last sent, with their drift taken out, for the drawing. Y points down. */
    var sentLx = 0f; var sentLy = 0f; var sentRx = 0f; var sentRy = 0f

    /** How far each axis may be from 0 at rest, by the device's own word. Looked up once. */
    private val flats = FloatArray(48) { -1f }
    fun flat(dev: InputDevice, axis: Int, source: Int): Float {
        if (axis !in flats.indices) return 0f
        if (flats[axis] < 0f) flats[axis] = dev.getMotionRange(axis, source)?.flat ?: 0f
        return flats[axis]
    }

    val buttons get() = keys or hat
    fun ltByte() = ((if (l2Key && !analogLt) 1f else lt).coerceIn(0f, 1f) * 255).roundToInt()
    fun rtByte() = ((if (r2Key && !analogRt) 1f else rt).coerceIn(0f, 1f) * 255).roundToInt()

    /** Nothing pressed, pulled or pushed. */
    val resting get() = buttons == 0 && ltByte() == 0 && rtByte() == 0 && sentLx == 0f && sentLy == 0f && sentRx == 0f && sentRy == 0f

    /**
     * Lets go of everything. Android tells an app in the background nothing, so whatever was
     * held when it lost the controllers would otherwise come back as held and stay that way.
     */
    fun letGo() {
        keys = 0; hat = 0; l2Key = false; r2Key = false
        lt = 0f; rt = 0f; lx = 0f; ly = 0f; rx = 0f; ry = 0f
        sentLx = 0f; sentLy = 0f; sentRx = 0f; sentRy = 0f
    }

    /** Android's Y axes point down. XInput's point up. */
    fun stick(v: Float, flip: Boolean) = ((if (flip) -v else v).coerceIn(-1f, 1f) * 32767).roundToInt()

    /** Where each stick rests when nobody touches it. Learned while it sits still. */
    val leftRest = Rest()
    val rightRest = Rest()

    /** Works out both sticks as sent: resting point taken out, then a radial deadzone. */
    fun correct(now: Long) {
        leftRest.correct(lx, ly, now); sentLx = leftRest.x; sentLy = leftRest.y
        rightRest.correct(rx, ry, now); sentRx = rightRest.x; sentRy = rightRest.y
    }

    /**
     * One stick's resting point, and the correction that makes it read as centred.
     *
     * Cheap 2.4 GHz pads report no flat zone of their own (Android's per-axis flat is 0), and a
     * worn stick doesn't rest at zero: it sits at a small offset and jitters around it. Sent as
     * is, that offset is a constant push, so menus scroll and the game camera turns on its own.
     *
     * Two things fix it. While a stick holds still near the middle for most of a second, that spot
     * is taken as its rest and subtracted, so an offset of any size up to [LEARN] goes away.
     * Then a radial deadzone of [DEADZONE] swallows the jitter left over, and the range past it
     * is stretched back to the full edge, so no reach is lost. A stick held still inside [LEARN]
     * on purpose is rare and sits inside any game's own deadzone anyway.
     */
    class Rest {
        private var cx = 0f; private var cy = 0f
        private var ax = 0f; private var ay = 0f
        private var since = 0L

        /** What [correct] made of the stick. Kept here, so a pad's thousand reports a second leave nothing to clean up. */
        var x = 0f; private set
        var y = 0f; private set

        private fun length(a: Float, b: Float) = sqrt(a * a + b * b)

        fun correct(rawX: Float, rawY: Float, now: Long) {
            // Still means within a small window of where it was a moment ago.
            if (length(rawX - ax, rawY - ay) > STILL) { ax = rawX; ay = rawY; since = now }
            else if (now - since > SETTLE && length(rawX, rawY) < LEARN) {
                cx = rawX; cy = rawY
            }
            val dx = rawX - cx; val dy = rawY - cy
            val m = length(dx, dy)
            if (m < DEADZONE) { x = 0f; y = 0f; return }
            // How far the stick can travel from its rest in this direction before the housing
            // stops it, so a full push still reads as full after the rest is taken out.
            val ux = dx / m; val uy = dy / m
            val b = cx * ux + cy * uy
            val edge = (-b + sqrt(maxOf(0f, b * b - (cx * cx + cy * cy) + 1f))).coerceAtLeast(DEADZONE + 0.1f)
            val out = ((m - DEADZONE) / (edge - DEADZONE)).coerceIn(0f, 1f)
            x = ux * out; y = uy * out
        }

        companion object {
            const val DEADZONE = 0.08f
            const val LEARN = 0.15f
            const val STILL = 0.025f
            const val SETTLE = 700L
        }
    }
}

/**
 * Turns Android key and motion events, and what the USB driver reads, into one XInput-style state
 * per controller. Two threads use it, so the activity holds its lock for every call.
 */
class Pads(private val onChange: (Pad) -> Unit, private val onGone: (Pad) -> Unit) {
    val all = LinkedHashMap<Int, Pad>()
    private val notPads = HashSet<Int>()

    fun isPad(dev: InputDevice?): Boolean {
        if (dev == null || dev.isVirtual) return false
        if (all.containsKey(dev.id)) return true
        if (dev.id in notPads) return false
        val s = dev.sources
        val stick = dev.getMotionRange(MotionEvent.AXIS_X, InputDevice.SOURCE_JOYSTICK) != null
        val claims = s and InputDevice.SOURCE_GAMEPAD == InputDevice.SOURCE_GAMEPAD ||
            s and InputDevice.SOURCE_JOYSTICK == InputDevice.SOURCE_JOYSTICK
        // A TV remote that says it is a gamepad has no face buttons and no stick, and 8BitDo's
        // dongle adds a keyboard that claims joystick but only has mouse axes. Keep both out.
        val real = claims && (
            stick || (s and InputDevice.SOURCE_GAMEPAD == InputDevice.SOURCE_GAMEPAD &&
                dev.hasKeys(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_START).any { it })
            )
        if (!real) {
            notPads.add(dev.id)
            if (claims) LogBook.add("input", "ignored ${dev.name} (id ${dev.id}): says gamepad but has no buttons or stick")
        }
        return real
    }

    fun padFor(dev: InputDevice): Pad? {
        all[dev.id]?.let { return it }
        val used = all.values.map { it.slot }.toSet()
        val slot = (0..3).firstOrNull { it !in used } ?: return null
        fun has(axis: Int) = dev.getMotionRange(axis, InputDevice.SOURCE_JOYSTICK) != null
        val named = dev.hasKeys(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_C, KeyEvent.KEYCODE_BUTTON_THUMBL, KeyEvent.KEYCODE_BUTTON_1)
        // Same rules as Kumori on Android: C without THUMBL, or numbered buttons, is a plain
        // HID pad in report order.
        val positional = (named[1] && !named[2]) || (named[3] && !named[0])
        val sticksOnRx = has(MotionEvent.AXIS_RX) && has(MotionEvent.AXIS_RY) &&
            has(MotionEvent.AXIS_Z) && has(MotionEvent.AXIS_RZ) &&
            !has(MotionEvent.AXIS_LTRIGGER) && !has(MotionEvent.AXIS_RTRIGGER) &&
            !has(MotionEvent.AXIS_BRAKE) && !has(MotionEvent.AXIS_GAS)
        // A pad with a B of its own and no Select, but with Back, has Back where others have View.
        val backIsView = dev.hasKeys(KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_BUTTON_SELECT)
            .let { (b, back, select) -> b && back && !select }
        val pad = Pad(dev.id, dev.name, slot, dev.vendorId, dev.productId, positional, sticksOnRx, backIsView = backIsView)
        all[dev.id] = pad
        LogBook.add("input", "player ${slot + 1}: %s (id ${dev.id}, %04x:%04x) layout=%s sticks=%s".format(
            dev.name, dev.vendorId, dev.productId, if (positional) "positional" else "standard", if (sticksOnRx) "Z/RZ triggers" else "Z/RZ right stick",
        ))
        return pad
    }

    private val usbPads = HashMap<String, Pad>()
    // Ids only ever count down. Taking the count of pads still here handed a newcomer the id of
    // one that was still plugged in after an earlier one left, and the two became one pad.
    private var nextUsbId = -1000

    /** The driver's key for a pad read over USB, so rumble can be sent back to it. */
    fun usbKey(deviceId: Int): String? = usbPads.entries.firstOrNull { it.value.deviceId == deviceId }?.key

    /** A controller read straight from USB, by our own driver, on the driver's thread. */
    fun usb(key: String, name: String, s: app.kumori.link.usb.PadState) {
        val p = usbPads[key] ?: run {
            val used = all.values.map { it.slot }.toSet()
            val slot = (0..3).firstOrNull { it !in used } ?: return
            Pad(nextUsbId--, name, slot, 0, 0, positional = false, sticksOnRx = false, usb = true).also {
                usbPads[key] = it
                all[it.deviceId] = it
                LogBook.add("input", "player ${slot + 1}: $name, read over USB by Kumori Link")
            }
        }
        val before = p.keys
        p.keys = xinput(s.buttons)
        p.hat = 0
        p.lx = s.lx; p.ly = s.ly; p.rx = s.rx; p.ry = s.ry; p.lt = s.lt; p.rt = s.rt
        p.events++
        onChange(p)
        // Written down after it is on its way, here and everywhere below.
        if (p.keys != before) LogBook.add("key", "p${p.slot + 1} usb buttons ${app.kumori.link.usb.Btn.describe(s.buttons).ifEmpty { "none" }}")
    }

    fun usbGone(key: String) { usbPads.remove(key)?.let { removed(it.deviceId) } }

    private fun xinput(b: Int): Int {
        var x = 0
        for (i in USB_BITS.indices step 2) if (b and USB_BITS[i] != 0) x = x or USB_BITS[i + 1]
        return x
    }

    /**
     * Android learned something new about a device. Bluetooth pads can show up before their
     * buttons and sticks are known, and were then taken for something else for good.
     */
    fun changed(dev: InputDevice): Pad? {
        notPads.remove(dev.id)
        return if (all.containsKey(dev.id) || !isPad(dev)) null else padFor(dev)
    }

    fun removed(deviceId: Int) {
        notPads.remove(deviceId)
        lastLogged.remove(deviceId)
        all.remove(deviceId)?.let {
            LogBook.add("input", "player ${it.slot + 1} left: ${it.name}")
            onGone(it)
        }
    }

    /** Returns true when the key belonged to a controller and was used. */
    fun key(e: KeyEvent): Boolean {
        val dev = e.device
        if (!isPad(dev)) return false
        val p = padFor(dev!!) ?: return true
        val down = e.action == KeyEvent.ACTION_DOWN
        if (e.action == KeyEvent.ACTION_MULTIPLE) return true
        if (e.repeatCount > 0) return true
        val raw = e.keyCode
        val code = if (p.positional) positional(raw) else raw
        p.events++
        when (code) {
            KeyEvent.KEYCODE_BUTTON_L2 -> p.l2Key = down
            KeyEvent.KEYCODE_BUTTON_R2 -> p.r2Key = down
            else -> {
                val bit = bit(code, p.backIsView)
                if (bit == 0) {
                    // Swallow it anyway: a stray controller key must not leave the app.
                    LogBook.add("key", "p${p.slot + 1} unmapped ${KeyEvent.keyCodeToString(raw)}")
                    return true
                }
                p.keys = if (down) p.keys or bit else p.keys and bit.inv()
            }
        }
        onChange(p)
        LogBook.add("key", "p${p.slot + 1} ${KeyEvent.keyCodeToString(raw)}${if (code != raw) " as ${KeyEvent.keyCodeToString(code)}" else ""} ${if (down) "down" else "up"} scan=${e.scanCode}")
        return true
    }

    private val lastLogged = HashMap<Int, Long>()

    fun motion(e: MotionEvent): Boolean {
        val dev = e.device
        if (!isPad(dev) || !e.isFromSource(InputDevice.SOURCE_JOYSTICK) || e.action != MotionEvent.ACTION_MOVE) return false
        val p = padFor(dev!!) ?: return true
        // Android can batch several stick samples into one event. Send each one, so a high-rate
        // pad reaches the Apple TV at its own rate even when events arrive once per frame; the
        // current sample (-1) comes last, so the pad ends on where it truly is now.
        for (h in 0 until e.historySize) apply(p, dev, e, h)
        apply(p, dev, e, -1)
        return true
    }

    /** Reads one sample of a motion event (a history index, or -1 for the current one) into [p]. */
    private fun apply(p: Pad, dev: InputDevice, e: MotionEvent, h: Int) {
        fun raw(a: Int) = if (h < 0) e.getAxisValue(a) else e.getHistoricalAxisValue(a, h)
        fun axis(a: Int): Float {
            val v = raw(a)
            return if (abs(v) <= p.flat(dev, a, e.source)) 0f else v
        }
        val hx = raw(MotionEvent.AXIS_HAT_X)
        val hy = raw(MotionEvent.AXIS_HAT_Y)
        var hat = 0
        if (hx < -0.5f) hat = hat or Btn.LEFT
        if (hx > 0.5f) hat = hat or Btn.RIGHT
        if (hy < -0.5f) hat = hat or Btn.UP
        if (hy > 0.5f) hat = hat or Btn.DOWN
        p.hat = hat
        p.lx = axis(MotionEvent.AXIS_X)
        p.ly = axis(MotionEvent.AXIS_Y)
        if (p.sticksOnRx) {
            // These triggers rest at -1 and reach 1 when fully pulled. Until one is first
            // touched Android says 0, which would read as pulled halfway.
            fun pull(v: Float) = ((v + 1f) / 2f).coerceIn(0f, 1f).let { if (it < 0.02f) 0f else it }
            val z = raw(MotionEvent.AXIS_Z); val rz = raw(MotionEvent.AXIS_RZ)
            if (z != 0f) p.heardLt = true
            if (rz != 0f) p.heardRt = true
            p.rx = axis(MotionEvent.AXIS_RX)
            p.ry = axis(MotionEvent.AXIS_RY)
            p.lt = if (p.heardLt) pull(z) else 0f
            p.rt = if (p.heardRt) pull(rz) else 0f
        } else {
            p.rx = axis(MotionEvent.AXIS_Z)
            p.ry = axis(MotionEvent.AXIS_RZ)
            p.lt = maxOf(axis(MotionEvent.AXIS_LTRIGGER), axis(MotionEvent.AXIS_BRAKE))
            p.rt = maxOf(axis(MotionEvent.AXIS_RTRIGGER), axis(MotionEvent.AXIS_GAS))
        }
        if (p.lt > 0f) p.analogLt = true
        if (p.rt > 0f) p.analogRt = true
        p.events++
        onChange(p)
        // Sticks move hundreds of times a second. Log a sample now and then, not all of them.
        if (h < 0) {
            val now = e.eventTime
            if (now - (lastLogged[p.deviceId] ?: 0L) >= 250) {
                lastLogged[p.deviceId] = now
                LogBook.add("axis", "p${p.slot + 1} L(%.2f %.2f) R(%.2f %.2f) LT %.2f RT %.2f hat(%.0f %.0f) batch=%d".plain(
                    p.lx, p.ly, p.rx, p.ry, p.lt, p.rt, hx, hy, e.historySize,
                ))
            }
        }
    }

    internal fun bit(code: Int, backIsView: Boolean) = when (code) {
        KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_DPAD_CENTER -> Btn.A
        KeyEvent.KEYCODE_BUTTON_B -> Btn.B
        KeyEvent.KEYCODE_BACK -> if (backIsView) Btn.BACK else Btn.B
        KeyEvent.KEYCODE_BUTTON_X -> Btn.X
        KeyEvent.KEYCODE_BUTTON_Y -> Btn.Y
        KeyEvent.KEYCODE_BUTTON_L1 -> Btn.LB
        KeyEvent.KEYCODE_BUTTON_R1 -> Btn.RB
        KeyEvent.KEYCODE_BUTTON_SELECT -> Btn.BACK
        KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_MENU -> Btn.START
        KeyEvent.KEYCODE_BUTTON_MODE -> Btn.GUIDE
        KeyEvent.KEYCODE_BUTTON_THUMBL -> Btn.LS
        KeyEvent.KEYCODE_BUTTON_THUMBR -> Btn.RS
        KeyEvent.KEYCODE_DPAD_UP -> Btn.UP
        KeyEvent.KEYCODE_DPAD_DOWN -> Btn.DOWN
        KeyEvent.KEYCODE_DPAD_LEFT -> Btn.LEFT
        KeyEvent.KEYCODE_DPAD_RIGHT -> Btn.RIGHT
        else -> 0
    }

    /** A plain HID pad's buttons in report order: four face buttons, bumpers, triggers, Select, Start, stick clicks, Home. */
    private fun positional(code: Int): Int {
        val n = when (code) {
            in KeyEvent.KEYCODE_BUTTON_1..KeyEvent.KEYCODE_BUTTON_16 -> code - KeyEvent.KEYCODE_BUTTON_1
            KeyEvent.KEYCODE_BUTTON_A -> 0
            KeyEvent.KEYCODE_BUTTON_B -> 1
            KeyEvent.KEYCODE_BUTTON_C -> 2
            KeyEvent.KEYCODE_BUTTON_X -> 3
            KeyEvent.KEYCODE_BUTTON_Y -> 4
            KeyEvent.KEYCODE_BUTTON_Z -> 5
            KeyEvent.KEYCODE_BUTTON_L1 -> 6
            KeyEvent.KEYCODE_BUTTON_R1 -> 7
            KeyEvent.KEYCODE_BUTTON_L2 -> 8
            KeyEvent.KEYCODE_BUTTON_R2 -> 9
            KeyEvent.KEYCODE_BUTTON_SELECT -> 10
            KeyEvent.KEYCODE_BUTTON_START -> 11
            KeyEvent.KEYCODE_BUTTON_MODE -> 12
            else -> return code
        }
        return when (n) {
            0 -> KeyEvent.KEYCODE_BUTTON_A
            1 -> KeyEvent.KEYCODE_BUTTON_B
            2 -> KeyEvent.KEYCODE_BUTTON_X
            3 -> KeyEvent.KEYCODE_BUTTON_Y
            4 -> KeyEvent.KEYCODE_BUTTON_L1
            5 -> KeyEvent.KEYCODE_BUTTON_R1
            6 -> KeyEvent.KEYCODE_BUTTON_L2
            7 -> KeyEvent.KEYCODE_BUTTON_R2
            8 -> KeyEvent.KEYCODE_BUTTON_SELECT
            9 -> KeyEvent.KEYCODE_BUTTON_START
            10 -> KeyEvent.KEYCODE_BUTTON_THUMBL
            11 -> KeyEvent.KEYCODE_BUTTON_THUMBR
            12 -> KeyEvent.KEYCODE_BUTTON_MODE
            else -> KeyEvent.KEYCODE_UNKNOWN
        }
    }

    companion object {
        /** The USB driver's button bits, each followed by the one that goes on the wire. */
        private val USB_BITS = app.kumori.link.usb.Btn.run {
            intArrayOf(A, Btn.A, B, Btn.B, X, Btn.X, Y, Btn.Y, LB, Btn.LB, RB, Btn.RB, VIEW, Btn.BACK, MENU, Btn.START,
                LS, Btn.LS, RS, Btn.RS, GUIDE, Btn.GUIDE, UP, Btn.UP, DOWN, Btn.DOWN, LEFT, Btn.LEFT, RIGHT, Btn.RIGHT)
        }

        /** One line per input device, with what it can do, for the log. */
        fun describe(dev: InputDevice): String {
            val keys = listOf(
                KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BUTTON_C, KeyEvent.KEYCODE_BUTTON_X,
                KeyEvent.KEYCODE_BUTTON_Y, KeyEvent.KEYCODE_BUTTON_Z, KeyEvent.KEYCODE_BUTTON_L1, KeyEvent.KEYCODE_BUTTON_R1,
                KeyEvent.KEYCODE_BUTTON_L2, KeyEvent.KEYCODE_BUTTON_R2, KeyEvent.KEYCODE_BUTTON_THUMBL, KeyEvent.KEYCODE_BUTTON_THUMBR,
                KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_BUTTON_MODE, KeyEvent.KEYCODE_BUTTON_1,
                KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_DPAD_CENTER,
            )
            val present = dev.hasKeys(*keys.toIntArray())
            val keyNames = keys.filterIndexed { i, _ -> present[i] }.joinToString(" ") { KeyEvent.keyCodeToString(it).removePrefix("KEYCODE_") }
            val axes = dev.motionRanges.joinToString(" ") {
                "${MotionEvent.axisToString(it.axis).removePrefix("AXIS_")}[%.2f..%.2f flat %.2f]".plain(it.min, it.max, it.flat)
            }
            // The name goes in as a value: one with a percent sign in it must not be read as a format.
            return "id ${dev.id} \"%s\" %04x:%04x sources=0x%08x virtual=${dev.isVirtual} keys: $keyNames axes: $axes".format(
                dev.name, dev.vendorId, dev.productId, dev.sources,
            )
        }
    }
}
