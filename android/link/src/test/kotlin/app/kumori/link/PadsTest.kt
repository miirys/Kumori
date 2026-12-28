package app.kumori.link

import android.view.KeyEvent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.hypot

class PadsTest {
    private fun pad() = Pad(1, "Test", 0, 0, 0, positional = false, sticksOnRx = false)

    @Test fun `a trigger button alone is a full pull`() {
        val p = pad()
        p.l2Key = true
        assertEquals(255, p.ltByte())
        assertEquals(0, p.rtByte())
    }

    @Test fun `a light pull stays light on a pad that also sends a trigger button`() {
        val p = pad()
        p.l2Key = true; p.lt = 0.1f; p.analogLt = true
        assertEquals(26, p.ltByte())
        p.lt = 0f
        assertEquals(0, p.ltByte())
    }

    @Test fun `Back is B, unless the pad has its own B and no View`() {
        val pads = Pads({}, {})
        assertEquals(Btn.B, pads.bit(KeyEvent.KEYCODE_BACK, backIsView = false))
        assertEquals(Btn.BACK, pads.bit(KeyEvent.KEYCODE_BACK, backIsView = true))
        assertEquals(Btn.B, pads.bit(KeyEvent.KEYCODE_BUTTON_B, backIsView = true))
    }

    @Test fun `letting go leaves nothing held`() {
        val p = pad()
        p.keys = Btn.A; p.hat = Btn.UP; p.l2Key = true; p.rx = 1f; p.sentRx = 1f; p.rt = 1f
        p.letGo()
        assertTrue(p.resting)
    }

    @Test fun `a stick's resting offset is taken out and full reach is kept`() {
        val r = Pad.Rest()
        var t = 0L
        repeat(100) { t += 10; r.correct(0.12f, -0.05f, t) }
        r.correct(0.12f, -0.05f, t + 10)
        assertEquals(0f to 0f, r.x to r.y)
        for ((x, y) in listOf(1f to 0f, -1f to 0f, 0f to 1f, 0f to -1f)) {
            r.correct(x, y, t + 20)
            assertTrue("$x,$y only reached ${r.x},${r.y}", hypot(r.x, r.y) > 0.98f)
        }
    }

    @Test fun `a tilt beyond the learning range is never taken for rest`() {
        val r = Pad.Rest()
        var t = 0L
        repeat(500) { t += 10; r.correct(0.3f, 0f, t) }
        r.correct(0.3f, 0f, t)
        assertTrue(r.x > 0.2f)
    }

    @Test fun `sticks and triggers cover the whole range`() {
        val p = pad()
        assertEquals(32767, p.stick(1f, false))
        assertEquals(-32767, p.stick(1f, true))
        p.lt = 1f; assertEquals(255, p.ltByte())
    }
}
