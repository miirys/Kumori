package app.kumori.link.usb

import android.content.Context
import android.content.Intent
import android.hardware.usb.UsbConfiguration
import android.hardware.usb.UsbConstants
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbDeviceConnection
import android.hardware.usb.UsbEndpoint
import android.hardware.usb.UsbInterface
import android.hardware.usb.UsbManager
import android.os.Looper
import app.kumori.link.LogBook
import org.junit.After
import org.junit.Before
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.Implementation
import org.robolectric.annotation.Implements
import org.robolectric.shadows.ShadowUsbDeviceConnection
import java.lang.reflect.Proxy
import java.time.Duration
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit

/** The driver with a dongle laid out as a real one was in a log from an Android 11 box. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [30], shadows = [UsbPadDriverTest.Silent::class])
class UsbPadDriverTest {
    private val context: Context = RuntimeEnvironment.getApplication()
    private val usb = context.getSystemService(Context.USB_SERVICE) as UsbManager
    private var inFront = true
    private val states = LinkedBlockingQueue<PadState>()
    private val driver = UsbPadDriver(context, { _, _, s -> states += s.copy() }, {}, { inFront })

    private fun ep(address: Int) = UsbEndpoint::class.java.declaredConstructors.first { it.parameterCount == 4 }
        .apply { isAccessible = true }.newInstance(address, UsbConstants.USB_ENDPOINT_XFER_INT, 32, 4) as UsbEndpoint

    private fun intf(id: Int, c: Int, sub: Int, proto: Int, vararg eps: UsbEndpoint) = UsbInterface::class.java.declaredConstructors
        .first { it.parameterCount == 6 }.apply { isAccessible = true }.newInstance(id, 0, null, c, sub, proto)
        .let { it as UsbInterface }.also { i ->
            UsbInterface::class.java.getDeclaredMethod("setEndpoints", Array<android.os.Parcelable>::class.java)
                .apply { isAccessible = true }.invoke(i, arrayOf<android.os.Parcelable>(*eps))
        }

    /** 8BitDo Ultimate 2C Wireless: an Xbox 360 pad, a boot keyboard and a plain HID interface. */
    private fun dongle(): UsbDevice {
        val interfaces = arrayOf(
            intf(0, 0xFF, 0x5D, 1, ep(0x81), ep(0x01)),
            intf(1, 3, 1, 1, ep(0x82)),
            intf(2, 3, 0, 0, ep(0x83), ep(0x03)),
        )
        val config = UsbConfiguration::class.java.declaredConstructors.first { it.parameterCount == 4 }
            .apply { isAccessible = true }.newInstance(1, null, 0, 250) as UsbConfiguration
        config.javaClass.getDeclaredMethod("setInterfaces", Array<android.os.Parcelable>::class.java)
            .apply { isAccessible = true }.invoke(config, arrayOf<android.os.Parcelable>(*interfaces))
        val serial = Class.forName("android.hardware.usb.IUsbSerialReader")
        val noSerial = Proxy.newProxyInstance(serial.classLoader, arrayOf(serial)) { _, _, _ -> null }
        return UsbDevice::class.java.declaredConstructors.first { it.parameterCount == 16 }.apply { isAccessible = true }.newInstance(
            "/dev/bus/usb/003/005", 0x2DC8, 0x310A, 0xFF, 0xFF, 0xFF, "8BitDo", "8BitDo Ultimate 2C Wireless Controller", "1.0",
            arrayOf(config), noSerial, false, false, false, false, false,
        ) as UsbDevice
    }

    @Before fun fresh() { Silent.lit = false; before = LogBook.since(0).first }
    @After fun stop() = driver.stop()

    private var before = 0L
    private fun logged(text: String) = LogBook.since(before).second.any { text in it }
    private fun pass(ms: Long) = shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(ms))

    private fun plugIn(allowed: Boolean) {
        val dev = dongle()
        shadowOf(usb).addOrUpdateUsbDevice(dev, allowed)
        context.sendBroadcast(Intent(UsbManager.ACTION_USB_DEVICE_ATTACHED).putExtra(UsbManager.EXTRA_DEVICE, dev))
        pass(600)
    }

    @Test fun `the 8BitDo dongle is read, also when it says nothing until its light is set`() {
        shadowOf(usb).addOrUpdateUsbDevice(dongle(), true)
        driver.start()
        assertEquals(Btn.A, states.poll(3, TimeUnit.SECONDS)?.buttons)
    }

    @Test fun `a pad plugged in later is asked for when the system doesn't ask`() {
        driver.start(); plugIn(allowed = false)
        assertTrue(logged("to the system's prompt"))
        assertFalse(logged("asking for permission"))
        pass(2500)
        assertTrue(logged("asking for permission"))
    }

    @Test fun `it doesn't ask over the system's own prompt`() {
        driver.start(); plugIn(allowed = false)
        inFront = false; pass(2500)
        assertFalse(logged("asking for permission"))
    }

    /** A pad that answers nothing until the host has set its light. */
    @Implements(UsbDeviceConnection::class)
    class Silent : ShadowUsbDeviceConnection() {
        companion object { @Volatile var lit = false }

        @Implementation override fun controlTransfer(type: Int, request: Int, value: Int, index: Int, buffer: ByteArray?, length: Int, timeout: Int) = length

        @Implementation override fun bulkTransfer(ep: UsbEndpoint, buffer: ByteArray, length: Int, timeout: Int): Int {
            if (ep.direction == UsbConstants.USB_DIR_OUT) { if (length == 3 && buffer[0].toInt() == 1) lit = true; return length }
            if (!lit) { Thread.sleep(120); return -1 }
            Thread.sleep(5)
            byteArrayOf(0, 0x14, 0, 0x10).copyInto(buffer)
            buffer.fill(0, 4, 20)
            return 20
        }
    }
}
