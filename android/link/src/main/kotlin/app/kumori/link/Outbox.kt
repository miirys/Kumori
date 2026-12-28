package app.kumori.link

import java.nio.ByteBuffer

/**
 * What goes to the Apple TV next, and when. No clock, thread or socket of its own: the caller
 * brings the time, in nanoseconds. Any thread may call it, and nothing here allocates.
 *
 * Every packet carries a controller's whole state, so the newest one is all that matters and
 * nothing ever waits behind an older one. What the newest state can't say is a button that went
 * down and up again in between, so each packet also lists the last few button changes.
 */
class Outbox(private var seq: Int) {
    companion object {
        const val SLOTS = 4
        /** Sticks and triggers go out at most this often. Buttons never wait. */
        const val PACE = 4_000_000L
        /** Everything goes out this often, changed or not. */
        const val FULL = 500_000_000L
        /** After a change, the same state again this long after it first went out. */
        private val AGAIN = longArrayOf(4_000_000, 10_000_000, 20_000_000, 40_000_000, 80_000_000, 150_000_000)
        /** How many earlier button states a packet lists, and how old one may be. */
        const val PAST = 8
        const val PAST_FOR = 250_000_000L
        /** The largest body [take] writes. */
        const val BODY = 32 + PAST * 4
        const val NEVER = Long.MAX_VALUE
    }

    private class Slot {
        /** Listed in the mask. */
        var here = false
        /** Left, and still being said. */
        var leaving = false
        var buttons = 0; var flags = 0; var pulls = 0; var left = 0; var right = 0
        /** Changed since it last went out. */
        var fresh = false
        var sentAt = 0L
        /** When the newest state first went out, and which of [AGAIN] is next. */
        var saidAt = 0L; var again = AGAIN.size
        /** Counts every change of [buttons], and how many of them have gone out on their own. */
        var edge = 0; var sentEdge = 0
        /** The buttons after each change and when it came, by its number. */
        val past = IntArray(PAST + 1); val pastAt = LongArray(PAST + 1)
    }

    private val slots = Array(SLOTS) { Slot() }
    private var fullAt = NEVER

    /**
     * The newest state of the controller in [slot]. The same one again is dropped. Says whether
     * to look at [due] again: false when nothing changed, or an older state still waits its turn.
     */
    @Synchronized fun put(slot: Int, buttons: Int, lt: Int, rt: Int, lx: Int, ly: Int, rx: Int, ry: Int, flags: Int, now: Long): Boolean {
        val s = slots[slot]
        val gone = flags and Relay.FLAG_GONE != 0
        val pulls = lt or (rt shl 8)
        val left = (lx and 0xffff) or (ly shl 16)
        val right = (rx and 0xffff) or (ry shl 16)
        if (gone && !s.here) return false
        if (s.here && !gone && s.buttons == buttons && s.pulls == pulls && s.left == left && s.right == right && s.flags == flags) return false
        val waiting = s.fresh
        if (buttons != s.buttons) {
            s.edge++
            val i = s.edge % s.past.size
            s.past[i] = buttons; s.pastAt[i] = now
        }
        val pressed = s.edge != s.sentEdge || flags != s.flags || s.here == gone
        s.here = !gone; s.leaving = gone
        s.buttons = buttons; s.pulls = pulls; s.left = left; s.right = right; s.flags = flags
        s.fresh = true
        return pressed || !waiting
    }

    /** The bit mask of the controllers here. */
    @get:Synchronized val mask: Int get() {
        var m = 0
        for (i in 0 until SLOTS) if (slots[i].here) m = m or (1 shl i)
        return m
    }

    /** Every controller's state goes out now. */
    @Synchronized fun everything(now: Long) { fullAt = now }

    /** Somebody begins to listen. What was pressed until now is no news. */
    @Synchronized fun begin(now: Long) {
        for (s in slots) {
            s.sentEdge = s.edge
            s.pastAt.fill(now - PAST_FOR - 1)
            if (!s.here) { s.leaving = false; s.fresh = false; s.again = AGAIN.size }
        }
        fullAt = now
    }

    /** When [take] will have something to give. */
    @Synchronized fun due(): Long {
        var at = fullAt
        for (s in slots) at = minOf(at, due(s))
        return at
    }

    private fun due(s: Slot): Long = when {
        s.fresh -> if (s.edge != s.sentEdge || s.leaving) s.sentAt else s.sentAt + PACE
        s.again < AGAIN.size -> s.saidAt + AGAIN[s.again]
        else -> NEVER
    }

    /**
     * Writes the next STATE body that is due into [out] and says so, or says there is none.
     * [clock] is the time the packet carries, in microseconds.
     */
    @Synchronized fun take(now: Long, clock: Long, out: ByteBuffer): Boolean {
        for (i in 0 until SLOTS) {
            val s = slots[i]
            // Changes that came faster than they could be sent each get a packet of their own,
            // for an Apple TV that doesn't read the list. The oldest first.
            if (s.edge - s.sentEdge > 1 && (s.here || s.leaving)) {
                s.sentEdge = maxOf(s.sentEdge + 1, s.edge - PAST)
                if (s.sentEdge != s.edge) { write(i, s, s.sentEdge, now, clock, out); return true }
            }
            if (s.fresh && now >= due(s)) {
                s.fresh = false; s.sentEdge = s.edge
                s.saidAt = now; s.again = 0
                write(i, s, s.edge, now, clock, out)
                return true
            }
            if (!s.fresh && s.again < AGAIN.size && now - s.saidAt >= AGAIN[s.again]) {
                while (s.again < AGAIN.size && now - s.saidAt >= AGAIN[s.again]) s.again++
                write(i, s, s.edge, now, clock, out)
                if (s.again == AGAIN.size) s.leaving = false
                return true
            }
        }
        if (now < fullAt) return false
        // One packet each time round, so a full round is over once nobody is behind.
        for (i in 0 until SLOTS) {
            val s = slots[i]
            if (s.here && s.sentAt < fullAt) { write(i, s, s.edge, now, clock, out); return true }
        }
        fullAt = now + FULL
        return false
    }

    /** Writes [s] as it was after its button change number [edge]. */
    private fun write(slot: Int, s: Slot, edge: Int, now: Long, clock: Long, out: ByteBuffer) {
        s.sentAt = now
        val latest = edge == s.edge
        out.putInt(++seq)
        out.putLong(clock)
        out.put(slot.toByte())
        out.put(mask.toByte())
        out.put((if (latest) s.flags else 0).toByte())
        out.put(0)
        out.putShort((if (latest) s.buttons else s.past[edge % s.past.size]).toShort())
        out.putShort(s.pulls.toShort())
        out.putInt(s.left)
        out.putInt(s.right)
        // From 2.0 on: the number of the last button change, and the ones before it, newest first.
        out.putShort(edge.toShort())
        val count = out.position()
        out.put(0); out.put(0)
        var n = 0
        while (n < PAST - (s.edge - edge)) {
            val e = edge - n - 1
            if (e < 0) break
            // How long ago this state came to be over.
            val over = now - s.pastAt[(e + 1) % s.past.size]
            if (over > PAST_FOR) break
            out.putShort((if (e == 0) 0 else s.past[e % s.past.size]).toShort())
            out.putShort((over / 1_000_000).toShort())
            n++
        }
        out.put(count, n.toByte())
    }
}
