package app.kumori.link

import android.app.Activity
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Rect
import android.os.Looper
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import app.kumori.link.ui.Label
import app.kumori.link.ui.LinkScreen
import app.kumori.link.ui.Look
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowChoreographer
import java.io.File
import java.time.Duration
import java.util.Locale

/**
 * The screen, frame by frame on the test's clock. With `-Dlink.shots=<folder>` it also saves a
 * picture of every state, to look at.
 */
@RunWith(RobolectricTestRunner::class)
class LinkScreenTest {
    private val activity = Robolectric.buildActivity(Activity::class.java)
    /** Frames come every 16 ms of the test's clock. Otherwise they come at once, without end. */
    @Before fun frames() { ShadowChoreographer.setPaused(true); ShadowChoreographer.setFrameDelay(Duration.ofMillis(16)) }

    private val screen by lazy {
        Look.load(activity.get())
        LinkScreen(LinkScreen.fit(activity.get())).also {
            activity.create().get().setContentView(it)
            activity.start().resume().visible()
            pass(100)
        }
    }

    private fun pass(ms: Long) = repeat((ms / 16 + 1).toInt()) { shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(16)) }
    private fun pad(slot: Int, name: String, vendor: Int = 0, usb: Boolean = false) =
        Pad(slot + 1, name, slot, vendor, 0, positional = false, sticksOnRx = false, usb = usb)

    private fun texts(v: View = screen): List<String> = when {
        v.visibility != View.VISIBLE || v.alpha == 0f -> emptyList()
        v is TextView -> listOf(v.text.toString())
        v is ViewGroup -> (0 until v.childCount).flatMap { texts(v.getChildAt(it)) }
        else -> emptyList()
    }
    private fun title() = texts()[0]
    private fun live(ms: Double = 2.4) = Relay.Stats(connected = true, subscriberName = "Apple TV", rttMs = ms)

    private fun draw(): Bitmap = Bitmap.createBitmap(screen.width, screen.height, Bitmap.Config.ARGB_8888).also { screen.draw(Canvas(it)) }

    private fun shot(name: String) {
        val folder = System.getProperty("link.shots") ?: return
        File(folder).mkdirs()
        File(folder, "$name.png").outputStream().use { draw().compress(Bitmap.CompressFormat.PNG, 100, it) }
    }

    /** Every text inside the screen, and none on top of another. */
    private fun checkLayout() {
        val seen = ArrayList<Pair<String, Rect>>()
        fun visit(v: View) {
            if (v.visibility != View.VISIBLE) return
            if (v is ViewGroup) { for (i in 0 until v.childCount) visit(v.getChildAt(i)) }
            else if (v is TextView && v.text.isNotEmpty()) {
                val r = Rect(0, 0, v.width, v.height)
                var at: View = v
                while (at !== screen) { r.offset(at.left, at.top); at = at.parent as View }
                assertTrue("\"${v.text}\" is cut off", (0 until v.layout.lineCount).all { v.layout.getEllipsisCount(it) == 0 })
                assertTrue("\"${v.text}\" is off screen at $r", r.left >= 0 && r.top >= 0 && r.right <= screen.width && r.bottom <= screen.height)
                for ((other, o) in seen) assertFalse("\"${v.text}\" is on top of \"$other\"", Rect.intersects(r, o))
                seen += v.text.toString() to r
            }
        }
        visit(screen)
        val pad = (0 until screen.childCount).map(screen::getChildAt).first { it is PadView } as PadView
        val floor = pad.top + pad.floorY
        for ((text, r) in seen) assertTrue("\"$text\" is on top of the controller", r.bottom <= pad.top || r.top >= floor - 1)
        assertTrue("the controller has no room", pad.height > screen.height / 4)
    }

    @Test fun `each state says what it should and fits`() {
        screen.status(Relay.Stats(), null, true); pass(1000)
        assertEquals(listOf("No Controller", "Turn on a controller, or press any of its buttons.", "Connect this box to the same network as your Apple TV.", "No Network"), texts())
        checkLayout(); shot("1-no-network")

        screen.status(Relay.Stats(announced = "Kumori Link · Zidoo Z9X (2)"), "192.0.2.1", true); pass(1000)
        assertTrue(texts()[2].endsWith("choose “Kumori Link · Zidoo Z9X (2)”."))
        checkLayout(); shot("2-waiting")

        val one = pad(0, "8BitDo Ultimate 2C Wireless Controller (USB)", usb = true)
        screen.show(one, true); pass(1000); checkLayout(); shot("3-pad-not-connected")
        screen.status(live(), "192.0.2.1", true); pass(1000)
        assertEquals(listOf(one.name, "Player 1", "", "Apple TV", "2.4 ms"), texts())
        one.keys = Btn.A or Btn.LB or Btn.UP; one.sentLx = 1f; one.lt = 0.6f; one.rt = 1f
        screen.show(one, true); pass(120); checkLayout(); shot("4-playing")
        one.letGo(); screen.show(one, true); pass(8000); shot("5-idle")

        val two = pad(1, "DualSense Wireless Controller", vendor = 0x054c)
        screen.show(two, true); two.keys = Btn.Y or Btn.B; screen.show(two, true); pass(1000)
        assertEquals(two.name, title()); checkLayout(); shot("6-two-pads")
        screen.show(pad(2, "Xbox Wireless Controller"), true); screen.show(pad(3, "Pro Controller"), true); pass(1000)
        two.letGo(); screen.show(two, false); screen.status(live(), "192.0.2.1", false); pass(1000)
        assertEquals("Player 2, paused", texts()[1]); checkLayout(); shot("7-four-paused")
        screen.status(Relay.Stats(), "192.0.2.1", true); screen.info(); pass(1000); checkLayout(); shot("8-info")
    }

    @Test fun `the version shows while an Apple TV is connected`() {
        screen.status(live(), "192.0.2.1", true); pass(1000)
        screen.info()
        // Readings keep coming while it fades in.
        repeat(20) { screen.status(live(it.toDouble()), "192.0.2.1", true); pass(50) }
        assertTrue(texts().any { it.startsWith("Kumori Link ") && it.endsWith(":47821") })
        pass(8000)
        assertFalse(texts().any { it.startsWith("Kumori Link ") })
    }

    @Test fun `a label asked to go back halfway goes back`() {
        val label = Label(activity.get(), 20f, -1)
        activity.create().get().setContentView(label); activity.start().resume().visible(); pass(50)
        label.say("One"); pass(1000)
        label.say("Two"); pass(60); label.say("One"); pass(1000)
        assertEquals("One", label.text.toString()); assertEquals(1f, label.alpha)
    }

    @Test fun `two people playing at once don't make the stage flicker`() {
        val a = pad(0, "One"); val b = pad(1, "Two")
        screen.show(a, true); screen.show(b, true); pass(1000)
        repeat(100) { i ->
            val p = if (i % 2 == 0) a else b
            p.keys = if (i % 4 < 2) Btn.A else 0; p.sentLx = 0.5f
            screen.show(p, true); pass(16)
            assertEquals("One", title())
        }
        a.letGo(); screen.show(a, true); pass(3000)
        b.keys = 0; screen.show(b, true); b.keys = Btn.X; screen.show(b, true); pass(1000)
        assertEquals("Two", title())
    }

    @Test fun `taking away the pad on stage shows the next one, then none`() {
        screen.show(pad(0, "One"), true); screen.show(pad(1, "Two"), true); pass(1000)
        screen.remove(1); pass(1000)
        assertEquals("Two", title())
        screen.remove(2); pass(1000)
        assertEquals("No Controller", title())
    }

    @Test fun `nothing draws while the screen can't be seen`() {
        screen.show(pad(0, "One"), true); pass(1000)
        val pad = (0 until screen.childCount).map(screen::getChildAt).first { it is PadView }
        val before = pad.rotationY
        activity.pause().stop(); screen.dispatchWindowVisibilityChanged(View.INVISIBLE)
        pass(5000); assertEquals(before, pad.rotationY)
        screen.dispatchWindowVisibilityChanged(View.VISIBLE); pass(6000)
        assertFalse(before == pad.rotationY)
    }

    @Test @Config(qualifiers = "w960dp-h540dp-land-television-xhdpi", fontScale = 1.3f)
    fun `it still fits with large text`() {
        val pads = List(4) { pad(it, listOf("Xbox Wireless Controller", "8BitDo Ultimate 2.4G Wireless Controller", "DualSense Wireless Controller", "Pro Controller")[it]) }
        pads.forEach { screen.show(it, true) }
        screen.status(Relay.Stats(), "192.0.2.1", true); pass(1000); checkLayout(); shot("9-large-text")
    }

    @Test @Config(qualifiers = "w960dp-h540dp-land-television-xhdpi", fontScale = 1.3f)
    fun `four long names fit with large text`() {
        listOf("SteelSeries Stratus Duo", "Logitech Cordless RumblePad 2", "PowerA Enhanced Wired Controller (USB)", "Thrustmaster eSwap Pro Controller").forEachIndexed { i, n -> screen.show(pad(i, n), true) }
        screen.status(live(), "192.0.2.1", true); pass(1000); shot("11-long-names")
        assertEquals(listOf("SteelSeries", "Logitech", "PowerA", "Thrustmaster"), texts().takeLast(8).filterIndexed { i, _ -> i % 2 == 1 })
        checkLayout()
    }

    @Test fun `short names leave no brackets behind`() {
        listOf("Controller (USB)", "Pro Controller", "Xbox Wireless Controller (USB)").forEachIndexed { i, n -> screen.show(pad(i, n), true) }
        pass(1000)
        assertEquals(listOf("Controller", "Pro Controller", "Xbox"), texts().takeLast(6).filterIndexed { i, _ -> i % 2 == 1 })
    }

    @Test fun `numbers look the same in every language`() {
        val before = Locale.getDefault()
        try {
            Locale.setDefault(Locale.GERMANY)
            screen.status(live(), "192.0.2.1", true); pass(1000)
            assertTrue(texts().toString(), "2.4 ms" in texts())
        } finally { Locale.setDefault(before) }
    }

    @Test @Config(qualifiers = "w800dp-h360dp-land-xxhdpi")
    fun `it still fits on a phone`() {
        screen.show(pad(0, "Xbox Wireless Controller"), true); screen.show(pad(1, "Pro Controller"), true)
        screen.status(Relay.Stats(), "192.0.2.1", true); pass(1000); checkLayout(); shot("10-phone")
    }
}
