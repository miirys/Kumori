package app.kumori.remotetest

import java.security.KeyPair
import java.security.SecureRandom
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit

/** Raw access to a Bluetooth adapter. Packets are Bluetooth HCI packets without the type byte. */
interface Adapter {
    fun command(packet: ByteArray)
    fun data(packet: ByteArray)
    fun close()
}

/** What pairing leaves behind, so the remote can come back without pairing again. */
data class Bond(val ltk: ByteArray, val ediv: Int, val rand: ByteArray, val irk: ByteArray, val identity: ByteArray) {
    fun save() = listOf(ltk, le16(ediv), rand, irk, identity).joinToString(",") { it.hex() }

    companion object {
        fun load(text: String?): Bond? = runCatching {
            val (ltk, ediv, rand, irk, identity) = text!!.split(",").map(::hex)
            require(ltk.size == 16 && ediv.size == 2 && rand.size == 8 && irk.size == 16 && identity.size == 7)
            Bond(ltk, ediv.u16(0), rand, irk, identity)
        }.getOrNull()
    }
}

/**
 * Just enough of a Bluetooth LE host to pair with one Siri Remote and read it. Android keeps
 * the remote's reports away from apps, so this talks to a USB adapter directly.
 *
 * Everything runs on the thread that calls [run]. The adapter hands over what it receives with
 * [event] and [acl] from its own thread.
 *
 * The remote's side of this (the wake-up byte, the report numbers and the sound format) comes
 * from azais-corentin/siri-remote and TINKPA/siri-remote-mic.
 */
class RemoteHost(
    private val adapter: Adapter,
    private val firmware: () -> Pair<ByteArray, ByteArray>,
    private var bond: Bond?,
    private val listener: Listener,
) {
    interface Listener {
        fun log(line: String)
        fun step(step: Step)
        fun bonded(bond: Bond?)
        fun button(name: String, down: Boolean)
        fun recording(started: Boolean, recording: Recording)
    }

    enum class Step { STARTING, PAIR, WAKE, FOUND, READY }

    private class Lost(message: String) : Exception(message)
    private class Packet(val event: Boolean, val bytes: ByteArray)
    private class Seen(val type: Int, val address: ByteArray, var rssi: Int, var apple: Boolean, var hid: Boolean, var at: Long)
    private class Report(val id: Int, val kind: Int, val value: Int, val properties: Int, val cccd: Int)

    private val random = SecureRandom()
    private val inbox = LinkedBlockingQueue<Packet>()
    @Volatile private var stopped = false

    private var own = ByteArray(7)
    private var connection = -1
    private var peer = ByteArray(7)
    private var mtu = 251
    private var credits = 1
    private var assembling = ByteArray(0)
    private var expected = 0

    private var commandReply: ByteArray? = null
    private var waitingFor = 0
    private var attReply: ByteArray? = null
    private val pairing = ArrayDeque<ByteArray>()
    private var encrypted: Int? = null
    private var connected: Int? = null
    private val seen = HashMap<String, Seen>()
    private var reports = emptyList<Report>()

    private var buttons = 0
    private var recording: Recording? = null
    private var heardAt = 0L
    private var pressedAt = 0L
    private var endAt = 0L
    private var askedForSound = false
    private var siriSeen = false
    private val shownRaw = HashMap<Int, Int>()

    fun event(packet: ByteArray) { inbox += Packet(true, packet) }
    fun acl(packet: ByteArray) { inbox += Packet(false, packet) }
    fun stop() { stopped = true }

    private fun log(line: String) = listener.log(line)
    private fun now() = System.nanoTime() / 1_000_000

    /** Runs until [stop]. Throws if the adapter itself doesn't work. */
    fun run() {
        listener.step(Step.STARTING)
        start()
        while (!stopped) {
            try {
                session()
            } catch (e: Lost) {
                log(e.message!!)
            }
            finishRecording()
            hangUp()
        }
        runCatching { command(0x0C03) }
    }

    // region Adapter

    private fun start() {
        // A stick can still hold replies from whoever used it before.
        runCatching { command(0x0C03, timeout = 1500) }
        command(0x0C03)
        var version = command(0x1001)
        log("Adapter: maker 0x%04x, Bluetooth version %d, revision 0x%04x, subversion 0x%04x"
            .format(version.u16(5), version.u8(1), version.u16(2), version.u16(7)))
        if (version.u16(5) == Realtek.MAKER) {
            if (version.u16(7) == Realtek.ROM && version.u16(2) == Realtek.REVISION) {
                val rom = command(Realtek.READ_ROM_VERSION).u8(1)
                val (file, config) = firmware()
                val pieces = Realtek.pieces(Realtek.image(file, config, rom))
                log("Loading the adapter's firmware (ROM version $rom, ${pieces.size} pieces)")
                pieces.forEach { command(Realtek.DOWNLOAD, it) }
                command(0x0C03, timeout = 5000)
                version = command(0x1001)
                log("Firmware loaded: revision 0x%04x, subversion 0x%04x".format(version.u16(2), version.u16(7)))
            } else {
                log("The adapter already has firmware, or is a Realtek model this app has none for")
            }
        }
        command(0x0C01, ByteArray(7) { -1 } + 0x3F)
        runCatching { command(0x0C6D, byteArrayOf(1, 0)) }
        command(0x2001, byteArrayOf(0x5F) + ByteArray(7))
        val buffers = command(0x2002)
        mtu = buffers.u16(1)
        credits = buffers.u8(3)
        if (mtu == 0 || credits == 0) command(0x1005).let { mtu = it.u16(1); credits = it.u16(4) }
        val address = command(0x1009).copyOfRange(1, 7)
        own = byteArrayOf(0) + address
        if (address.all { it == 0.toByte() } || address.all { it == (-1).toByte() }) {
            val made = bytes(6).also { it[5] = (it[5].toInt() or 0xC0).toByte() }
            command(0x2005, made)
            own = byteArrayOf(1) + made
        }
        log("Adapter ready: $credits packets of $mtu bytes")
    }

    /** Sends a command and returns the reply from its status byte on. */
    private fun command(op: Int, parameters: ByteArray = ByteArray(0), timeout: Long = 3000): ByteArray {
        commandReply = null
        waitingFor = op
        adapter.command(le16(op) + parameters.size.toByte() + parameters)
        if (!pump(timeout, connectionNeeded = false) { commandReply != null }) error("The adapter didn't answer command 0x%04x".format(op))
        val reply = commandReply!!
        if (reply.isNotEmpty() && reply[0] != 0.toByte()) error("The adapter refused command 0x%04x (code 0x%02x)".format(op, reply.u8(0)))
        return reply
    }

    /** Handles what arrives until [done] or the time is up. Returns whether it was done. */
    private fun pump(millis: Long, connectionNeeded: Boolean = true, done: () -> Boolean): Boolean {
        val until = now() + millis
        while (true) {
            if (done()) return true
            if (connectionNeeded && connection < 0) throw Lost("The remote disconnected")
            if (stopped && connectionNeeded) throw Lost("Stopped")
            val left = until - now()
            if (left <= 0) return false
            val packet = inbox.poll(minOf(left, 50), TimeUnit.MILLISECONDS)
            // A cut-off or odd packet must not end the test.
            if (packet != null) runCatching { if (packet.event) onEvent(packet.bytes) else onAcl(packet.bytes) }
                .onFailure { log("Couldn't read a packet: $it") }
        }
    }

    private fun onEvent(e: ByteArray) {
        when (e.u8(0)) {
            0x0E -> if (e.u16(3) == waitingFor) commandReply = e.copyOfRange(5, e.size)
            0x0F -> if (e.u16(4) == waitingFor) commandReply = byteArrayOf(e[2])
            0x05 -> if (e.u16(3) and 0xFFF == connection) {
                log("Link closed (reason 0x%02x)".format(e.u8(5)))
                connection = -1
            }
            0x08, 0x59 -> if (e.u16(3) and 0xFFF == connection) encrypted = e.u8(2)
            0x30 -> encrypted = e.u8(2)
            0x13 -> repeat(e.u8(2)) { credits += e.u16(5 + 4 * it) }
            0x3E -> when (e.u8(2)) {
                0x01 -> {
                    connected = e.u8(3)
                    if (e.u8(3) == 0) {
                        connection = e.u16(4) and 0xFFF
                        log("Link open, interval %.2f ms".format(e.u16(14) * 1.25))
                    }
                }
                0x02 -> onAdvertisement(e)
                0x03 -> log("Link interval now %.2f ms, may skip %d".format(e.u16(6) * 1.25, e.u16(8)))
            }
        }
    }

    // endregion
    // region Finding the remote

    private fun onAdvertisement(e: ByteArray) {
        var at = 4
        repeat(e.u8(3)) {
            val type = e.u8(at + 1)
            val address = e.copyOfRange(at + 2, at + 8)
            val length = e.u8(at + 8)
            val data = e.copyOfRange(at + 9, at + 9 + length)
            val rssi = e[at + 9 + length].toInt()
            at += 10 + length
            val entry = seen.getOrPut(address.hex()) { Seen(type, address, rssi, false, false, 0) }
            entry.rssi = rssi
            entry.at = now()
            var i = 0
            while (i + 1 < data.size && data.u8(i) > 0) {
                val end = i + 1 + data.u8(i)
                if (end > data.size) break
                when (data.u8(i + 1)) {
                    0x02, 0x03 -> for (u in i + 2 until end - 1 step 2) if (data.u16(u) == 0x1812) entry.hid = true
                    0xFF -> if (end - i >= 4 && data.u16(i + 2) == 0x004C) entry.apple = true
                }
                i = end
            }
        }
    }

    private fun scan(on: Boolean) {
        if (on) command(0x200B, byteArrayOf(1, 0x60, 0, 0x60, 0, own[0], 0))
        command(0x200C, byteArrayOf(if (on) 1 else 0, 0))
    }

    /** Looks for the remote until it turns up. */
    private fun find(): Seen {
        val known = bond
        listener.step(if (known == null) Step.PAIR else Step.WAKE)
        seen.clear()
        scan(true)
        var hinted = false
        var found: Seen? = null
        var firstAt = 0L
        while (found == null) {
            if (stopped) throw Lost("Stopped")
            pump(100, connectionNeeded = false) { false }
            val fresh = seen.values.filter { now() - it.at < 1500 }
            if (known != null) {
                found = fresh.firstOrNull { isKnown(known, it) }
                continue
            }
            val remotes = fresh.filter { it.apple && it.hid }
            val best = remotes.maxByOrNull { it.rssi }
            if (best == null) { firstAt = 0; continue }
            if (firstAt == 0L) firstAt = now()
            if (best.rssi >= -70) {
                if (now() - firstAt > 600) found = best
            } else if (!hinted) {
                hinted = true
                log("Found a remote, but its signal is weak (${best.rssi} dBm). Hold it closer to the adapter.")
            }
        }
        scan(false)
        log("Found the remote (${found.rssi} dBm)")
        listener.step(Step.FOUND)
        return found
    }

    private fun isKnown(bond: Bond, seen: Seen): Boolean {
        if (seen.address.contentEquals(bond.identity.copyOfRange(1, 7))) return true
        val address = seen.address.reversedArray()
        return seen.type and 1 == 1 && address.u8(0) shr 6 == 1 &&
            Smp.ah(bond.irk, address.copyOfRange(0, 3)).contentEquals(address.copyOfRange(3, 6))
    }

    private fun session() {
        val target = find()
        connected = null
        encrypted = null
        assembling = ByteArray(0)
        pairing.clear()
        attReply = null
        peer = byteArrayOf(target.type.toByte()) + target.address
        // 7.5 to 15 ms: at Linux's usual 30 ms and up the remote falls behind its own microphone.
        command(0x200D, le16(0x60) + le16(0x60) + 0 + peer + own[0] + le16(6) + le16(12) + le16(0) + le16(500) + le16(0) + le16(0))
        if (!pump(8000, connectionNeeded = false) { connected != null }) {
            runCatching { command(0x200E) }
            pump(1000, connectionNeeded = false) { connected != null }
        }
        if (connection < 0) throw Lost("Couldn't connect to the remote (code 0x%02x)".format(connected ?: 0))
        runCatching { command(0x2022, le16(connection) + le16(251) + le16(2120)) }

        val known = bond
        if (known == null) pair() else {
            encrypt(known.ltk, known.ediv, known.rand)
            if (!pump(8000) { encrypted != null }) throw Lost("The remote didn't answer")
            if (encrypted != 0) {
                if (encrypted == 0x06) {
                    log("The remote has forgotten this box, so it needs pairing again")
                    bond = null
                    listener.bonded(null)
                }
                throw Lost("Couldn't secure the link (code 0x%02x)".format(encrypted))
            }
        }
        setUp()
        listener.step(Step.READY)
        while (!stopped) {
            pump(50) { false }
            tick()
        }
    }

    private fun hangUp() {
        if (connection < 0) return
        runCatching {
            command(0x0406, le16(connection) + 0x13)
            pump(2000, connectionNeeded = false) { connection < 0 }
        }
        connection = -1
    }

    // endregion
    // region Data

    private fun send(channel: Int, payload: ByteArray) {
        val frame = le16(payload.size) + le16(channel) + payload
        for (start in frame.indices step mtu) {
            if (credits <= 0 && !pump(3000) { credits > 0 }) throw Lost("The adapter stopped sending")
            val piece = frame.copyOfRange(start, minOf(frame.size, start + mtu))
            credits--
            adapter.data(le16(connection or (if (start == 0) 0 else 0x1000)) + le16(piece.size) + piece)
        }
    }

    private fun onAcl(p: ByteArray) {
        if (p.u16(0) and 0xFFF != connection) return
        val piece = p.copyOfRange(4, p.size)
        if ((p.u16(0) shr 12) and 3 == 1) {
            if (assembling.isEmpty()) return
            assembling += piece
        } else {
            assembling = piece
        }
        if (assembling.size < 4) return
        expected = assembling.u16(0) + 4
        if (assembling.size < expected) return
        val channel = assembling.u16(2)
        val body = assembling.copyOfRange(4, expected)
        assembling = ByteArray(0)
        if (body.isEmpty()) return
        when (channel) {
            4 -> onAtt(body)
            5 -> onSignal(body)
            6 -> pairing += body
        }
    }

    private fun onSignal(b: ByteArray) {
        if (b.u8(0) != 0x12 || b.size < 12) return
        log("The remote asked for %.2f to %.2f ms, may skip %d".format(b.u16(4) * 1.25, b.u16(6) * 1.25, b.u16(8)))
        send(5, byteArrayOf(0x13, b[1], 2, 0, 0, 0))
        // Let it rest between presses, but keep the interval short enough for sound.
        updates += le16(connection) + le16(6) + le16(12) + le16(minOf(b.u16(8), 30)) + le16(500) + le16(0) + le16(0)
    }

    private val updates = ArrayDeque<ByteArray>()

    // endregion
    // region Pairing

    private fun bytes(n: Int) = ByteArray(n).also(random::nextBytes)

    private fun next(code: Int, timeout: Long = 15000): ByteArray {
        while (true) {
            if (!pump(timeout) { pairing.isNotEmpty() }) throw Lost("Pairing timed out. Hold Back and Volume Up again.")
            val p = pairing.removeFirst()
            if (p.u8(0) == code) return p
            if (p.u8(0) == 0x05) throw Lost("The remote refused to pair (code 0x%02x)".format(p.u8(1)))
            // 0x0B is the remote asking to pair, which is already happening.
            if (p.u8(0) != 0x0B) log("Unexpected pairing message 0x%02x".format(p.u8(0)))
        }
    }

    private fun encrypt(ltk: ByteArray, ediv: Int, rand: ByteArray) {
        encrypted = null
        command(0x2019, le16(connection) + rand + le16(ediv) + ltk)
    }

    private fun check(good: Boolean, reason: Int) {
        if (good) return
        send(6, byteArrayOf(0x05, reason.toByte()))
        throw Lost("Pairing went wrong (code 0x%02x). Hold Back and Volume Up again.".format(reason))
    }

    private fun pair() {
        log("Pairing")
        // No screen or keys, keep the bond, newer pairing if the remote has it, and swap the
        // keys that let each side recognise the other later.
        val request = byteArrayOf(0x01, 0x03, 0x00, 0x09, 16, 0x03, 0x03)
        send(6, request)
        val response = next(0x02)
        val secure = response.u8(3) and 0x08 != 0
        check(response.u8(4) >= 7, 0x06)
        log("Pairing the ${if (secure) "newer" else "older"} way (options %02x, key %d, keys %02x %02x)"
            .format(response.u8(3), response.u8(4), response.u8(5), response.u8(6)))

        val keySize = minOf(16, response.u8(4))
        var ltk = if (secure) pairSecure(request, response) else pairLegacy(request, response)
        for (i in keySize until 16) ltk[i] = 0
        encrypt(ltk, 0, ByteArray(8))
        if (!pump(10000) { encrypted != null } || encrypted != 0) throw Lost("Couldn't secure the link (code 0x%02x)".format(encrypted ?: 0))

        var ediv = 0
        var rand = ByteArray(8)
        var irk = ByteArray(16)
        var identity = peer
        val theirs = response.u8(6)
        if (!secure && theirs and 1 != 0) {
            ltk = next(0x06).copyOfRange(1, 17)
            next(0x07).let { ediv = it.u16(1); rand = it.copyOfRange(3, 11) }
        }
        if (theirs and 2 != 0) {
            irk = next(0x08).copyOfRange(1, 17).reversedArray()
            identity = next(0x09).copyOfRange(1, 8)
        }
        val ours = response.u8(5)
        if (!secure && ours and 1 != 0) {
            send(6, byteArrayOf(0x06) + bytes(16))
            send(6, byteArrayOf(0x07) + bytes(10))
        }
        if (ours and 2 != 0) {
            send(6, byteArrayOf(0x08) + bytes(16))
            send(6, byteArrayOf(0x09) + own)
        }
        bond = Bond(ltk, ediv, rand, irk, identity).also(listener::bonded)
        log("Paired")
    }

    private fun pairSecure(request: ByteArray, response: ByteArray): ByteArray {
        val keys: KeyPair = Smp.newKeys()
        val (ax, ay) = Smp.point(keys)
        send(6, byteArrayOf(0x0C) + ax.reversedArray() + ay.reversedArray())
        val theirs = next(0x0C)
        val bx = theirs.copyOfRange(1, 33).reversedArray()
        val by = theirs.copyOfRange(33, 65).reversedArray()
        check(!bx.contentEquals(ax), 0x0B)
        val secret = runCatching { Smp.secret(keys, bx, by) }.getOrNull()
        check(secret != null, 0x0B)
        val confirm = next(0x03).copyOfRange(1, 17).reversedArray()
        val na = bytes(16)
        send(6, byteArrayOf(0x04) + na.reversedArray())
        val nb = next(0x04).copyOfRange(1, 17).reversedArray()
        check(confirm.contentEquals(Smp.f4(bx, ax, nb, 0)), 0x04)
        val a = byteArrayOf(own[0]) + own.copyOfRange(1, 7).reversedArray()
        val b = byteArrayOf(peer[0]) + peer.copyOfRange(1, 7).reversedArray()
        val (mac, ltk) = Smp.f5(secret!!, na, nb, a, b)
        fun io(p: ByteArray) = byteArrayOf(p[3], p[2], p[1])
        send(6, byteArrayOf(0x0D) + Smp.f6(mac, na, nb, ByteArray(16), io(request), a, b).reversedArray())
        val proof = next(0x0D).copyOfRange(1, 17).reversedArray()
        check(proof.contentEquals(Smp.f6(mac, nb, na, ByteArray(16), io(response), b, a)), 0x0B)
        return ltk.reversedArray()
    }

    private fun pairLegacy(request: ByteArray, response: ByteArray): ByteArray {
        val tk = ByteArray(16)
        val mine = bytes(16)
        fun confirm(r: ByteArray) = Smp.c1(
            tk, r, request.reversedArray(), response.reversedArray(), own[0], peer[0],
            own.copyOfRange(1, 7).reversedArray(), peer.copyOfRange(1, 7).reversedArray(),
        )
        send(6, byteArrayOf(0x03) + confirm(mine).reversedArray())
        val theirConfirm = next(0x03).copyOfRange(1, 17).reversedArray()
        send(6, byteArrayOf(0x04) + mine.reversedArray())
        val theirs = next(0x04).copyOfRange(1, 17).reversedArray()
        check(theirConfirm.contentEquals(confirm(theirs)), 0x04)
        return Smp.s1(tk, theirs, mine).reversedArray()
    }

    // endregion
    // region Reading the remote

    private fun onAtt(b: ByteArray) {
        val code = b.u8(0)
        when {
            code == 0x1B && b.size >= 3 -> onReport(b.u16(1), b.copyOfRange(3, b.size))
            code == 0x1D && b.size >= 3 -> { onReport(b.u16(1), b.copyOfRange(3, b.size)); send(4, byteArrayOf(0x1E)) }
            // The remote can ask things too. There is nothing here for it to find.
            code == 0x02 -> send(4, byteArrayOf(0x03) + le16(517))
            code and 1 == 0 && code < 0x40 && code != 0x1E -> send(4, byteArrayOf(0x01, b[0]) + (if (b.size >= 3) b.copyOfRange(1, 3) else ByteArray(2)) + 0x0A)
            code and 1 == 1 -> attReply = b
        }
    }

    /** Sends a request and returns the answer, or null when the remote says no. */
    private fun ask(request: ByteArray): ByteArray? {
        attReply = null
        send(4, request)
        if (!pump(10000) { attReply != null }) throw Lost("The remote stopped answering")
        return attReply!!.takeIf { it.u8(0) != 0x01 }
    }

    private fun read(handle: Int) = ask(byteArrayOf(0x0A) + le16(handle))?.let { it.copyOfRange(1, it.size) }

    /** Walks a handle range with a request that answers in fixed-size entries. */
    private fun walk(from: Int, to: Int, request: (Int) -> ByteArray, entry: (ByteArray) -> Int) {
        var at = from
        while (at in 1..to) {
            val reply = ask(request(at)) ?: return
            val last = entry(reply)
            if (last < at) return
            at = last + 1
        }
    }

    private fun setUp() {
        ask(byteArrayOf(0x02) + le16(517))?.let { log("The remote's packet size is ${it.u16(1)}") }
        val services = ArrayList<Triple<Int, Int, Int>>()
        walk(1, 0xFFFF, { byteArrayOf(0x10) + le16(it) + le16(0xFFFF) + le16(0x2800) }) { r ->
            val size = r.u8(1)
            var last = 0
            for (i in 2..r.size - size step size) {
                last = r.u16(i + 2)
                if (size == 6) services += Triple(r.u16(i), last, r.u16(i + 4))
            }
            last
        }
        log("Services: " + services.joinToString { "%04x".format(it.third) })
        val found = ArrayList<Report>()
        for ((start, end, service) in services) {
            if (service != 0x1812 && service != 0x180A) continue
            val characteristics = ArrayList<Triple<Int, Int, Int>>()
            walk(start, end, { byteArrayOf(0x08) + le16(it) + le16(end) + le16(0x2803) }) { r ->
                val size = r.u8(1)
                var last = 0
                for (i in 2..r.size - size step size) {
                    last = r.u16(i)
                    if (size == 7) characteristics += Triple(r.u16(i + 3), r.u8(i + 2), r.u16(i + 5))
                }
                last
            }
            characteristics.forEachIndexed { i, (value, properties, uuid) ->
                // Model and firmware version, never the serial number.
                if (uuid == 0x2A24 || uuid == 0x2A26) read(value)?.let {
                    log((if (uuid == 0x2A24) "Model: " else "Remote firmware: ") + String(it, Charsets.UTF_8).trim('\u0000'))
                }
                if (uuid != 0x2A4D) return@forEachIndexed
                // The next characteristic's declaration sits one handle before its value.
                val last = characteristics.getOrNull(i + 1)?.let { it.first - 2 } ?: end
                var reference = 0
                var cccd = 0
                if (last > value) walk(value + 1, last, { byteArrayOf(0x04) + le16(it) + le16(last) }) { r ->
                    var h = 0
                    if (r.u8(1) == 1) for (j in 2..r.size - 4 step 4) {
                        h = r.u16(j)
                        if (r.u16(j + 2) == 0x2908) reference = h
                        if (r.u16(j + 2) == 0x2902) cccd = h
                    }
                    h
                }
                val id = if (reference > 0) read(reference) else null
                found += Report(id?.u8(0) ?: 0, id?.u8(1) ?: 0, value, properties, cccd)
            }
        }
        reports = found
        log("Reports: " + found.joinToString { "%02x/%d".format(it.id, it.kind) })
        if (found.isEmpty()) throw Lost("The remote shared no reports")

        found.filter { it.cccd > 0 && it.properties and 0x10 != 0 }.forEach {
            if (ask(byteArrayOf(0x12) + le16(it.cccd) + le16(1)) == null) log("Report %02x wouldn't switch on".format(it.id))
        }
        // The remote stays silent until it gets this byte. Which report it checks isn't known,
        // so every one that takes it gets it, as the Linux projects do.
        val woken = found.count { it.kind != 1 && write(it, 0xAF) }
        log("Wake-up sent to $woken reports")
        if (woken == 0) log("No report took the wake-up, so the remote may stay silent")
    }

    private fun write(report: Report, value: Int): Boolean = when {
        report.properties and 0x08 != 0 -> ask(byteArrayOf(0x12) + le16(report.value) + value.toByte()) != null
        report.properties and 0x04 != 0 -> { send(4, byteArrayOf(0x52) + le16(report.value) + value.toByte()); true }
        else -> false
    }

    private fun onReport(handle: Int, value: ByteArray) {
        val report = reports.firstOrNull { it.value == handle } ?: return
        // Touch arrives many times a second and isn't part of this test.
        val shown = shownRaw[report.id] ?: 0
        if (shown < 3) {
            shownRaw[report.id] = shown + 1
            log("Report %02x, %d bytes: %s".format(report.id, value.size, value.copyOf(minOf(8, value.size)).hex()))
        }
        when {
            report.id == SOUND -> onSound(value)
            report.id == BUTTONS && value.size == 2 -> onButtons(value.u16(0))
        }
    }

    private fun onButtons(mask: Int) {
        val changed = mask xor buttons
        buttons = mask
        for ((bit, name) in NAMES) if (changed and bit != 0) {
            val down = mask and bit != 0
            log("$name ${if (down) "down" else "up"}")
            listener.button(name, down)
        }
        if (changed and SIRI == 0) return
        siriSeen = true
        if (mask and SIRI != 0) {
            // A second tap ends a recording that a tap started.
            if (recording != null) { if (endAt == 0L) endAt = now() } else {
                pressedAt = now()
                askedForSound = false
            }
        } else if (recording != null && now() - pressedAt > 600) {
            endAt = now() + 300
        }
    }

    private fun onSound(value: ByteArray) {
        if (Recording.opus(value) == null) return
        heardAt = now()
        // The remote can go on sending for a minute after one press. Only the part asked for counts.
        if (recording == null) {
            // If the Siri button itself was never reported, any sound counts.
            if (pressedAt == 0L && siriSeen) return
            recording = Recording().also { listener.recording(true, it) }
            endAt = 0
        }
        recording!!.add(value)
    }

    private fun tick() {
        while (updates.isNotEmpty()) runCatching { command(0x2013, updates.removeFirst()) }
        val time = now()
        if (recording == null && pressedAt > 0 && !askedForSound && time - pressedAt > 400) {
            // Older remotes wait to be told to start.
            askedForSound = true
            val start = reports.firstOrNull { it.id == 0x98 && it.kind == 3 }
            log(if (start == null) "Siri is held, but no sound yet" else "No sound yet, asking the remote to start")
            if (start != null) write(start, 1)
        }
        val current = recording ?: return
        if (endAt in 1..time || time - heardAt > 800 || current.seconds >= 15) finishRecording()
    }

    private fun finishRecording() {
        val done = recording ?: return
        recording = null
        pressedAt = 0
        endAt = 0
        log("Recorded %.1f s: %d packets, %d lost, first byte %02x"
            .format(done.seconds, done.received, done.lost, done.packets.first().u8(0)))
        listener.recording(false, done)
    }

    // endregion

    companion object {
        const val SOUND = 0xFA
        const val BUTTONS = 0xFB
        const val SIRI = 0x0020
        val NAMES = listOf(
            0x0001 to "TV", 0x0002 to "Volume Up", 0x0004 to "Volume Down", 0x0008 to "Select",
            0x0010 to "Power", 0x0020 to "Siri", 0x0040 to "Back", 0x0080 to "Mute",
            0x0100 to "Play", 0x0200 to "Up", 0x0400 to "Right", 0x0800 to "Down", 0x1000 to "Left",
        )
    }
}
