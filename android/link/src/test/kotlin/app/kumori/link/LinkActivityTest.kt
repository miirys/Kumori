package app.kumori.link

import android.os.Looper
import app.kumori.link.ui.LinkScreen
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
}
