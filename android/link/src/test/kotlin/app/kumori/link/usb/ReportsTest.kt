package app.kumori.link.usb

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test

private fun bytes(vararg v: Int) = ByteArray(v.size) { v[it].toByte() }

class ReportsTest {
    @Test fun `an Xbox 360 report`() {
        val b = bytes(0x00, 0x14, 0x11, 0x10, 0xFF, 0x80, 0xFF, 0x7F, 0x00, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
        val s = UsbPadDriver.xinput(b, b.size)!!
        assertEquals(Btn.UP or Btn.MENU or Btn.A, s.buttons)
        assertEquals(1f, s.lt); assertEquals(0.502f, s.rt, 0.001f)
        assertEquals(1f, s.lx)
        assertEquals("up is negative here", 1f, s.ly)
        assertNull(UsbPadDriver.xinput(b, 13))
    }

    @Test fun `an Xbox One report`() {
        val b = ByteArray(18); b[0] = 0x20; b[4] = 0x14; b[5] = 0x01; b[6] = 0xFF.toByte(); b[7] = 0x03
        val s = UsbPadDriver.gip(b, b.size)!!
        assertEquals(Btn.MENU or Btn.A or Btn.UP, s.buttons)
        assertEquals(1f, s.lt)
        assertNull(UsbPadDriver.gip(b, 17))
    }

    /** Sixteen buttons, a hat, then X, Y, Z and Rz, one byte each. */
    private val pad = bytes(
        0x05, 0x01, 0x09, 0x05, 0xA1, 0x01,
        0x05, 0x09, 0x19, 0x01, 0x29, 0x10, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x10, 0x81, 0x02,
        0x05, 0x01, 0x09, 0x39, 0x15, 0x00, 0x25, 0x07, 0x75, 0x04, 0x95, 0x01, 0x81, 0x42,
        0x75, 0x04, 0x95, 0x01, 0x81, 0x01,
        0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x04, 0x81, 0x02,
        0xC0,
    )

    @Test fun `a plain HID pad`() {
        val hid = HidGamepad.parse(pad, pad.size, is8BitDo = false)!!
        val s = hid.decode(bytes(0b0000_0001, 0b0000_0010, 0x02, 0xFF, 0x80, 0x00, 0x80), 7)!!
        assertEquals(Btn.A or Btn.MENU or Btn.RIGHT, s.buttons)
        assertEquals(1f, s.lx); assertEquals(-1f, s.rx)
        // 8 is a hat at rest.
        assertEquals(0, hid.decode(bytes(0, 0, 0x08, 0x80, 0x80, 0x80, 0x80), 7)!!.buttons)
        assertNotNull(hid.decode(bytes(0), 1))
    }

    /** A mouse's descriptor: three buttons, then X and Y. */
    private fun mouse(report: Int) = bytes(
        0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x85, report,
        0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02,
        0x75, 0x05, 0x95, 0x01, 0x81, 0x01,
        0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
        0xC0, 0xC0,
    )

    @Test fun `a mouse is no gamepad`() {
        assertNull(HidGamepad.parse(mouse(1), mouse(1).size, false))
    }

    @Test fun `a mouse beside the pad doesn't move its stick`() {
        val withId = pad.copyOfRange(0, 6) + bytes(0x85, 0x01) + pad.copyOfRange(6, pad.size)
        for (both in listOf(mouse(2) + withId, withId + mouse(2))) {
            val hid = HidGamepad.parse(both, both.size, true)!!
            assertEquals(1f, hid.decode(bytes(1, 0, 0, 0x08, 0xFF, 0x80, 0x80, 0x80), 8)!!.lx)
            assertNull(hid.decode(bytes(2, 0x07, 0x81, 0x7F), 4))
        }
    }

    @Test(timeout = 2000) fun `a descriptor claiming billions of fields is refused`() {
        val huge = bytes(0x05, 0x09, 0x19, 0x01, 0x29, 0x10, 0x75, 0x01, 0x97, 0xFF, 0xFF, 0xFF, 0x7F, 0x81, 0x02)
        assertNull(HidGamepad.parse(huge, huge.size, false))
        for (n in 0..pad.size) HidGamepad.parse(pad, n, false)
    }
}
