package app.kumori.link

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import kotlin.concurrent.thread

@RunWith(RobolectricTestRunner::class)
class LogBookTest {
    @Test fun `lines from many threads at once keep their times`() {
        LogBook.clear()
        List(8) { thread { repeat(400) { LogBook.add("test", "line") } } }.forEach { it.join() }
        val time = Regex("""\d\d:\d\d:\d\d\.\d{3} test  line""")
        val lines = LogBook.text().lines().filter { it.endsWith("line") }
        assertEquals(3200, lines.size)
        assertTrue(lines.all { time.matches(it) })
    }

    @Test fun `a page left open over a restart gets everything again`() {
        LogBook.clear()
        val (total, _) = LogBook.since(0)
        assertEquals(LogBook.since(0), LogBook.since(total + 5000))
        assertTrue(LogBook.since(total).second.isEmpty())
    }
}
