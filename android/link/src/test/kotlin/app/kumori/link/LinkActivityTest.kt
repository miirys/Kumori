package app.kumori.link

import android.os.Looper
import app.kumori.link.ui.LinkScreen
import app.kumori.link.usb.PadState
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.shadows.ShadowChoreographer
import java.lang.ref.WeakReference
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.net.SocketTimeoutException
import java.net.URL
import java.time.Duration

@RunWith(RobolectricTestRunner::class)
class LinkActivityTest {
    @Before fun frames() { ShadowChoreographer.setPaused(true); ShadowChoreographer.setFrameDelay(Duration.ofMillis(16)) }

    private fun open() = Robolectric.buildActivity(LinkActivity::class.java).setup()
    private fun screen(a: LinkActivity) = (a.findViewById<android.view.ViewGroup>(android.R.id.content)).getChildAt(0)

    private fun answers(): Boolean = DatagramSocket().use { s ->
        s.soTimeout = 500
        val hello = byteArrayOf('K'.code.toByte(), 'L'.code.toByte(), 1, 1, 9, 0, 0, 0)
        s.send(DatagramPacket(hello, hello.size, InetAddress.getLoopbackAddress(), Link.relay.port))
        try { s.receive(DatagramPacket(ByteArray(512), 512)); true } catch (e: SocketTimeoutException) { false }
    }

    @Test fun `opened again before the old screen is cleared away, it keeps working`() {
        val old = open(); val new = open()
        old.pause().stop(); old.get().finish(); old.destroy()
        assertTrue(answers())
        new.get().finish(); new.pause().stop().destroy()
        Thread.sleep(200)
        assertFalse(runCatching { answers() }.getOrDefault(false))
    }

    @Test fun `the log page answers and gives no addresses away`() {
        val a = open()
        assertTrue(answers())
        shadowOf(Looper.getMainLooper()).idle()
        Thread.sleep(200)
        val log = URL("http://127.0.0.1:${LogServer.PORT}/log.txt").readText()
        assertTrue(log.startsWith("Kumori Link ${BuildConfig.VERSION_NAME}"))
        assertFalse(log, Regex("""\b\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}\b""").containsMatchIn(log))
        assertTrue(URL("http://127.0.0.1:${LogServer.PORT}/").readText().contains("Kumori Link log"))
        a.get().finish(); a.pause().stop().destroy(); Thread.sleep(200)
    }

    @Test fun `a change of text size builds the screen again without starting over`() {
        val a = open()
        val before = screen(a.get())
        assertTrue(before is LinkScreen)
        val relay = Link.relay
        RuntimeEnvironment.setFontScale(1.3f)
        a.configurationChange()
        assertFalse(screen(a.get()) === before)
        assertEquals(relay, Link.relay)
        a.get().finish(); a.pause().stop().destroy(); Thread.sleep(200)
    }

    private fun field(a: LinkActivity, name: String): Any? =
        LinkActivity::class.java.getDeclaredField(name).apply { isAccessible = true }.get(a)

    @Test fun `a resting stick is corrected, and then nothing keeps looking at it`() {
        val a = open()
        val main = shadowOf(Looper.getMainLooper())
        val pads = field(a.get(), "pads") as Pads
        pads.usb("test", "Test pad", PadState(lx = 0.12f))
        val pad = pads.all.values.single()
        assertTrue("sent as pushed at first", pad.sentLx > 0f)
        assertEquals(true, field(a.get(), "checking"))
        // In steps: one long wait moves the clock first and only then runs what was due.
        repeat(24) { main.idleFor(Duration.ofMillis(125)) }
        assertEquals(0f, pad.sentLx)
        assertEquals(false, field(a.get(), "checking"))
        // The next touch starts it again.
        pads.usb("test", "Test pad", PadState(lx = 0.14f))
        assertEquals(true, field(a.get(), "checking"))
        a.get().finish(); a.pause().stop().destroy(); Thread.sleep(200)
    }

    private fun threads() = Thread.getAllStackTraces().keys.map { it.name }.filter { it in setOf("relay", "relay-rx", "rumble", "web", "web-accept") }

    @Test fun `opening and closing it again and again leaves no screen, thread or port behind`() {
        val screens = (1..5).map {
            val a = open()
            (field(a.get(), "pads") as Pads).usb("test", "Test pad", PadState(lx = 0.5f))
            shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(1))
            a.get().finish(); a.pause().stop().destroy()
            WeakReference(a.get())
        }
        Thread.sleep(500)
        assertEquals(emptyList<String>(), threads())
        // Robolectric itself remembers the last one, so that one doesn't count.
        for (i in 1..20) { System.gc(); if (screens.dropLast(1).all { it.get() == null }) break; Thread.sleep(50) }
        assertEquals(0, screens.dropLast(1).count { it.get() != null })
    }
}
