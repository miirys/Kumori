package app.kumori.remotetest

import org.junit.Assert.assertEquals
import org.junit.Test

class SplitterTest {
    @Test fun packetsSurviveAnyCut() {
        val stream = hex("0e0401030c00" + "0500" + "13050101000100")
        for (size in 1..stream.size) {
            val out = ArrayList<String>()
            val splitter = Splitter(2, { it.u8(1) }) { out += it.hex() }
            stream.toList().chunked(size).forEach { splitter.add(it.toByteArray()) }
            assertEquals(listOf("0e0401030c00", "0500", "13050101000100"), out)
        }
    }
}
