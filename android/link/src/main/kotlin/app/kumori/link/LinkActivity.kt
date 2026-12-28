package app.kumori.link

import android.annotation.SuppressLint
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
import android.provider.Settings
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
    @Volatile private var focused = true
    /** What [screen] was built for. Text sizes are fixed when it is built. */
    private var builtFor = Triple(0f, 0f, 0)

    private fun scale() = resources.configuration.let { Triple(resources.displayMetrics.density, it.fontScale, minOf(it.screenHeightDp, it.screenWidthDp)) }

    /**
     * Held for everything that touches [pads]: the USB driver reads its pads on threads of their
     * own, and what they read goes out from there. The screen is told later, by the main thread.
     */
    private val gate = Any()
    private val pads = Pads(onChange = ::changed, onGone = ::gone)
    private lateinit var usbPads: UsbPadDriver
    private lateinit var motors: Motors

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        ip = address()
        build()

        Link.start(applicationContext, this, ::header, ::stateJson)
        Link.relay.onStats = { later { showStats(it) } }
        Link.relay.onRumble = { slot, low, high, ms -> now { rumble(slot, low, high, ms) } }
        // 2.4 GHz dongles the box's kernel can't read (8BitDo's included) are read directly.
        usbPads = UsbPadDriver(
            applicationContext,
            onState = { key, name, state -> synchronized(gate) { if (!closed) pads.usb(key, name, state) } },
            onGone = { key -> synchronized(gate) { if (!closed) pads.usbGone(key) } },
            inFront = { focused },
        )
        motors = Motors(usbPads::rumble)
        usbPads.start()

        val im = getSystemService(Context.INPUT_SERVICE) as InputManager
        im.registerInputDeviceListener(this, main)
        LogBook.add("input", "devices at start:")
        for (id in InputDevice.getDeviceIds()) InputDevice.getDevice(id)?.let { LogBook.add("input", "  " + Pads.describe(it)) }
        // Claim pads that are already connected, so they show before the first press.
        for (id in InputDevice.getDeviceIds()) found(id)
        showStats(Link.relay.stats())
        watchNetwork()
    }

    override fun onDestroy() {
        (getSystemService(Context.INPUT_SERVICE) as InputManager).unregisterInputDeviceListener(this)
        runCatching { (getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager).unregisterNetworkCallback(network) }
        // Read again by the next screen, if there is one. Until then nobody holds them.
        synchronized(gate) {
            for (p in pads.all.values) letGo(p, Relay.FLAG_GONE)
            closed = true
        }
        main.removeCallbacksAndMessages(null)
        motors.close()
        usbPads.stop()
        Link.stop(this)
        super.onDestroy()
    }

    /** Set once this screen is finished. The USB and network threads may still have news for it. */
    @Volatile private var closed = false

    /** Runs [f] on the main thread, in its turn. For what only the screen needs to know. */
    private fun later(f: () -> Unit) { main.post { if (!closed) f() } }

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
        screen.onStep = ::settings
        screen.onRest = ::dim
        setContentView(screen)
    }

    /** Android's own page for what the screen asks for, or all of its settings where it has none. */
    private fun settings(page: String) {
        val wanted = if (page == "wifi") Settings.ACTION_WIFI_SETTINGS else Settings.ACTION_BLUETOOTH_SETTINGS
        for (action in listOf(wanted, Settings.ACTION_SETTINGS)) {
            if (runCatching { startActivity(Intent(action)) }.isSuccess) return
        }
    }

    /** A phone's backlight goes down with the picture. A TV has none of its own to turn down. */
    private fun dim(dark: Boolean) {
        window.attributes = window.attributes.apply { screenBrightness = if (dark) 0.01f else WindowManager.LayoutParams.BRIGHTNESS_OVERRIDE_NONE }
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
        showPads()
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
            LogBook.add("input", "Android ${Build.VERSION.RELEASE}: joystick events arrive " + if (unbuffer()) "one by one" else "once per frame")
        }
    }

    /**
     * Before Android 11 an app may ask that only for a finger on the screen, though the window
     * does it for every event once it is set. A finger lifted sets it back, so it is set again
     * after each touch. Where this is not to be had, nothing changes.
     */
    @SuppressLint("DiscouragedPrivateApi")
    private fun unbuffer() = runCatching {
        val root = window.decorView.parent
        root.javaClass.getDeclaredField("mUnbufferedInputDispatch").apply { isAccessible = true }.setBoolean(root, true)
    }.isSuccess

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        screen.touched()
        val used = super.dispatchTouchEvent(event)
        if (Build.VERSION.SDK_INT < 30 && event.actionMasked == MotionEvent.ACTION_UP) main.post { unbuffer() }
        return used
    }

    override fun onStart() {
        super.onStart()
        Link.relay.announceNow()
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
        synchronized(gate) {
            if (!hasFocus) for (p in pads.all.values) if (!p.usb) p.letGo()
            pads.all.values.forEach(::changed)
        }
        refreshStatus()
        // The dialog that just closed may have been the one that lets us read a USB pad. If it
        // didn't, Link asks, once for each time a pad is plugged in.
        if (hasFocus) usbPads.scan()
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (synchronized(gate) { pads.key(event) }) return true
        screen.touched()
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

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        if (synchronized(gate) { pads.motion(event) }) return true
        return super.dispatchGenericMotionEvent(event)
    }

    override fun onInputDeviceAdded(id: Int) {
        val dev = InputDevice.getDevice(id) ?: return
        LogBook.add("input", "added " + Pads.describe(dev))
        found(id)
    }

    /** A device that is there: a pad among them shows before its first press. */
    private fun found(id: Int) {
        val dev = InputDevice.getDevice(id) ?: return
        synchronized(gate) { if (pads.isPad(dev)) pads.padFor(dev)?.let(::changed) }
        showPads()
    }

    override fun onInputDeviceRemoved(id: Int) {
        LogBook.add("input", "removed id $id")
        synchronized(gate) { pads.removed(id) }
    }

    override fun onInputDeviceChanged(id: Int) {
        val dev = InputDevice.getDevice(id) ?: return
        LogBook.add("input", "changed " + Pads.describe(dev))
        synchronized(gate) { pads.changed(dev)?.let(::changed) }
    }

    // What a pad does, from here to [gone], runs on the thread that read it, holding [gate].

    /** Sends [p] as it is now. The same state twice goes out once. */
    private fun send(p: Pad) {
        // A pad read over USB keeps working behind other apps. Android's own pads don't.
        if (!focused && !p.usb) { letGo(p, Relay.FLAG_PAUSED); return }
        p.correct(SystemClock.uptimeMillis())
        Link.update(this, p.slot, p.buttons, p.ltByte(), p.rtByte(),
            p.stick(p.sentLx, false), p.stick(p.sentLy, true), p.stick(p.sentRx, false), p.stick(p.sentRy, true), 0)
    }

    private fun letGo(p: Pad, flags: Int) = Link.update(this, p.slot, 0, 0, 0, 0, 0, 0, 0, flags)

    // A stick that has gone still sends no more events, so the correction for its resting
    // point would never go out. Look again a few times a second, until every stick has been still
    // for long enough that nothing more can change.
    private var checking = false
    private var checkUntil = 0L
    private val recheck = object : Runnable {
        override fun run() = synchronized(gate) {
            checking = pads.all.isNotEmpty() && SystemClock.uptimeMillis() < checkUntil
            for (p in pads.all.values) send(p)
            if (checking) main.postDelayed(this, 250)
        }
    }

    private fun changed(p: Pad) {
        send(p)
        p.touched = p.touched or p.buttons
        // The first news of a pad: its player light should say which player it is.
        if (!p.known) {
            p.known = true
            if (p.usb) pads.usbKey(p.deviceId)?.let { motors.light(it, p.slot, usbPads::light) }
            later(::showPads)
        }
        if (screen.asleep) screen.wakeSoon()
        checkUntil = SystemClock.uptimeMillis() + 2 * Pad.Rest.SETTLE
        if (!checking) { checking = true; main.postDelayed(recheck, 250) }
    }

    private fun gone(p: Pad) {
        letGo(p, Relay.FLAG_GONE)
        later(::showPads)
    }

    /** The controllers there are, for the screen. How they are held it looks up itself, once a frame. */
    private fun showPads() = screen.pads(synchronized(gate) { pads.all.values.sortedBy { it.slot } })

    /** The game's rumble for the pad in [slot]. See [Motors.set]. */
    private fun rumble(slot: Int, low: Int, high: Int, ms: Int) {
        val to = synchronized(gate) {
            val p = pads.all.values.firstOrNull { it.slot == slot } ?: return
            Motors.Target(p.deviceId, if (p.usb) pads.usbKey(p.deviceId) else null)
        }
        motors.set(to, low, high, ms)
    }

    // The network. The address is only looked up when Android says something changed.

    private var ip: String? = null
    private val network = object : ConnectivityManager.NetworkCallback() {
        override fun onAvailable(n: Network) = look()
        override fun onLinkPropertiesChanged(n: Network, p: LinkProperties) = look()
        override fun onLost(n: Network) = found(null)
        private fun look() = found(address())
        private fun found(address: String?) = later { if (ip != address) { ip = address; if (address != null) Link.relay.announceNow(); refreshStatus() } }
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
        synchronized(gate) { pads.all.values.map { p -> JSONObject().apply {
            put("player", p.slot + 1); put("name", p.name); put("buttons", "0x%04x".format(p.buttons))
            put("lt", p.ltByte()); put("rt", p.rtByte())
            put("left", "%.3f, %.3f".plain(p.lx, p.ly)); put("right", "%.3f, %.3f".plain(p.rx, p.ry))
            put("events", p.events)
        } } }.forEach { list.put(it) }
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
    @Volatile private var owner: Any? = null
    private var header: () -> String = { "" }
    private var state: () -> String = { "{}" }

    fun start(context: Context, owner: Any, header: () -> String, state: () -> String) {
        val running = this.owner != null
        this.owner = owner
        this.header = header
        this.state = state
        if (running) {
            // The new screen counts its controllers afresh.
            for (slot in 0..3) relay.update(slot, 0, 0, 0, 0, 0, 0, 0, Relay.FLAG_GONE)
            return
        }
        LogBook.add("app", "Kumori Link ${BuildConfig.VERSION_NAME} on ${Build.MANUFACTURER} ${Build.MODEL}, Android ${Build.VERSION.RELEASE}")
        relay = Relay(context).also { it.start(name) }
        web = LogServer({ this.state() }, { this.header() }).also { it.start() }
    }

    /** Sends a controller's state, unless another screen has taken over from [owner]. */
    fun update(owner: Any, slot: Int, buttons: Int, lt: Int, rt: Int, lx: Int, ly: Int, rx: Int, ry: Int, flags: Int) {
        if (this.owner === owner) relay.update(slot, buttons, lt, rt, lx, ly, rx, ry, flags)
    }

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
