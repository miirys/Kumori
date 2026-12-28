package app.kumori.link.usb

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.usb.UsbConstants
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbDeviceConnection
import android.hardware.usb.UsbEndpoint
import android.hardware.usb.UsbInterface
import android.hardware.usb.UsbManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.Process
import android.os.SystemClock
import app.kumori.link.LogBook
import java.util.concurrent.ConcurrentHashMap

/**
 * Our own USB controller driver. Some TV kernels don't recognise 2.4 GHz dongles such as
 * 8BitDo's, so we claim the dongle ourselves and read its reports directly. Handles
 * Xbox 360 style (XInput), Xbox One style (GIP) and plain HID pads, and survives the dongle
 * re-enumerating when the controller sleeps, wakes or changes mode.
 */
class UsbPadDriver(
    private val context: Context,
    /** Called on the pad's own thread, so its input never waits for the screen. The state is filled again after it returns. */
    private val onState: (id: String, name: String, state: PadState) -> Unit,
    private val onGone: (id: String) -> Unit,
    /** False while something, a dialog included, is over the app. */
    private val inFront: () -> Boolean = { true },
) {
    private val usb = context.getSystemService(Context.USB_SERVICE) as UsbManager
    private val readers = ConcurrentHashMap<String, Reader>()
    private val asked = HashSet<String>()
    /** Times in a row a device failed to open, so a dead one isn't tried forever. */
    private val failures = HashMap<String, Int>()
    private val main = Handler(Looper.getMainLooper())
    @Volatile private var started = false

    private val rescan = Runnable { if (started) scan() }

    /** The system's own prompt never came: some boxes don't have one. Then Link asks. */
    private val askAnyway = Runnable { if (started && inFront()) scan() }

    /**
     * Runs the motors of the pad with this key (as [onState] gave it): [low] is the heavy
     * left motor, [high] the light right one, both 0 to 255. 0 and 0 stops them. Pads read as
     * plain HID have no rumble report Kumori Link knows, so they stay still.
     *
     * A USB write can take a while, so call it away from the main thread.
     */
    fun rumble(key: String, low: Int, high: Int) {
        readers.values.firstOrNull { it.key == key }?.rumble(low.coerceIn(0, 255), high.coerceIn(0, 255))
    }

    /** Lights the pad's player light for [slot], 0 to 3, where it has them. Same rule as [rumble]. */
    fun light(key: String, slot: Int) {
        readers.values.firstOrNull { it.key == key }?.light(slot)
    }

    private val receiver = object : BroadcastReceiver() {
        override fun onReceive(c: Context, intent: Intent) {
            when (intent.action) {
                // Give the kernel a moment to bind its own driver first, so a pad Android
                // can read is left to Android.
                UsbManager.ACTION_USB_DEVICE_ATTACHED -> {
                    main.removeCallbacks(rescan)
                    main.postDelayed(rescan, 500)
                }
                ACTION_PERMISSION -> scan(ask = false)
                UsbManager.ACTION_USB_DEVICE_DETACHED -> {
                    val dev = device(intent) ?: return
                    readers.remove(dev.deviceName)?.stop()
                    asked.remove(dev.deviceName)
                    logged.remove(dev.deviceName)
                    failures.remove(dev.deviceName)
                }
            }
        }
    }

    fun start() {
        val filter = IntentFilter().apply {
            addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED)
            addAction(UsbManager.ACTION_USB_DEVICE_DETACHED)
            addAction(ACTION_PERMISSION)
        }
        if (Build.VERSION.SDK_INT >= 33) {
            context.registerReceiver(receiver, filter, Context.RECEIVER_EXPORTED)
        } else {
            @Suppress("UnspecifiedRegisterReceiverFlag")
            context.registerReceiver(receiver, filter)
        }
        started = true
        scan()
    }

    fun stop() {
        started = false
        main.removeCallbacks(rescan)
        main.removeCallbacks(askAnyway)
        try {
            context.unregisterReceiver(receiver)
        } catch (_: Throwable) {
        }
        readers.values.forEach { it.stop() }
        readers.clear()
    }

    /**
     * Opens every pad-like device that is plugged in and not open yet. With [ask] false it
     * never shows a permission dialog.
     */
    fun scan(ask: Boolean = true) {
        for (dev in usb.deviceList.values) {
            if (dev.deviceName !in logged) {
                logged.add(dev.deviceName)
                LogBook.add("usb", describe(dev) + " -> " + (kind(dev)?.kind?.name ?: "not a pad we read") + if (usb.hasPermission(dev)) "" else ", no permission yet")
            }
            val pick = kind(dev)
            if (readers.containsKey(dev.deviceName) || pick == null) continue
            if (!usb.hasPermission(dev)) {
                // Devices the manifest lists get the system's own "Open Kumori Link?" prompt when
                // they are plugged in while the app is running, which also grants permission.
                // Asking as well would stack a second dialog on top of it.
                val systemAsks = started && listed(dev, pick) && attachedLive(dev)
                if (systemAsks) {
                    LogBook.add("usb", "leaving ${dev.deviceName} to the system's prompt")
                    main.removeCallbacks(askAnyway)
                    main.postDelayed(askAnyway, PROMPT_MS)
                }
                if (ask && !systemAsks && asked.add(dev.deviceName)) {
                    val flags = if (Build.VERSION.SDK_INT >= 31) PendingIntent.FLAG_MUTABLE else 0
                    val pi = PendingIntent.getBroadcast(
                        context, 0, Intent(ACTION_PERMISSION).setPackage(context.packageName), flags,
                    )
                    LogBook.add("usb", "asking for permission to open ${dev.deviceName} (%04x:%04x)".format(dev.vendorId, dev.productId))
                    usb.requestPermission(dev, pi)
                }
                continue
            }
            val reader = Reader(dev)
            readers[dev.deviceName] = reader
            reader.start()
        }
        present = usb.deviceList.keys.toHashSet()
    }

    private val logged = HashSet<String>()

    private fun describe(dev: UsbDevice) = buildString {
        append("%s %04x:%04x \"%s\"".format(dev.deviceName, dev.vendorId, dev.productId, dev.productName ?: "?"))
        for (i in 0 until dev.interfaceCount) {
            val f = dev.getInterface(i)
            append(" | if%d class %02x/%02x/%02x eps %d".format(f.id, f.interfaceClass, f.interfaceSubclass, f.interfaceProtocol, f.endpointCount))
        }
    }

    /**
     * Device names seen by the last scan, to tell a fresh plug-in from a pad that was there at
     * launch. Null before the first scan: a box with nothing plugged in has an empty one.
     */
    private var present: Set<String>? = null

    private fun attachedLive(dev: UsbDevice) = present?.let { dev.deviceName !in it } ?: false

    /** True for devices matched by res/xml/usb_pads.xml. */
    private fun listed(dev: UsbDevice, pick: Pick) =
        dev.vendorId == VENDOR_8BITDO || pick.kind != Kind.HID

    private enum class Kind { XINPUT, GIP, HID }

    private class Pick(val kind: Kind, val intf: UsbInterface, val inEp: UsbEndpoint, val outEp: UsbEndpoint?)

    private fun kind(dev: UsbDevice): Pick? {
        var hid: Pick? = null
        for (i in 0 until dev.interfaceCount) {
            val intf = dev.getInterface(i)
            var inEp: UsbEndpoint? = null
            var outEp: UsbEndpoint? = null
            for (e in 0 until intf.endpointCount) {
                val ep = intf.getEndpoint(e)
                if (ep.type != UsbConstants.USB_ENDPOINT_XFER_INT) continue
                if (ep.direction == UsbConstants.USB_DIR_IN && inEp == null) inEp = ep
                if (ep.direction == UsbConstants.USB_DIR_OUT && outEp == null) outEp = ep
            }
            if (inEp == null) continue
            val c = intf.interfaceClass
            val sub = intf.interfaceSubclass
            val proto = intf.interfaceProtocol
            // Taking an Xbox pad the kernel already reads would unbind the kernel driver, and
            // nothing binds it again when we let go: the pad would stay dead in other apps.
            if (c == 0xFF && sub == 0x5D && proto == 0x01) {
                return if (androidHasInputFor(dev)) null else Pick(Kind.XINPUT, intf, inEp, outEp)
            }
            if (c == 0xFF && sub == 0x47 && proto == 0xD0) {
                return if (androidHasInputFor(dev)) null else Pick(Kind.GIP, intf, inEp, outEp)
            }
            // Boot keyboards and mice (protocol 1 and 2) are left to Android.
            if (c == UsbConstants.USB_CLASS_HID && proto == 0 && hid == null) hid = Pick(Kind.HID, intf, inEp, outEp)
        }
        // Only take over HID devices Android made nothing of. One it did is mostly a mouse, a
        // keyboard or a headset, and would stop working. 8BitDo's dongle shows up as a keyboard.
        if (hid != null && (dev.vendorId == VENDOR_8BITDO || !androidKnows(dev))) return hid
        return null
    }

    private fun androidKnows(dev: UsbDevice): Boolean = android.view.InputDevice.getDeviceIds().any { id ->
        android.view.InputDevice.getDevice(id)?.let { it.vendorId == dev.vendorId && it.productId == dev.productId } ?: false
    }

    private fun androidHasInputFor(dev: UsbDevice): Boolean =
        android.view.InputDevice.getDeviceIds().any { id ->
            val d = android.view.InputDevice.getDevice(id) ?: return@any false
            // Only a real gamepad counts. 8BitDo's dongle also shows up as a keyboard, and
            // that interface carries no buttons or sticks.
            d.vendorId == dev.vendorId && d.productId == dev.productId &&
                d.getMotionRange(android.view.MotionEvent.AXIS_X, android.view.InputDevice.SOURCE_JOYSTICK) != null
        }

    private inner class Reader(private val dev: UsbDevice) {
        @Volatile private var running = false
        @Volatile private var conn: UsbDeviceConnection? = null
        @Volatile private var pick: Pick? = null
        private var hid: HidGamepad? = null
        private val id = "usb:" + dev.deviceName
        val key get() = id
        private var gipSequence = 0
        /**
         * Held for every write from outside the reader's thread and for closing. Closing a
         * connection while a write is still in it can crash inside Android's USB code.
         */
        private val gate = Any()
        private var motorsOn = false
        /** Its descriptor says it is no gamepad. Trying again won't change that. */
        private var hopeless = false
        private val name = (dev.productName ?: "USB controller").trim() + " (USB)"
        /** The Xbox button on Xbox One pads comes in its own report. */
        private var guide = false

        /**
         * Opening and closing talk to the device and can take most of a second, so all of it
         * happens on the reader's own thread. That also means the connection is only ever
         * closed by the thread that reads from it.
         */
        fun start() {
            running = true
            Thread({
                val ok = try {
                    open()
                } catch (e: Throwable) {
                    LogBook.add("usb", "${dev.deviceName}: open failed: $e")
                    false
                }
                try {
                    if (ok) loop(conn!!, pick!!)
                } finally {
                    val stopped = !running
                    synchronized(gate) {
                        // The pad holds its motors until told otherwise, even after we're gone.
                        if (motorsOn) runCatching { write(0, 0) }
                        running = false
                        runCatching { pick?.let { conn?.releaseInterface(it.intf) } }
                        runCatching { conn?.close() }
                        conn = null
                    }
                    readers.remove(dev.deviceName, this)
                    onGone(id)
                    LogBook.add("usb", "${dev.deviceName}: closed")
                    // Stopped and started again before this thread let go of the device: look
                    // again now that it is free. One that is still plugged in but wouldn't open
                    // or went dead gets a few more tries, further apart.
                    if (stopped) main.post(rescan) else if (!hopeless) main.post { retry() }
                }
            }, "usb-pad").start()
        }

        private fun retry() {
            if (!started || dev.deviceName !in usb.deviceList) return
            val n = (failures[dev.deviceName] ?: 0) + 1
            if (n > 5) return
            failures[dev.deviceName] = n
            main.removeCallbacks(rescan)
            main.postDelayed(rescan, 500L * n)
        }

        private fun open(): Boolean {
            val p = kind(dev) ?: return false
            val c = usb.openDevice(dev) ?: return false
            conn = c
            if (!c.claimInterface(p.intf, true)) return false
            pick = p
            when (p.kind) {
                Kind.XINPUT -> {
                    // Third-party 360 pads (8BitDo included) stay silent until the host sends
                    // this vendor request, as Linux's xpad does. Then a light for player 1, as every
                    // host sends one: waiting for the pad's first report before sending any left
                    // it to a pad that may itself be waiting for the host.
                    val buf = ByteArray(20)
                    c.controlTransfer(0xC1, 0x01, 0x0100, 0x0000, buf, buf.size, 200)
                    p.outEp?.let { c.bulkTransfer(it, byteArrayOf(0x01, 0x03, 0x02), 3, 200) }
                }
                Kind.GIP -> p.outEp?.let { c.bulkTransfer(it, byteArrayOf(0x05, 0x20, 0x00, 0x01, 0x00), 5, 200) }
                Kind.HID -> {
                    val desc = ByteArray(1024)
                    val n = c.controlTransfer(0x81, 0x06, 0x2200, p.intf.id, desc, desc.size, 500)
                    hid = if (n > 0) HidGamepad.parse(desc, n, dev.vendorId == VENDOR_8BITDO) else null
                    if (hid == null) {
                        LogBook.add("usb", "${dev.deviceName}: HID descriptor unreadable or not a gamepad ($n bytes)")
                        hopeless = n > 0
                        return false
                    }
                    // SET_IDLE 0: report only on change, which keeps the 8BitDo dongle quiet.
                    c.controlTransfer(0x21, 0x0A, 0, p.intf.id, null, 0, 200)
                }
            }
            LogBook.add("usb", "${dev.deviceName}: reading ${p.kind} pad \"$name\" on interface ${p.intf.id}")
            return true
        }

        private fun loop(c: UsbDeviceConnection, p: Pick) {
            Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO)
            val buf = ByteArray(maxOf(64, p.inEp.maxPacketSize))
            var last = PadState()
            var spare = PadState()
            var first = true
            var errors = 0
            // The last input report of a GIP pad, for when only its Xbox button changed.
            val gip = PadState()
            var reports = 0
            var lastRaw = 0L
            while (running) {
                val before = SystemClock.uptimeMillis()
                val n = c.bulkTransfer(p.inEp, buf, buf.size, 250)
                if (n <= 0) {
                    // A timeout is normal (no change) and takes the full 250 ms. A call that
                    // fails at once is a hard error: back off so it can't spin a core, and
                    // give up after a run of them.
                    if (n < 0 && SystemClock.uptimeMillis() - before < 100) {
                        errors++
                        if (errors > 100 || (errors > 3 && usb.deviceList[dev.deviceName] == null)) break
                        try {
                            Thread.sleep(20)
                        } catch (_: InterruptedException) {
                            break
                        }
                    }
                    continue
                }
                errors = 0
                if (reports == 0) main.post { failures.remove(dev.deviceName) }
                if (reports < 8 || SystemClock.uptimeMillis() - lastRaw > 2000) {
                    reports++
                    lastRaw = SystemClock.uptimeMillis()
                    LogBook.add("usb", "report ${n}B: " + buf.take(n.coerceAtMost(32)).joinToString(" ") { "%02x".format(it) })
                }
                if (p.kind == Kind.GIP && n >= 5 && buf[0].toInt() == 0x07) {
                    guide = buf[4].toInt() and 0x01 != 0
                    // The pad repeats this report until it is acknowledged.
                    if (buf[1].toInt() and 0x10 != 0) {
                        p.outEp?.let {
                            val ack = byteArrayOf(0x01, 0x20, buf[2], 0x09, 0x00, 0x07, 0x20, 0x02, 0, 0, 0, 0, 0)
                            c.bulkTransfer(it, ack, ack.size, 100)
                        }
                    }
                }
                val s = when (p.kind) {
                    Kind.XINPUT -> xinput(buf, n, spare)
                    Kind.GIP -> {
                        gip(buf, n, gip)
                        spare.set(if (guide) gip.buttons or Btn.GUIDE else gip.buttons, gip.lx, gip.ly, gip.rx, gip.ry, gip.lt, gip.rt)
                    }
                    Kind.HID -> hid?.decode(buf, n, spare)
                } ?: continue
                // Stopped while this report was on its way: the pad is already gone to the app.
                if (!running) break
                if (first || s != last) {
                    first = false
                    spare = last
                    last = s
                    onState(id, name, s)
                }
            }
        }

        fun rumble(low: Int, high: Int) = synchronized(gate) {
            if (running) {
                motorsOn = low > 0 || high > 0
                write(low, high)
            }
        }

        /** Xbox 360 pads take 6 to 9 for a steady light in one of the four quarters. */
        fun light(slot: Int) = synchronized(gate) {
            val p = pick
            if (running && p?.kind == Kind.XINPUT && p.outEp != null) {
                conn?.bulkTransfer(p.outEp, byteArrayOf(0x01, 0x03, (0x06 + slot.coerceIn(0, 3)).toByte()), 3, 100)
            }
        }

        private fun write(low: Int, high: Int) {
            val c = conn ?: return
            val p = pick ?: return
            val out = p.outEp ?: return
            val packet = when (p.kind) {
                // Xbox 360: [0x00, 0x08, 0x00, heavy, light, 0, 0, 0], as Linux's xpad sends it.
                Kind.XINPUT -> byteArrayOf(0x00, 0x08, 0x00, low.toByte(), high.toByte(), 0, 0, 0)
                // Xbox One (GIP): rumble command 0x09 on all motors, strength 0 to 127.
                Kind.GIP -> byteArrayOf(0x09, 0x00, (gipSequence++).toByte(), 0x09, 0x00, 0x0F, 0x00, 0x00,
                    (low / 2).toByte(), (high / 2).toByte(), 0xFF.toByte(), 0x00, 0xFF.toByte())
                Kind.HID -> return
            }
            runCatching { c.bulkTransfer(out, packet, packet.size, 100) }
        }

        /** Asks the reader thread to finish. It closes the device itself, so this never blocks. */
        fun stop() {
            running = false
            onGone(id)
        }
    }

    companion object {
        private const val ACTION_PERMISSION = "app.kumori.link.USB_PERMISSION"
        /** How long the system gets to show its prompt. */
        private const val PROMPT_MS = 2000L
        const val VENDOR_8BITDO = 0x2DC8

        private fun device(intent: Intent): UsbDevice? =
            if (Build.VERSION.SDK_INT >= 33) intent.getParcelableExtra(UsbManager.EXTRA_DEVICE, UsbDevice::class.java)
            else @Suppress("DEPRECATION") intent.getParcelableExtra<UsbDevice>(UsbManager.EXTRA_DEVICE)

        private fun s16(b: ByteArray, i: Int) = ((b[i].toInt() and 0xFF) or (b[i + 1].toInt() shl 8)).toShort().toInt()

        private fun axis(v: Int) = (v / 32767f).coerceIn(-1f, 1f)

        /** Xbox 360 input report: 00 14, buttons, triggers, four int16 sticks (Y up). */
        fun xinput(b: ByteArray, n: Int, into: PadState = PadState()): PadState? {
            if (n < 14 || b[0].toInt() != 0x00 || b[1].toInt() != 0x14) return null
            val b2 = b[2].toInt() and 0xFF
            val b3 = b[3].toInt() and 0xFF
            var btn = 0
            if (b2 and 0x01 != 0) btn = btn or Btn.UP
            if (b2 and 0x02 != 0) btn = btn or Btn.DOWN
            if (b2 and 0x04 != 0) btn = btn or Btn.LEFT
            if (b2 and 0x08 != 0) btn = btn or Btn.RIGHT
            if (b2 and 0x10 != 0) btn = btn or Btn.MENU
            if (b2 and 0x20 != 0) btn = btn or Btn.VIEW
            if (b2 and 0x40 != 0) btn = btn or Btn.LS
            if (b2 and 0x80 != 0) btn = btn or Btn.RS
            if (b3 and 0x01 != 0) btn = btn or Btn.LB
            if (b3 and 0x02 != 0) btn = btn or Btn.RB
            if (b3 and 0x04 != 0) btn = btn or Btn.GUIDE
            if (b3 and 0x10 != 0) btn = btn or Btn.A
            if (b3 and 0x20 != 0) btn = btn or Btn.B
            if (b3 and 0x40 != 0) btn = btn or Btn.X
            if (b3 and 0x80 != 0) btn = btn or Btn.Y
            return into.set(
                buttons = btn,
                lx = axis(s16(b, 6)), ly = -axis(s16(b, 8)),
                rx = axis(s16(b, 10)), ry = -axis(s16(b, 12)),
                lt = (b[4].toInt() and 0xFF) / 255f, rt = (b[5].toInt() and 0xFF) / 255f,
            )
        }

        /** Xbox One (GIP) input report, command 0x20. */
        fun gip(b: ByteArray, n: Int, into: PadState = PadState()): PadState? {
            if (n < 18 || b[0].toInt() != 0x20) return null
            val b4 = b[4].toInt() and 0xFF
            val b5 = b[5].toInt() and 0xFF
            var btn = 0
            if (b4 and 0x04 != 0) btn = btn or Btn.MENU
            if (b4 and 0x08 != 0) btn = btn or Btn.VIEW
            if (b4 and 0x10 != 0) btn = btn or Btn.A
            if (b4 and 0x20 != 0) btn = btn or Btn.B
            if (b4 and 0x40 != 0) btn = btn or Btn.X
            if (b4 and 0x80 != 0) btn = btn or Btn.Y
            if (b5 and 0x01 != 0) btn = btn or Btn.UP
            if (b5 and 0x02 != 0) btn = btn or Btn.DOWN
            if (b5 and 0x04 != 0) btn = btn or Btn.LEFT
            if (b5 and 0x08 != 0) btn = btn or Btn.RIGHT
            if (b5 and 0x10 != 0) btn = btn or Btn.LB
            if (b5 and 0x20 != 0) btn = btn or Btn.RB
            if (b5 and 0x40 != 0) btn = btn or Btn.LS
            if (b5 and 0x80 != 0) btn = btn or Btn.RS
            val lt = ((b[6].toInt() and 0xFF) or ((b[7].toInt() and 0x03) shl 8)) / 1023f
            val rt = ((b[8].toInt() and 0xFF) or ((b[9].toInt() and 0x03) shl 8)) / 1023f
            return into.set(
                buttons = btn,
                lx = axis(s16(b, 10)), ly = -axis(s16(b, 12)),
                rx = axis(s16(b, 14)), ry = -axis(s16(b, 16)),
                lt = lt, rt = rt,
            )
        }
    }
}
