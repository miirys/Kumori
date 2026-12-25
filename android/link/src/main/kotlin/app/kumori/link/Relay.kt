package app.kumori.link

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.net.wifi.WifiManager
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.os.Process
import android.os.SystemClock
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetSocketAddress
import java.net.SocketAddress
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** One controller's state, copied on the main thread and sent from the relay thread. */
data class Snapshot(
    val slot: Int, val buttons: Int, val lt: Int, val rt: Int,
    val lx: Int, val ly: Int, val rx: Int, val ry: Int, val flags: Int,
)

/**
 * Sends controller state to one Apple TV over UDP. The Apple TV finds this box over Bonjour,
 * says HELLO, and from then on gets every change the moment it happens. See
 * docs/kumori-link-protocol.md.
 */
class Relay(private val context: Context) {
    companion object {
        const val PORT = 47820
        const val SERVICE = "_kumorilink._udp."
        const val VERSION = 1
        const val HELLO = 1; const val INFO = 2; const val STATE = 3; const val PING = 4; const val PONG = 5
        const val BYE = 6; const val RUMBLE = 7
        const val FLAG_PAUSED = 1; const val FLAG_GONE = 2
        private const val SUBSCRIBER_TIMEOUT_MS = 5000L
        /** How long a change is sent again, and how often. */
        private const val REPEAT_FOR_MS = 150L
        private const val REPEAT_EVERY_MS = 20L
        private const val FULL_EVERY_MS = 500L
        private const val PING_EVERY_MS = 1000L
        private const val PUBLISH_EVERY_MS = 500L
        /** The longest device model INFO carries, in bytes. */
        private const val MODEL_BYTES = 64
        /** The longest name Bonjour takes, in bytes. Announcing a longer one fails every time. */
        private const val NAME_BYTES = 63

        /** The start of [s] that fits in [max] bytes, never ending halfway through a character. */
        fun short(s: String, max: Int): String {
            var end = 0
            var bytes = 0
            while (end < s.length) {
                val next = end + Character.charCount(s.codePointAt(end))
                bytes += s.substring(end, next).toByteArray().size
                if (bytes > max) break
                end = next
            }
            return s.substring(0, end)
        }
    }

    /** What the screen and the log page show. No addresses: this ends up in logs people share. */
    data class Stats(
        val connected: Boolean = false, val subscriberName: String? = null,
        val rttMs: Double? = null, val rttMinMs: Double? = null, val rttMaxMs: Double? = null,
        val sent: Long = 0, val sentPerSecond: Int = 0, val port: Int = PORT, val lost: Int = 0,
        /** The name Bonjour gave this box. Android adds a number when the name is already taken. */
        val announced: String? = null,
    )

    private val thread = HandlerThread("relay", Process.THREAD_PRIORITY_URGENT_DISPLAY).apply { start() }
    private val handler = Handler(thread.looper)
    private lateinit var socket: DatagramSocket
    private var multicast: WifiManager.MulticastLock? = null
    private var wifiLock: WifiManager.WifiLock? = null
    private var nsd: NsdManager? = null
    private var registration: NsdManager.RegistrationListener? = null
    private var announced: String? = null
    private var announceTries = 0

    // Everything from here to [stats] belongs to the relay thread.
    private var subscriber: SocketAddress? = null
    private var subscriberName: String? = null
    private var session = 0
    /** Apple TVs another one took over from. They keep saying HELLO, which must not take it back. */
    private val replaced = HashSet<Int>()
    private var lastHeard = 0L
    /**
     * Starts from the clock, not from 0. An app closed without a goodbye and opened again at once
     * would count below what the Apple TV last took, and every packet would look old to it.
     */
    private var seq = SystemClock.elapsedRealtime().toInt()
    private val latest = arrayOfNulls<Snapshot>(4)
    /** Controllers that just left, repeated like any other change in case the packet is lost. */
    private val leaving = arrayOfNulls<Snapshot>(4)
    private val changedAt = LongArray(4)
    private var lastFull = 0L
    private var lastPing = 0L
    private var tickAt = 0L
    private var sent = 0L
    private var rateFrom = 0L
    private var rateSent = 0L
    private var perSecond = 0
    private var lastPublish = 0L
    private var pingId = 0
    private val pings = HashMap<Int, Long>()
    private val rtt = ArrayDeque<Double>()
    private var lostPings = 0
    private var sendFailures = 0
    private var failureLogged = 0L
    @Volatile private var stats = Stats()

    /** Both are called on the relay thread. */
    @Volatile var onStats: ((Stats) -> Unit)? = null
    @Volatile var onRumble: ((slot: Int, low: Int, high: Int, ms: Int) -> Unit)? = null

    private val out = ByteBuffer.allocate(256).order(ByteOrder.LITTLE_ENDIAN)
    private val datagram = DatagramPacket(out.array(), 0)

    /** The UDP port in use, once [start] has returned. */
    val port get() = socket.localPort

    fun start(deviceName: String, port: Int = PORT) {
        socket = try {
            DatagramSocket(null).apply { reuseAddress = true; bind(InetSocketAddress(port)) }
        } catch (e: Exception) {
            LogBook.add("net", "port $port busy (${e.message}), using a free one")
            DatagramSocket(0)
        }
        // DSCP EF (46): Wi-Fi puts these in the voice queue, which skips ahead of bulk traffic.
        runCatching { socket.trafficClass = 0xB8 }
        LogBook.add("net", "listening on UDP ${socket.localPort}")
        stats = Stats(port = socket.localPort)
        Thread(::receive, "relay-rx").apply { priority = Thread.MAX_PRIORITY; isDaemon = true; start() }

        val wifi = runCatching { context.applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager }.getOrNull()
        runCatching {
            multicast = wifi?.createMulticastLock("kumori-link")?.apply { setReferenceCounted(false); acquire() }
        }.onFailure { LogBook.add("net", "no multicast lock: ${it.message}") }
        // Keeps Wi-Fi out of power save while relaying. In power save the radio sleeps between
        // beacons and a button press can wait 100 ms or more to leave the box. Held only while
        // an Apple TV is listening.
        runCatching {
            @Suppress("DEPRECATION")
            val mode = if (Build.VERSION.SDK_INT >= 29) WifiManager.WIFI_MODE_FULL_LOW_LATENCY else WifiManager.WIFI_MODE_FULL_HIGH_PERF
            wifiLock = wifi?.createWifiLock(mode, "kumori-link-latency")?.apply { setReferenceCounted(false) }
        }.onFailure { LogBook.add("net", "no Wi-Fi lock: ${it.message}") }
        handler.post { register(deviceName) }
    }

    fun stop() {
        onStats = null
        onRumble = null
        handler.removeCallbacksAndMessages(null)
        handler.post {
            subscriber?.let { packet(BYE); flush(it) }
            subscriber = null
            runCatching { registration?.let { nsd?.unregisterService(it) } }
            registration = null
            runCatching { multicast?.release() }
            runCatching { wifiLock?.release() }
            runCatching { socket.close() }
            // The relay thread is this object's own. A new Relay starts a new one.
            thread.quitSafely()
        }
    }

    private fun register(name: String) {
        val info = NsdServiceInfo().apply {
            serviceName = short(name, NAME_BYTES)
            serviceType = SERVICE
            port = socket.localPort
            runCatching {
                setAttribute("v", VERSION.toString())
                setAttribute("model", Build.MODEL)
                setAttribute("http", LogServer.PORT.toString())
            }
        }
        val listener = object : NsdManager.RegistrationListener {
            override fun onServiceRegistered(s: NsdServiceInfo) {
                val given = s.serviceName
                LogBook.add("net", "Bonjour: announced as \"$given\" ($SERVICE)")
                handler.post { announceTries = 0; announced = given; publish() }
            }
            override fun onRegistrationFailed(s: NsdServiceInfo, code: Int) {
                LogBook.add("net", "Bonjour: announce failed, code $code")
                handler.post { registration = null; registerLater(name) }
            }
            override fun onServiceUnregistered(s: NsdServiceInfo) = LogBook.add("net", "Bonjour: withdrawn")
            override fun onUnregistrationFailed(s: NsdServiceInfo, code: Int) = LogBook.add("net", "Bonjour: withdraw failed, code $code")
        }
        try {
            val manager = nsd ?: (context.getSystemService(Context.NSD_SERVICE) as NsdManager).also { nsd = it }
            registration = listener
            manager.registerService(info, NsdManager.PROTOCOL_DNS_SD, listener)
        } catch (e: Exception) {
            LogBook.add("net", "Bonjour unavailable: ${e.message}")
            registration = null
            registerLater(name)
        }
    }

    /** Without the announcement no Apple TV can find this box, so keep trying, less often each time. */
    private fun registerLater(name: String) {
        announceTries++
        handler.postDelayed({ register(name) }, (2000L shl minOf(announceTries, 5)).coerceAtMost(60_000L))
    }

    /** The newest state per slot, handed from the main thread to the relay thread. */
    private val pending = arrayOfNulls<Snapshot>(4)
    private val pendingSet = BooleanArray(4)
    private var flushPosted = false

    /**
     * Called on the main thread with every change. Sent at once on the relay thread.
     *
     * Only the newest state per slot is kept and sent. Each call used to carry its own snapshot
     * to the front of the relay queue, and front-of-queue posts run newest first: when a burst
     * queued up (a release right after the last move), the older "still moving" state ran last,
     * became the state resent every half second, and the stick kept moving after release.
     */
    fun update(s: Snapshot) {
        val post = synchronized(pending) {
            pending[s.slot] = s
            pendingSet[s.slot] = true
            !flushPosted.also { flushPosted = true }
        }
        if (post) handler.postAtFrontOfQueue(flushPending)
    }

    private val flushPending = Runnable {
        synchronized(pending) { flushPosted = false }
        val now = SystemClock.uptimeMillis()
        for (slot in 0..3) {
            val s = synchronized(pending) {
                if (!pendingSet[slot]) null else { pendingSet[slot] = false; pending[slot] }
            } ?: continue
            val gone = s.flags and FLAG_GONE != 0
            latest[slot] = if (gone) null else s
            leaving[slot] = if (gone) s else null
            changedAt[slot] = now
            subscriber?.let { send(s, it) }
        }
        // Only ever brings the next tick forward: moving it back with every change would keep
        // it from running at all while a stick moves.
        if (subscriber != null && tickAt - now > REPEAT_EVERY_MS) schedule(REPEAT_EVERY_MS)
    }

    private fun connectedMask(): Int {
        var m = 0
        for (i in 0..3) if (latest[i] != null) m = m or (1 shl i)
        return m
    }

    private fun send(s: Snapshot, to: SocketAddress) {
        packet(STATE)
        out.putInt(++seq)
        out.putLong(SystemClock.elapsedRealtimeNanos() / 1000)
        out.put(s.slot.toByte())
        out.put(connectedMask().toByte())
        out.put(s.flags.toByte())
        out.put(0)
        out.putShort(s.buttons.toShort())
        out.put(s.lt.toByte())
        out.put(s.rt.toByte())
        out.putShort(s.lx.toShort()); out.putShort(s.ly.toShort())
        out.putShort(s.rx.toShort()); out.putShort(s.ry.toShort())
        flush(to)
    }

    private fun packet(type: Int) {
        out.clear()
        out.put('K'.code.toByte()); out.put('L'.code.toByte()); out.put(VERSION.toByte()); out.put(type.toByte())
    }

    private fun flush(to: SocketAddress) {
        try {
            datagram.socketAddress = to
            datagram.setData(out.array(), 0, out.position())
            socket.send(datagram)
            sent++
        } catch (e: Exception) {
            // With the network down every packet fails, hundreds a second. One line every few
            // seconds says it without pushing everything else out of the log.
            sendFailures++
            val now = SystemClock.uptimeMillis()
            if (failureLogged == 0L || now - failureLogged > 5000) {
                LogBook.add("net", "sending failed ($sendFailures so far): ${e.message}")
                failureLogged = now
            }
        }
    }

    // The clock. It runs only while an Apple TV is listening.

    private fun schedule(delay: Long) {
        tickAt = SystemClock.uptimeMillis() + delay
        handler.removeCallbacks(tick)
        handler.postDelayed(tick, delay)
    }

    /**
     * Anything that changed in the last 150 ms goes out again every 20 ms, so one lost packet
     * costs at most 20 ms. Twice a second everything goes out, so the Apple TV knows we're here.
     * With nothing changing, the clock sleeps until the next of those is due.
     */
    private val tick = object : Runnable {
        override fun run() {
            val to = subscriber ?: return
            val now = SystemClock.uptimeMillis()
            if (now - lastHeard > SUBSCRIBER_TIMEOUT_MS) {
                LogBook.add("net", "${subscriberName ?: "Apple TV"} went quiet, waiting for it")
                release()
                return
            }
            val full = now - lastFull >= FULL_EVERY_MS
            if (full) lastFull = now
            var repeating = false
            for (i in 0..3) {
                val fresh = now - changedAt[i] < REPEAT_FOR_MS
                if (!fresh) leaving[i] = null
                val s = latest[i] ?: leaving[i] ?: continue
                if (fresh) repeating = true
                if (full || fresh) send(s, to)
            }
            if (now - lastPing >= PING_EVERY_MS) { lastPing = now; ping(to) }
            if (now - lastPublish >= PUBLISH_EVERY_MS) publish()
            val next = minOf(lastFull + FULL_EVERY_MS, lastPing + PING_EVERY_MS) - now
            schedule(if (repeating) REPEAT_EVERY_MS else next.coerceIn(REPEAT_EVERY_MS, FULL_EVERY_MS))
        }
    }

    /** No Apple TV is listening any more. Nothing it started may keep going. */
    private fun release() {
        subscriber = null
        subscriberName = null
        replaced.clear()
        handler.removeCallbacks(tick)
        runCatching { wifiLock?.release() }
        for (slot in 0..3) onRumble?.invoke(slot, 0, 0, 0)
        perSecond = 0
        publish()
    }

    private fun ping(to: SocketAddress) {
        val now = SystemClock.elapsedRealtimeNanos()
        // A ping unanswered for 3 s is lost.
        val waiting = pings.values.iterator()
        while (waiting.hasNext()) if (now - waiting.next() > 3_000_000_000L) { waiting.remove(); lostPings++ }
        val id = ++pingId
        pings[id] = now
        packet(PING)
        out.putInt(id)
        out.putLong(now / 1000)
        flush(to)
    }

    private fun publish() {
        val now = SystemClock.uptimeMillis()
        lastPublish = now
        if (subscriber != null && now - rateFrom >= 1000) {
            perSecond = ((sent - rateSent) * 1000 / (now - rateFrom)).toInt()
            rateFrom = now; rateSent = sent
        }
        val s = Stats(
            subscriber != null, subscriberName, rtt.lastOrNull(), rtt.minOrNull(), rtt.maxOrNull(),
            sent, perSecond, stats.port, lostPings, announced,
        )
        if (s != stats) {
            stats = s
            onStats?.invoke(s)
        }
    }

    fun stats() = stats

    private fun receive() {
        val buf = ByteArray(512)
        val p = DatagramPacket(buf, buf.size)
        while (!socket.isClosed) {
            try {
                p.length = buf.size
                socket.receive(p)
            } catch (e: Exception) {
                if (socket.isClosed) return
                // A socket that keeps failing must not spin a core.
                SystemClock.sleep(50)
                continue
            }
            val n = p.length
            if (n < 4 || buf[0] != 'K'.code.toByte() || buf[1] != 'L'.code.toByte() || buf[2].toInt() != VERSION) continue
            val type = buf[3].toInt()
            val from = p.socketAddress
            val arrived = SystemClock.elapsedRealtimeNanos()
            val body = buf.copyOfRange(4, n)
            // In the order they came. At the front of the queue, a rumble and the stop right
            // behind it could swap places and leave the motors running.
            handler.post { handle(type, body, from, arrived) }
        }
    }

    private fun handle(type: Int, body: ByteArray, from: SocketAddress, arrived: Long) {
        val b = ByteBuffer.wrap(body).order(ByteOrder.LITTLE_ENDIAN)
        if (from == subscriber) lastHeard = SystemClock.uptimeMillis()
        when (type) {
            HELLO -> {
                val id = if (b.remaining() >= 4) b.int else 0
                val name = if (b.remaining() >= 2) {
                    val n = b.short.toInt() and 0xffff
                    if (n > 0 && b.remaining() >= n) String(ByteArray(n).also { b.get(it) }) else null
                } else null
                hello(id, name?.filterNot { it.isISOControl() }?.trim()?.take(40)?.ifEmpty { null }, from)
            }
            // Only for the Apple TV in use: an answer would tell a replaced one it still has the box.
            PING -> if (from == subscriber) {
                // Echo the body as is.
                packet(PONG)
                out.put(body, 0, minOf(body.size, 32))
                flush(from)
            }
            PONG -> {
                if (b.remaining() < 4) return
                val id = b.int
                val at = pings.remove(id) ?: return
                val ms = (arrived - at) / 1e6
                rtt.addLast(ms)
                if (rtt.size > 30) rtt.removeFirst()
                if (id % 10 == 0) {
                    LogBook.add("net", "round trip %.2f ms (last 30: min %.2f, max %.2f, avg %.2f), lost pings %d, sent %d/s".plain(
                        ms, rtt.min(), rtt.max(), rtt.average(), lostPings, perSecond,
                    ))
                }
            }
            BYE -> if (from == subscriber) {
                LogBook.add("net", "${subscriberName ?: "Apple TV"} said goodbye")
                release()
            }
            RUMBLE -> if (from == subscriber && b.remaining() >= 6) {
                val slot = b.get().toInt() and 0xff
                val low = b.get().toInt() and 0xff
                val high = b.get().toInt() and 0xff
                b.get()
                val ms = b.short.toInt() and 0xffff
                if (slot in 0..3) onRumble?.invoke(slot, low, high, ms)
            }
            else -> LogBook.add("net", "unknown packet type $type")
        }
    }

    private fun hello(id: Int, name: String?, from: SocketAddress) {
        val current = subscriber
        val takesOver = current != null && id != session
        // Every Apple TV says HELLO once a second for as long as it is on. The one that was
        // taken over from only gets the box back once the new one is done with it, or the two
        // would swap it back and forth every second.
        if (takesOver && id in replaced) return
        if (takesOver) {
            replaced.add(session)
            // The old one lets every controller go at once instead of waiting for silence.
            packet(BYE); flush(current!!)
            for (slot in 0..3) onRumble?.invoke(slot, 0, 0, 0)
        }
        val now = SystemClock.uptimeMillis()
        val fresh = current == null || from != current || id != session
        if (fresh) {
            LogBook.add("net", "HELLO from ${name ?: "an Apple TV"}" + if (takesOver) ", taking over from ${subscriberName ?: "another one"}" else "")
            rtt.clear(); pings.clear(); lostPings = 0
            rateFrom = now; rateSent = sent; perSecond = 0
            lastPing = 0L
        }
        if (current == null) runCatching { wifiLock?.acquire() }
        subscriber = from
        subscriberName = name
        session = id
        lastHeard = now
        packet(INFO)
        out.putInt(id)
        out.put(connectedMask().toByte())
        out.putShort(LogServer.PORT.toShort())
        text(Build.MODEL)
        text(BuildConfig.VERSION_NAME)
        flush(from)
        // Bring the Apple TV up to date at once.
        for (i in 0..3) latest[i]?.let { send(it, from) }
        if (fresh) {
            lastFull = now
            publish()
            schedule(REPEAT_EVERY_MS)
        }
    }

    private fun text(s: String) {
        val bytes = short(s, MODEL_BYTES).toByteArray()
        out.putShort(bytes.size.toShort())
        out.put(bytes)
    }
}
