package app.kumori.link

import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.shadows.ShadowSystemClock
import java.time.Duration
import java.util.Collections

@RunWith(RobolectricTestRunner::class)
class MotorsTest {
    private val sent = Collections.synchronizedList(ArrayList<Pair<Int, Int>>())
    private val motors = Motors { _, low, high -> sent += low to high }
    private val pad = Motors.Target(-1000, "usb:1")
    private fun pass(ms: Long) { Thread.sleep(30); ShadowSystemClock.advanceBy(Duration.ofMillis(ms)); Thread.sleep(30) }

    @Test fun `it stops when its time is up`() {
        motors.set(pad, 200, 10, 300); pass(100)
        assertEquals(listOf(200 to 10), sent.toList())
        pass(200)
        assertEquals(listOf(200 to 10, 0 to 0), sent.toList())
    }

    @Test fun `the same rumble every frame is sent once and runs on`() {
        repeat(20) { motors.set(pad, 100, 100, 100); pass(16) }
        assertEquals(listOf(100 to 100), sent.toList())
        motors.set(pad, 0, 0, 0); pass(1)
        assertEquals(listOf(100 to 100, 0 to 0), sent.toList())
    }

    @Test fun `closing stops the motors`() {
        motors.set(pad, 1, 2, 5000); pass(1)
        motors.close(); pass(1)
        assertEquals(0 to 0, sent.last())
    }
}
