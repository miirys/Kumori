package app.kumori.link

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.Random

/** What is sent and when, on a clock of the test's own, with an Apple TV that loses packets. */
class OutboxTest {
    private val ms = 1_000_000L
    private var now = 5_000 * ms
    private val box = Outbox(100).apply { begin(now) }
    private val out = ByteBuffer.allocate(Outbox.BODY).order(ByteOrder.LITTLE_ENDIAN)

    private class State(b: ByteBuffer, val at: Long) {
        val seq = b.getInt(0); val slot = b.get(12).toInt(); val mask = b.get(13).toInt(); val flags = b.get(14).toInt()
        val buttons = b.getShort(16).toInt() and 0xffff; val lx = b.getShort(20).toInt()
        val edge = b.getShort(28).toInt() and 0xffff
        /** The states before, newest first, and how long ago each was over. */
        val past = List(b.get(30).toInt()) { (b.getShort(32 + it * 4).toInt() and 0xffff) to (b.getShort(34 + it * 4).toInt() and 0xffff) }
    }

    private fun put(buttons: Int = 0, lx: Int = 0, slot: Int = 0, flags: Int = 0) = box.put(slot, buttons, 0, 0, lx, 0, 0, 0, flags, now)

    private fun sent(): List<State> {
        val all = ArrayList<State>()
        while (true) { out.clear(); if (!box.take(now, now / 1000, out)) return all; all += State(out, now); assertTrue("never ends", all.size < 50) }
    }

    /** Lets time go by, waking only when the box asks for it, as the relay does. */
    private fun run(until: Long): List<State> {
        val all = ArrayList(sent())
        while (box.due() <= until) { now = maxOf(now, box.due()); all += sent() }
        now = until
        return all
    }

    @Test fun `a change goes out at once and again after 4, 10, 20, 40, 80 and 150 ms`() {
        put(); run(now + 400 * ms)
        val at = now
        assertTrue(put(Btn.A))
        val all = run(now + 90 * ms).filter { it.buttons == Btn.A }
        assertEquals(listOf(0L, 4, 10, 20, 40, 80), all.map { (it.at - at) / ms })
        assertFalse("the same state again is no news", put(Btn.A))
    }

    @Test fun `a stick at a thousand reports a second goes out 250 times, always as it is now`() {
        put(); run(now + 400 * ms)
        val from = now; var count = 0; var oldest = 0L
        for (i in 1..1000) {
            now = from + i * ms
            put(lx = i)
            for (s in sent()) { count++; assertEquals("not the newest", i, s.lx) }
            oldest = maxOf(oldest, box.due() - now)
        }
        assertTrue("$count packets", count in 240..260)
        assertTrue("waits $oldest ns", oldest <= Outbox.PACE)
    }

    @Test fun `a button never waits for the stick's pace`() {
        put(); run(now + 400 * ms)
        put(lx = 1); assertEquals(1, sent().size)
        now += ms / 10
        put(lx = 2); assertEquals(0, sent().size)
        put(Btn.B, lx = 3)
        assertEquals(listOf(Btn.B to 3), sent().map { it.buttons to it.lx })
    }

    @Test fun `presses that came faster than they could be sent each go out, in order`() {
        put(); run(now + 400 * ms)
        put(Btn.A); put(0); put(Btn.B)
        val all = sent()
        assertEquals(listOf(Btn.A, 0, Btn.B), all.map { it.buttons })
        assertEquals(all.map { it.seq }.sorted(), all.map { it.seq })
        assertEquals(listOf(0, Btn.A, 0), all.last().past.map { it.first })
    }

    @Test fun `what was pressed before anybody listened is not told`() {
        put(Btn.A); put(0); put(Btn.B)
        box.begin(now)
        val all = sent()
        assertEquals(listOf(Btn.B), all.map { it.buttons })
        assertEquals(0, all[0].past.size)
    }

    @Test fun `a pad that left is told for 150 ms and then no more`() {
        put(Btn.A); put(slot = 2); run(now + 400 * ms)
        put(flags = Relay.FLAG_GONE)
        val all = run(now + 3000 * ms)
        assertEquals(7, all.count { it.slot == 0 })
        assertTrue(all.filter { it.slot == 0 }.all { it.flags == Relay.FLAG_GONE && it.buttons == 0 && it.mask == 0b100 })
        assertEquals("the other one twice a second", 6, all.count { it.slot == 2 })
    }

    /**
     * Ten thousand taps over a network that loses one packet in five, some of them in a row. The
     * Apple TV here does what `LinkInput.swift` does. Prints how long a press took to arrive.
     */
    @Test fun `no tap is lost for good, and a lost one is made up for at the next packet`() {
        put(); run(now + 400 * ms)
        val luck = Random(1)
        var losing = false
        var edge = -1; var held = 0; var seen = 0; var plain = 0; var plainHeld = 0
        val late = ArrayList<Double>()
        var pressedAt = 0L; var waiting = false
        fun hear(s: State) {
            // One in five, in runs of two on average.
            losing = if (losing) luck.nextInt(2) == 0 else luck.nextInt(8) == 0
            if (losing) return
            if (s.buttons and Btn.A != 0 && plainHeld == 0) plain++
            plainHeld = s.buttons and Btn.A
            if (edge < 0) { edge = s.edge; return }
            val missed = (s.edge - edge) and 0xffff
            if (missed > 0x7fff) return
            var tapped = s.buttons and Btn.A != 0 && held == 0
            for (i in 0 until minOf(missed - 1, s.past.size)) if (s.past[i].first and Btn.A != 0 && held == 0) tapped = true
            if (tapped) { seen++; if (waiting) { late += (s.at - pressedAt) / 1e6; waiting = false } }
            edge = s.edge; held = s.buttons and Btn.A
        }
        val taps = 10_000
        repeat(taps) {
            now += (120 + luck.nextInt(80)) * ms
            put(Btn.A); pressedAt = now; waiting = true
            run(now + (3 + luck.nextInt(12)) * ms).forEach(::hear)
            put(0)
            run(now + 170 * ms).forEach(::hear)
        }
        late.sort()
        println("taps %d, heard %d, without the list %d. A press arrives after %.1f ms at worst in 95 of 100, %.1f in 99, %.1f in all".plain(taps, seen, plain, late[late.size * 95 / 100], late[late.size * 99 / 100], late.last()))
        assertTrue("$seen of $taps", seen >= taps * 0.995)
        assertTrue(plain < seen)
        assertTrue(late[late.size * 99 / 100] <= 41)
    }

    @Test fun `a report leaves nothing for the garbage collector`() {
        // The JVM's own count, by name: Android's libraries, which this compiles against, don't have it.
        val bean = Class.forName("java.lang.management.ManagementFactory").getMethod("getThreadMXBean").invoke(null)
        val count = Class.forName("com.sun.management.ThreadMXBean").getMethod("getThreadAllocatedBytes", Long::class.java)
        fun allocated() = count.invoke(bean, Thread.currentThread().id) as Long
        fun work(n: Int) { for (i in 0 until n) { now += ms; put(i / 7 and 0xf, lx = i and 0x7fff); while (true) { out.clear(); if (!box.take(now, now, out)) break } } }
        work(50_000)
        val before = allocated()
        work(100_000)
        val each = (allocated() - before) / 100_000.0
        assertTrue("$each bytes a report", each < 1)
    }
}
