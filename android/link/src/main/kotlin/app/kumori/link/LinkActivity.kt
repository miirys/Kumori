package app.kumori.link

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.content.res.Configuration
import android.hardware.input.InputManager
import android.net.ConnectivityManager
import android.net.LinkProperties
import android.net.Network
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.Message
import android.os.SystemClock
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.WindowManager
import app.kumori.link.ui.LinkScreen
import app.kumori.link.ui.Look
import app.kumori.link.usb.UsbPadDriver
import org.json.JSONArray
import org.json.JSONObject
import java.net.Inet4Address
import java.net.NetworkInterface

/**
 * The whole app: one screen that must stay open, because Android only gives controller
 * input to the app in front.
 */
class LinkActivity : Activity(), InputManager.InputDeviceListener {
    private lateinit var screen: LinkScreen
    private val main = Handler(Looper.getMainLooper())
    private var focused = true
    /** What [screen] was built for. Text sizes are fixed when it is built. */
    private var builtFor = Triple(0f, 0f, 0)

    private fun scale() = resources.configuration.let { Triple(resources.displayMetrics.density, it.fontScale, it.screenHeightDp) }

    private val pads = Pads(onChange = ::changed, onGone = ::gone)
    private lateinit var usbPads: UsbPadDriver
    private lateinit var motors: Motors

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        ip = address()
        build()

        Link.start(applicationContext, this, ::header, ::stateJson)
        Link.relay.onStats = { now { showStats(it) } }
        Link.relay.onRumble = { slot, low, high, ms -> now { rumble(slot, low, high, ms) } }
        // 2.4 GHz dongles the box's kernel can't read (8BitDo's included) are read directly.
        usbPads = UsbPadDriver(
            applicationContext,
            onState = { key, name, state -> now { pads.usb(key, name, state) } },
            onGone = { key -> now { pads.usbGone(key) } },
            inFront = { focused },
        )
        motors = Motors(usbPads::rumble)
        usbPads.start()

        val im = getSystemService(Context.INPUT_SERVICE) as InputManager
        im.registerInputDeviceListener(this, main)
        LogBook.add("input", "devices at start:")
        for (id in InputDevice.getDeviceIds()) InputDevice.getDevice(id)?.let { LogBook.add("input", "  " + Pads.describe(it)) }
        // Claim pads that are already connected, so they show before the first press.
        for (id in InputDevice.getDeviceIds()) InputDevice.getDevice(id)?.let { if (pads.isPad(it)) pads.padFor(it)?.let(::changed) }
        showStats(Link.relay.stats())
        watchNetwork()
    }

    override fun onDestroy() {
        (getSystemService(Context.INPUT_SERVICE) as InputManager).unregisterInputDeviceListener(this)
        runCatching { (getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager).unregisterNetworkCallback(network) }
        // Read again by the next screen, if there is one. Until then nobody holds them.
        for (p in pads.all.values) Link.update(this, snapshot(p, Relay.FLAG_GONE))
        main.removeCallbacksAndMessages(null)
        closed = true
        motors.close()
        usbPads.stop()
        Link.stop(this)
        super.onDestroy()
    }

    /** Set once this screen is finished. The USB and network threads may still have news for it. */
    private var closed = false

    /**
     * Runs [f] on the main thread without waiting for the next frame. A plain post waits
     * behind any redraw that is already asked for, which held controller input back by up to a
     * frame whenever something on screen moved.
     */
    private fun now(f: () -> Unit) {
        val m = Message.obtain(main) { if (!closed) f() }
        m.isAsynchronous = true
        main.sendMessage(m)
    }

    private fun build() {
        Look.load(this)
        builtFor = scale()
        screen = LinkScreen(LinkScreen.fit(this))
        setContentView(screen)
    }

    /**
     * The activity is never recreated: that would let go of every controller in the middle of
     * a game, and a TV switching inputs is enough to change the box's display. Only a change
     * of scale needs anything, a screen built for it.
     */
    override fun onConfigurationChanged(c: Configuration) {
        super.onConfigurationChanged(c)
        if (builtFor == scale()) return
        build()
        for (p in pads.all.values) screen.show(p, focused)
        refreshStatus()
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        // Android normally holds joystick events until the next frame and hands them over in a
        // batch. Ask for each one the moment it arrives instead.
        if (Build.VERSION.SDK_INT >= 30) {
            window.decorView.requestUnbufferedDispatch(InputDevice.SOURCE_CLASS_JOYSTICK)
            LogBook.add("input", "unbuffered joystick dispatch on")
        } else {
            LogBook.add("input", "Android ${Build.VERSION.RELEASE}: joystick events arrive once per frame")
        }
    }

    /** Android opened Kumori Link for a USB pad that was just plugged in, which also lets us read it. */
    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        usbPads.scan(ask = false)
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus == focused) return
        focused = hasFocus
        LogBook.add("app", if (hasFocus) "back in front, controllers live" else "lost focus: controllers sent as released until it's back")
        if (!hasFocus) for (p in pads.all.values) if (!p.usb) p.letGo()
        pads.all.values.forEach(::changed)
        refreshStatus()
        // The dialog that just closed may have been the one that lets us read a USB pad. If it
        // didn't, Link asks, once for each time a pad is plugged in.
        if (hasFocus) usbPads.scan()
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (pads.key(event)) return true
        // Menu on the remote shows the version and where the log page is.
        if (event.keyCode == KeyEvent.KEYCODE_MENU || event.keyCode == KeyEvent.KEYCODE_INFO) {
            if (event.action == KeyEvent.ACTION_UP) screen.info()
            return true
        }
        if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) {
            LogBook.add("key", "not a controller: ${KeyEvent.keyCodeToString(event.keyCode)} from ${event.device?.name}")
        }
        return super.dispatchKeyEvent(event)
    }

    /** A phone has no Menu button. A tap shows the same. */
    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (event.action == MotionEvent.ACTION_UP) screen.info()
        return true
    }

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        if (pads.motion(event)) return true
        return super.dispatchGenericMotionEvent(event)
    }

    override fun onInputDeviceAdded(id: Int) {
        val dev = InputDevice.getDevice(id) ?: return
        LogBook.add("input", "added " + Pads.describe(dev))
        if (pads.isPad(dev)) pads.padFor(dev)?.let(::changed)
    }

    override fun onInputDeviceRemoved(id: Int) {
        LogBook.add("input", "removed id $id")
        pads.removed(id)
    }

    override fun onInputDeviceChanged(id: Int) {
        val dev = InputDevice.getDevice(id) ?: return
        LogBook.add("input", "changed " + Pads.describe(dev))
        pads.changed(dev)?.let(::changed)
    }

    private fun snapshot(p: Pad, flags: Int = 0): Snapshot {
        // A pad read over USB keeps working behind other apps. Android's own pads don't.
        val paused = !focused && !p.usb
        if (paused || flags != 0) return Snapshot(p.slot, 0, 0, 0, 0, 0, 0, 0, flags or if (paused) Relay.FLAG_PAUSED else 0)
        val now = SystemClock.uptimeMillis()
        val (lx, ly) = p.left(now)
        val (rx, ry) = p.right(now)
        p.sentLx = lx; p.sentLy = ly; p.sentRx = rx; p.sentRy = ry
        return Snapshot(p.slot, p.buttons, p.ltByte(), p.rtByte(), p.stick(lx, false), p.stick(ly, true), p.stick(rx, false), p.stick(ry, true), 0)
    }

    // A stick that has gone still sends no more events, so the correction for its resting
    // point would never go out. Look again a few times a second and send it if it changed, until
    // every stick has been still for long enough that nothing more can.
    private val lastSent = HashMap<Int, Snapshot>()
    private var checking = false
    private var checkUntil = 0L
    private val recheck = object : Runnable {
        override fun run() {
            checking = pads.all.isNotEmpty() && SystemClock.uptimeMillis() < checkUntil
            for (p in pads.all.values) if (lastSent[p.deviceId] != snapshot(p)) changed(p)
            // [changed] may have asked for the next look already. Two at once would never merge.
            main.removeCallbacks(this)
            if (checking) main.postDelayed(this, 250)
        }
    }

    private fun changed(p: Pad) {
        // The first news of a pad: its player light should say which player it is.
        if (p.usb && p.deviceId !in lastSent) pads.usbKey(p.deviceId)?.let { motors.light(it, p.slot, usbPads::light) }
        val s = snapshot(p)
        lastSent[p.deviceId] = s
        Link.update(this, s)
        screen.show(p, focused)
        checkUntil = SystemClock.uptimeMillis() + 2 * Pad.Rest.SETTLE
        if (!checking) { checking = true; main.postDelayed(recheck, 250) }
    }

    private fun gone(p: Pad) {
        lastSent.remove(p.deviceId)
        Link.update(this, snapshot(p, Relay.FLAG_GONE))
        screen.remove(p.deviceId)
        refreshStatus()
    }

    /** The game's rumble for the pad in [slot]. See [Motors.set]. */
    private fun rumble(slot: Int, low: Int, high: Int, ms: Int) {
        val p = pads.all.values.firstOrNull { it.slot == slot } ?: return
        motors.set(Motors.Target(p.deviceId, if (p.usb) pads.usbKey(p.deviceId) else null), low, high, ms)
    }

    // The network. The address is only looked up when Android says something changed.

    private var ip: String? = null
    private val network = object : ConnectivityManager.NetworkCallback() {
        override fun onAvailable(n: Network) = look()
        override fun onLinkPropertiesChanged(n: Network, p: LinkProperties) = look()
        override fun onLost(n: Network) = found(null)
        private fun look() = found(address())
        private fun found(address: String?) = now { if (ip != address) { ip = address; refreshStatus() } }
    }

    private fun watchNetwork() {
        runCatching { (getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager).registerDefaultNetworkCallback(network) }
            .onFailure { LogBook.add("net", "can't watch the network: ${it.message}") }
    }

    private fun address() = interfaces().firstOrNull()?.second

    /**
     * Every home network this box is on and its address there, cable first, then Wi-Fi. A phone's
     * mobile connection and a VPN don't count: no Apple TV can find it there.
     */
    private fun interfaces(): List<Pair<String, String>> = runCatching {
        NetworkInterface.getNetworkInterfaces().toList().filter { it.isUp && !it.isLoopback && !it.isPointToPoint && it.supportsMulticast() }.flatMap { nif ->
            nif.inetAddresses.toList().filterIsInstance<Inet4Address>().map { nif.name to it.hostAddress!! }
        }.sortedBy { if (it.first.startsWith("eth")) 0 else if (it.first.startsWith("wlan")) 1 else 2 }
    }.getOrDefault(emptyList())

    private var lastStats = Relay.Stats()

    private fun showStats(s: Relay.Stats) { lastStats = s; refreshStatus() }

    private fun refreshStatus() = screen.status(lastStats, ip, focused)

    // Log page. No addresses here: people send this log on when they ask for help.

    private fun header(): String = buildString {
        appendLine("Kumori Link ${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE})")
        appendLine("Device: ${Build.MANUFACTURER} ${Build.MODEL} (${Build.DEVICE}), Android ${Build.VERSION.RELEASE} / API ${Build.VERSION.SDK_INT}")
        appendLine("Uptime: ${LogBook.uptime()}   in front: $focused")
        appendLine("Network: " + interfaces().joinToString(", ") { it.first }.ifEmpty { "none" })
        val s = Link.relay.stats()
        fun ms(v: Double?) = v?.let { "%.2f".plain(it) } ?: "-"
        appendLine("Apple TV: ${if (s.connected) s.subscriberName ?: "connected" else "none"}  round trip ${ms(s.rttMs)} ms (min ${ms(s.rttMinMs)}, max ${ms(s.rttMaxMs)})  sent ${s.sent}  ${s.sentPerSecond}/s  lost pings ${s.lost}  udp ${s.port}")
        appendLine("Input devices:")
        for (id in InputDevice.getDeviceIds()) InputDevice.getDevice(id)?.let { appendLine("  " + Pads.describe(it)) }
    }

    private fun stateJson(): String {
        val s = Link.relay.stats()
        val list = JSONArray()
        onMain { pads.all.values.map { p -> JSONObject().apply {
            put("player", p.slot + 1); put("name", p.name); put("buttons", "0x%04x".format(p.buttons))
            put("lt", p.ltByte()); put("rt", p.rtByte())
            put("left", "%.3f, %.3f".plain(p.lx, p.ly)); put("right", "%.3f, %.3f".plain(p.rx, p.ry))
            put("events", p.events)
        } } }?.forEach { list.put(it) }
        return JSONObject().apply {
            put("inFront", focused)
            put("appleTv", s.subscriberName ?: if (s.connected) "connected" else JSONObject.NULL)
            put("roundTripMs", s.rttMs?.let { Math.round(it * 100) / 100.0 } ?: JSONObject.NULL)
            put("packetsPerSecond", s.sentPerSecond)
            put("packetsSent", s.sent)
            put("lostPings", s.lost)
            put("controllers", list)
            put("uptime", LogBook.uptime())
        }.toString()
    }

    /** Runs [f] on the main thread and waits up to 200 ms, since pad state lives there. */
    private fun <T> onMain(f: () -> T): T? {
        val q = java.util.concurrent.ArrayBlockingQueue<Result<T>>(1)
        main.post { q.offer(runCatching(f)) }
        return q.poll(200, java.util.concurrent.TimeUnit.MILLISECONDS)?.getOrNull()
    }
}

/**
 * The network parts. They belong to the newest screen: a screen Android is still clearing away
 * when the app is opened again must not take them down with it.
 */
object Link {
    /** The name the Apple TV lists this box under. Kumori remembers the box by it, so it must not change. */
    val name get() = "Kumori Link · ${Build.MODEL}"
    lateinit var relay: Relay
        private set
    private var web: LogServer? = null
    private var owner: Any? = null
    private var header: () -> String = { "" }
    private var state: () -> String = { "{}" }

    fun start(context: Context, owner: Any, header: () -> String, state: () -> String) {
        val running = this.owner != null
        this.owner = owner
        this.header = header
        this.state = state
        if (running) {
            // The new screen counts its controllers afresh.
            for (slot in 0..3) relay.update(Snapshot(slot, 0, 0, 0, 0, 0, 0, 0, Relay.FLAG_GONE))
            return
        }
        LogBook.add("app", "Kumori Link ${BuildConfig.VERSION_NAME} on ${Build.MANUFACTURER} ${Build.MODEL}, Android ${Build.VERSION.RELEASE}")
        relay = Relay(context).also { it.start(name) }
        web = LogServer({ this.state() }, { this.header() }).also { it.start() }
    }

    /** Sends [s], unless another screen has taken over from [owner]. */
    fun update(owner: Any, s: Snapshot) { if (this.owner === owner) relay.update(s) }

    fun stop(owner: Any) {
        if (this.owner !== owner) return
        this.owner = null
        header = { "" }
        state = { "{}" }
        relay.stop()
        web?.stop()
        web = null
    }
}
