package app.kumori.remotetest

import java.io.File
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Test

class RealtekTest {
    private val firmware = File("src/main/assets/rtl8761bu_fw.bin").readBytes()
    private val config = File("src/main/assets/rtl8761bu_config.bin").readBytes()

    @Test fun piecesCarryTheWholeImage() {
        for (rom in 0..1) {
            val image = Realtek.image(firmware, config, rom)
            val pieces = Realtek.pieces(image)
            assertArrayEquals(image, pieces.map { it.copyOfRange(1, it.size) }.reduce { a, b -> a + b })
            assertEquals(1, pieces.count { it[0] < 0 })
            System.getProperty("out")?.let { File(it, "rom$rom.bin").writeBytes(image) }
        }
    }

    @Test fun counterSkipsZeroAfterItWraps() {
        val counters = Realtek.pieces(ByteArray(252 * 200)).map { it.u8(0) }
        assertEquals(listOf(0x7E, 0x7F, 1, 2), counters.subList(126, 130))
    }
}
