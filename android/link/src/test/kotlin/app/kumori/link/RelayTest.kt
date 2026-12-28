package app.kumori.link

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.shadows.ShadowBuild
import org.robolectric.shadows.ShadowSystemClock
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.net.SocketTimeoutException
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.time.Duration
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import kotlin.concurrent.thread

/** The relay over real sockets, with an Apple TV made here on the other end. The clock is the test's. */
@RunWith(RobolectricTestRunner::class)
class RelayTest {
    private class Tv(private val box: Int, private val session: Int) {
        val socket = DatagramSocket(0).apply { soTimeout = 1000 }

        fun send(type: Int, body: ByteArray = ByteArray(0)) {
            val d = byteArrayOf('K'.code.toByte(), 'L'.code.toByte(), 1, type.toByte()) + body
            socket.send(DatagramPacket(d, d.size, InetAddress.getLoopbackAddress(), box))
        }

        fun hello() = send(Relay.HELLO, ByteBuffer.allocate(4 + 2 + 5).order(ByteOrder.LITTLE_ENDIAN).putInt(session).putShort(5).put("Attic".toByteArray()).array())
        fun rumble(slot: Int, low: Int, high: Int, ms: Int) =
            send(Relay.RUMBLE, ByteBuffer.allocate(6).order(ByteOrder.LITTLE_ENDIAN).put(slot.toByte()).put(low.toByte()).put(high.toByte()).put(0).putShort(ms.toShort()).array())

        /** The next packet of this type, or null when none comes. */
        fun next(type: Int, wait: Int = 1000): ByteBuffer? {
            socket.soTimeout = wait
            val p = DatagramPacket(ByteArray(512), 512)
            while (true) {
                try { socket.receive(p) } catch (e: SocketTimeoutException) { return null }
                if (p.data[3].toInt() == type) return ByteBuffer.wrap(p.data.copyOfRange(4, p.length)).order(ByteOrder.LITTLE_ENDIAN)
            }
        }

        fun drain() { while (next(-1, 60) != null) Unit }
    }

    private lateinit var relay: Relay
    private val tvs = ArrayList<Tv>()

    @Before fun start() {
        ShadowBuild.setModel("A box whose maker gave it a model name far longer than any packet has room for, twice over")
        relay = Relay(RuntimeEnvironment.getApplication())
        relay.start("Test", port = 0)
    }

    @After fun stop() { relay.stop(); tvs.forEach { it.socket.close() } }

    private fun tv(session: Int) = Tv(relay.port, session).also { tvs += it }
    private fun pad(slot: Int, buttons: Int = 0, flags: Int = 0, lx: Int = 0) = relay.update(slot, buttons, 0, 0, lx, 0, 0, 0, flags)
    private fun pass(ms: Long) { Thread.sleep(30); ShadowSystemClock.advanceBy(Duration.ofMillis(ms)); Thread.sleep(30) }

    @Test fun `a long model name still gets an answer`() {
        val tv = tv(7)
        tv.hello()
        val info = tv.next(Relay.INFO)!!
        assertEquals(7, info.int)
        info.get(); info.short
        val model = ByteArray(info.short.toInt()).also { info.get(it) }
        assertTrue(String(model).startsWith("A box whose maker"))
        assertEquals(BuildConfig.VERSION_NAME, String(ByteArray(info.short.toInt()).also { info.get(it) }))
    }

    @Test fun `a name too long for Bonjour is cut between characters`() {
        val short = Relay.short("Kumori Link · " + "ü".repeat(60), 63)
        assertTrue(short.toByteArray().size in 62..63)
        assertTrue(short.endsWith("ü"))
        assertEquals("Kumori Link · Box", Relay.short("Kumori Link · Box", 63))
        assertEquals("a", Relay.short("a\uD83C\uDFAE", 4))
    }

    @Test fun `a relay started again counts on from where the last one was`() {
        val before = tv(1)
        pad(0); before.hello()
        val last = before.next(Relay.STATE)!!.int
        relay.stop(); pass(1000)
        relay = Relay(RuntimeEnvironment.getApplication()).also { it.start("Test", port = 0) }
        pad(0)
        val after = tv(1); after.hello()
        assertTrue(after.next(Relay.STATE)!!.int > last)
    }

    @Test fun `short and broken packets are ignored`() {
        val tv = tv(1)
        for (n in 0..8) for (type in 0..8) tv.send(type, ByteArray(n) { -1 })
        tv.drain()
        tv.hello()
        assertNotNull(tv.next(Relay.INFO))
    }

    @Test fun `every pad's newest state goes out, and the mask lists who is here`() {
        val tv = tv(1)
        pad(0, buttons = 1); pad(2, buttons = 4)
        tv.hello()
        val seen = HashMap<Int, Pair<Int, Int>>()
        repeat(2) {
            val s = tv.next(Relay.STATE)!!
            seen[s.get(12).toInt()] = s.get(13).toInt() to s.getShort(16).toInt()
        }
        assertEquals(mapOf(0 to (0b101 to 1), 2 to (0b101 to 4)), seen)
    }

    @Test fun `a pad that leaves is said more than once`() {
        val tv = tv(1)
        pad(0)
        tv.hello(); tv.drain()
        pad(0, flags = Relay.FLAG_GONE)
        assertEquals(Relay.FLAG_GONE, tv.next(Relay.STATE)!!.get(14).toInt())
        pass(5)
        val again = tv.next(Relay.STATE)!!
        assertEquals(Relay.FLAG_GONE, again.get(14).toInt())
        assertEquals(0, again.get(13).toInt())
        pass(200); tv.drain(); pass(500)
        assertNull("still talking about a pad that left", tv.next(Relay.STATE, 100))
    }

    @Test fun `a second Apple TV takes over and the first can't take it back`() {
        val first = tv(1); val second = tv(2)
        first.hello(); assertNotNull(first.next(Relay.INFO))
        second.hello(); assertNotNull(second.next(Relay.INFO))
        assertNotNull("the first isn't told", first.next(Relay.BYE))
        first.hello(); assertNull(first.next(Relay.INFO, 200))
        first.send(Relay.PING, ByteArray(12)); assertNull(first.next(Relay.PONG, 200))
        second.send(Relay.PING, ByteArray(12)); assertNotNull(second.next(Relay.PONG))
        // Once the second is done with it, the first gets it back.
        second.send(Relay.BYE); Thread.sleep(50)
        first.hello(); assertNotNull(first.next(Relay.INFO))
    }

    @Test fun `rumble arrives in order, only from the Apple TV in use, and stops with it`() {
        val got = LinkedBlockingQueue<List<Int>>()
        relay.onRumble = { slot, low, high, ms -> got += listOf(slot, low, high, ms) }
        val tv = tv(1); val stranger = tv(2)
        tv.hello(); assertNotNull(tv.next(Relay.INFO))
        stranger.rumble(0, 9, 9, 9)
        for (i in 1..50) tv.rumble(1, i, 200, 100)
        tv.rumble(1, 0, 0, 0)
        for (i in 1..50) assertEquals(listOf(1, i, 200, 100), got.poll(1, TimeUnit.SECONDS))
        assertEquals(listOf(1, 0, 0, 0), got.poll(1, TimeUnit.SECONDS))
        tv.send(Relay.BYE)
        assertEquals((0..3).map { listOf(it, 0, 0, 0) }, (0..3).map { got.poll(1, TimeUnit.SECONDS) })
    }

    @Test fun `it goes quiet when the Apple TV does, and says so`() {
        val said = LinkedBlockingQueue<Relay.Stats>()
        relay.onStats = { said += it }
        val tv = tv(1)
        pad(0)
        tv.hello(); assertNotNull(tv.next(Relay.INFO))
        assertEquals("Attic", generateSequence { said.poll(1, TimeUnit.SECONDS) }.first { it.connected }.subscriberName)
        repeat(12) { pass(500) }
        assertTrue(generateSequence { said.poll(1, TimeUnit.SECONDS) }.any { !it.connected })
        tv.drain(); repeat(4) { pass(500) }
        assertNull(tv.next(Relay.STATE, 100))
    }

    /** From the call that brings a report to the packet at the other end of a socket, on real clocks. */
    @Test fun `a press is at the Apple TV within a moment`() {
        val tv = tv(1)
        pad(0); tv.hello(); assertNotNull(tv.next(Relay.INFO)); pass(300); tv.drain()
        val took = ArrayList<Double>()
        for (i in 1..2000) {
            val from = System.nanoTime()
            pad(0, buttons = i and 0xfff)
            while (tv.next(Relay.STATE)!!.getShort(16).toInt() != i and 0xfff) Unit
            took += (System.nanoTime() - from) / 1e6
            if (i % 50 == 0) Thread.sleep(1)
        }
        took.sort()
        println("report to socket and back out: middle %.3f ms, 99 in 100 under %.3f ms".plain(took[1000], took[1980]))
        assertTrue("${took[1000]} ms", took[1000] < 2)
    }

    @Test fun `at rest it sends each pad twice a second and one ping a second`() {
        val tv = tv(1)
        pad(0)
        tv.hello(); assertNotNull(tv.next(Relay.INFO)); pass(200); tv.drain()
        val box = LinkedBlockingQueue<Int>()
        val reader = thread {
            val p = DatagramPacket(ByteArray(512), 512)
            runCatching { while (true) { tv.socket.soTimeout = 0; tv.socket.receive(p); box += p.data[3].toInt() } }
        }
        for (step in 1..200) {
            // HELLO once a second, which gets every pad's state again as well.
            if (step % 50 == 0) tv.hello()
            ShadowSystemClock.advanceBy(Duration.ofMillis(20)); Thread.sleep(4)
        }
        Thread.sleep(100); tv.socket.close(); reader.join()
        val pings = box.count { it == Relay.PING }; val states = box.count { it == Relay.STATE }
        assertTrue("$pings pings in 4 s", pings in 3..5)
        assertTrue("$states states in 4 s", states in 7..14)
    }
}
