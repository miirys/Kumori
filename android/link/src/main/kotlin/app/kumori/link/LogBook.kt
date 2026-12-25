package app.kumori.link

import android.os.SystemClock
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** Formats with plain digits and a point, whatever the box's language: the app's own words are English. */
fun String.plain(vararg values: Any?): String = String.format(Locale.US, this, *values)

/** Everything the app noticed, kept in memory for the log page. Newest last. */
object LogBook {
    private const val MAX = 6000
    private val lines = ArrayDeque<String>(MAX)
    /** Not safe to share between threads, so only used while holding [lines]. */
    private val clock = SimpleDateFormat("HH:mm:ss.SSS", Locale.US)
    private val started = SystemClock.elapsedRealtime()
    private var total = 0L

    fun add(tag: String, text: String) {
        synchronized(lines) {
            if (lines.size == MAX) lines.removeFirst()
            lines.addLast("${clock.format(Date())} ${tag.padEnd(5)} $text")
            total++
        }
        android.util.Log.i("KumoriLink", "$tag $text")
    }

    /** Joined outside the lock: controller input logs too, and must not wait for thousands of lines. */
    fun text(): String = synchronized(lines) { lines.toList() }.joinToString("\n")

    /**
     * The number of lines so far, and those after the first [from], for the page's live tail.
     * A [from] past the end is a page left open since before the app restarted: it gets
     * everything.
     */
    fun since(from: Long): Pair<Long, List<String>> = synchronized(lines) {
        val seen = if (from > total) 0 else from
        val skip = (seen - (total - lines.size)).coerceAtLeast(0).toInt()
        total to lines.drop(skip)
    }

    fun clear() {
        synchronized(lines) { lines.clear() }
        add("log", "cleared")
    }

    fun uptime(): String {
        val s = (SystemClock.elapsedRealtime() - started) / 1000
        return "%d:%02d:%02d".plain(s / 3600, s / 60 % 60, s % 60)
    }
}
