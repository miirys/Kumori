package app.kumori.link

import android.app.Activity
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Rect
import android.os.Looper
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import app.kumori.link.ui.LinkScreen
import app.kumori.link.ui.Players
import app.kumori.link.ui.Words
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
        v.visibility != View.VISIBLE || v.alpha < 0.05f -> emptyList()
        v is TextView -> if (v.text.isEmpty()) emptyList() else listOf(v.text.toString())
        v is ViewGroup -> (0 until v.childCount).flatMap { texts(v.getChildAt(it)) }
        else -> emptyList()
    }
    private fun live(ms: Double? = 2.4) = Relay.Stats(connected = true, subscriberName = "Apple TV", rttMs = ms)
    private val none = Relay.Stats(announced = "Kumori Link \u00b7 Zidoo Z9X (2)")
    private fun says(vararg what: String) { val t = texts(); for (w in what) assertTrue("\"$w\" is missing in $t", t.any { w in it }) }

    private fun draw(): Bitmap = Bitmap.createBitmap(screen.width, screen.height, Bitmap.Config.ARGB_8888).also { screen.draw(Canvas(it)) }

    private fun shot(name: String) {
        val folder = System.getProperty("link.shots") ?: return
        File(folder).mkdirs()
        File(folder, "$name.png").outputStream().use { draw().compress(Bitmap.CompressFormat.PNG, 100, it) }
    }

    private val drawing get() = (0 until screen.childCount).map(screen::getChildAt).first { it is PadView } as PadView

    /** Every text whole and inside the screen, none on top of another or of the controller. [scrolls] when large text may need a swipe. */
    private fun check(shot: String, scrolls: Boolean = false) {
        val seen = ArrayList<Pair<String, Rect>>()
        val pad = Rect(drawing.left, drawing.top, drawing.right, drawing.bottom)
        fun visit(v: View) {
            if (v.visibility != View.VISIBLE || v.alpha == 0f) return
            if (v is ViewGroup) { for (i in 0 until v.childCount) visit(v.getChildAt(i)) }
            else if (v is TextView && v.text.isNotEmpty()) {
                val r = Rect(0, 0, v.width, v.height)
                var at: View = v
                while (at !== screen) { r.offset(at.left, at.top); at = at.parent as View }
                assertTrue("$shot: \"${v.text}\" is cut off", (0 until v.layout.lineCount).all { v.layout.getEllipsisCount(it) == 0 })
                assertTrue("$shot: \"${v.text}\" is off screen at $r", r.left >= 0 && r.right <= screen.width && (scrolls || r.top >= 0 && r.bottom <= screen.height))
                assertFalse("$shot: \"${v.text}\" is on the controller", !scrolls && Rect.intersects(r, pad))
                for ((other, o) in seen) assertFalse("$shot: \"${v.text}\" is on \"$other\"", !scrolls && Rect.intersects(r, o))
                seen += v.text.toString() to r
            }
        }
        visit(screen)
        assertTrue("$shot: the controller has no room", drawing.width > minOf(screen.height, screen.width) * 0.6f)
        shot(shot)
    }

    @Test fun `each state says what it is and what to do, and fits`() {
        screen.status(Relay.Stats(), null, true); pass(1500)
        says("No network", "same Wi-Fi", "Wi-Fi settings"); check("01-no-network")
        screen.status(none, "192.0.2.1", true); pass(1500)
        says("Waiting for Apple TV", "Zidoo Z9X (2)"); assertFalse(texts().any { "settings" in it }); check("02-waiting")
        screen.status(none.copy(announced = null, hidden = true), "192.0.2.1", true); pass(1500)
        says("find this device", "Wi-Fi settings"); check("03-hidden")
        screen.status(live(), "192.0.2.1", true); pass(1500)
        says("Connect a controller", "Bluetooth settings"); check("04-no-controller")

        val one = pad(0, "8BitDo Ultimate 2C Wireless Controller (USB)", usb = true)
        screen.pads(listOf(one)); pass(1500)
        says("Connected to Apple TV", "Answers in 2.4 ms", "8BitDo Ultimate 2C"); check("05-ready")
        one.keys = Btn.A or Btn.LB or Btn.UP; one.sentLx = 1f; one.sentRy = -0.7f; one.lt = 0.6f; one.rt = 1f
        screen.wake(); pass(400); check("06-playing")
        one.letGo(); screen.status(live(85.0), "192.0.2.1", true); pass(1500)
        says("Slow connection", "85 ms"); check("07-slow")
        screen.status(none.copy(missing = "Apple TV"), "192.0.2.1", true); pass(1500)
        says("Lost Apple TV", "by itself"); check("08-lost")

        val two = pad(1, "DualSense Wireless Controller", vendor = 0x054c)
        screen.status(live(), "192.0.2.1", true); screen.pads(listOf(one, two)); pass(2000)
        two.keys = Btn.Y or Btn.B or Btn.LS; two.lt = 0.5f; screen.wake(); pass(1500); check("09-two")
        assertEquals(two, drawing.pad)
        two.letGo()
        screen.pads(listOf(one, two, pad(2, "Xbox Wireless Controller"), pad(3, "Pro Controller")))
        screen.info(); pass(1500); says("log at http://192.0.2.1"); check("10-four")
        screen.status(live(), "192.0.2.1", false); pass(1500)
        says("Paused"); check("11-paused")
    }

    @Test fun `it goes dark while somebody plays, and comes back for a touch or bad news`() {
        val one = pad(0, "One"); val rests = ArrayList<Boolean>()
        screen.onRest = { rests += it }
        screen.status(live(), "192.0.2.1", true); screen.pads(listOf(one)); pass(LinkScreen.REST_MS - 2000)
        assertEquals(emptyList<Boolean>(), rests)
        one.keys = Btn.A; screen.wakeSoon(); pass(8000)
        assertEquals(listOf(true), rests); assertTrue(screen.asleep); shot("12-dark")
        assertEquals(listOf("Connected to Apple TV"), texts())
        // Playing on, and new readings, leave it dark and draw nothing.
        one.keys = 0; screen.wakeSoon(); screen.status(live(3.0), "192.0.2.1", true); pass(500)
        assertEquals(listOf(true), rests)
        screen.status(none.copy(missing = "Apple TV"), "192.0.2.1", true); pass(2000)
        assertEquals(listOf(true, false), rests); says("Lost Apple TV")
        screen.status(live(), "192.0.2.1", true); pass(LinkScreen.REST_MS + 6000); assertEquals(true, rests.last())
        screen.touched(); pass(1500); assertEquals(false, rests.last()); says("Connected to Apple TV", "One")
    }

    @Test fun `words asked to go back halfway go back`() {
        val words = Words(activity.get().also { Look.load(it) }, 20f, -1)
        activity.create().get().setContentView(words); activity.start().resume().visible(); pass(50)
        fun run(ms: Int) = repeat(ms / 16) { words.step(0.016f) }
        words.say("One"); run(1000)
        words.say("Two"); run(32); words.say("One"); run(1000)
        assertEquals("One", words.text.toString()); assertEquals(1f, words.alpha)
        words.say("Two"); run(1000)
        assertEquals("Two", words.text.toString()); assertEquals(1f, words.alpha)
    }

    @Test fun `two people playing at once don't make it go back and forth`() {
        val a = pad(0, "One"); val b = pad(1, "Two")
        screen.pads(listOf(a, b)); pass(1000)
        repeat(100) { i ->
            val p = if (i % 2 == 0) a else b
            p.keys = if (i % 4 < 2) Btn.A else 0; p.sentLx = 0.5f
            screen.wake(); pass(16)
            assertEquals(a, drawing.pad)
        }
        a.letGo(); b.letGo(); screen.wake(); pass(3000)
        b.keys = Btn.X; screen.wake(); pass(1000)
        assertEquals(b, drawing.pad)
    }

    @Test fun `taking away the pad on show brings the next one, then none`() {
        val a = pad(0, "One"); val b = pad(1, "Two")
        screen.pads(listOf(a, b)); pass(1000)
        screen.pads(listOf(b)); pass(1000); assertEquals(b, drawing.pad)
        screen.pads(emptyList()); pass(1000); assertEquals(null, drawing.pad)
    }

    @Test fun `a tap shorter than a frame is still seen`() {
        val a = pad(0, "One"); screen.pads(listOf(a)); pass(1000)
        a.touched = Btn.A; screen.wake(); screen.doFrame(System.nanoTime())
        assertEquals(0, a.touched)
    }

    @Test fun `nothing draws while the screen can't be seen`() {
        screen.pads(listOf(pad(0, "One"))); pass(6000)
        activity.pause().stop(); screen.dispatchWindowVisibilityChanged(View.INVISIBLE)
        assertTrue(screen.asleep)
        val before = drawing.rotationY
        pass(5000); assertEquals(before, drawing.rotationY)
        screen.dispatchWindowVisibilityChanged(View.VISIBLE); pass(6000)
        assertFalse(before == drawing.rotationY)
    }

    private fun fourWaiting() {
        val names = listOf("SteelSeries Stratus Duo", "8BitDo Ultimate 2C Wireless Controller", "DualSense Wireless Controller", "Pro Controller")
        screen.pads(names.mapIndexed { i, n -> pad(i, n) })
        screen.status(none, "192.0.2.1", true); pass(1500)
    }

    @Test @Config(qualifiers = "w960dp-h540dp-land-television-xhdpi", fontScale = 1.3f)
    fun `large text on a TV`() { fourWaiting(); check("20-tv-large") }

    @Test @Config(qualifiers = "w800dp-h360dp-land-xxhdpi")
    fun `a phone on its side`() { fourWaiting(); check("21-phone-side", scrolls = true) }

    @Test @Config(qualifiers = "w411dp-h891dp-port-xxhdpi")
    fun `a phone held upright`() { fourWaiting(); check("22-phone") }

    @Test @Config(qualifiers = "w411dp-h891dp-port-xxhdpi", fontScale = 2f)
    fun `a phone with the largest text`() { fourWaiting(); check("23-phone-largest", scrolls = true) }

    @Test @Config(qualifiers = "w1280dp-h800dp-land-xhdpi")
    fun `a tablet`() { fourWaiting(); check("24-tablet") }

    @Test fun `short names leave no brackets behind`() {
        assertEquals(listOf("Controller", "Pro Controller", "Xbox", "8BitDo Ultimate 2C"),
            listOf("Controller (USB)", "Pro Controller", "Xbox Wireless Controller (USB)", "8BitDo Ultimate 2C Wireless Controller").map(Players::short))
    }

    @Test fun `numbers look the same in every language`() {
        val before = Locale.getDefault()
        try {
            Locale.setDefault(Locale.GERMANY)
            screen.pads(listOf(pad(0, "One"))); screen.status(live(), "192.0.2.1", true); pass(1000)
            says("2.4 ms")
        } finally { Locale.setDefault(before) }
    }
}
