package app.kumori.remotetest

/**
 * Realtek RTL8761BU sticks (such as the TP-Link UB500) start on a bare ROM and need their
 * firmware each time they get power. Same steps as btrtl.c in Linux.
 */
object Realtek {
    const val MAKER = 0x5D
    const val ROM = 0x8761
    const val REVISION = 0x0B
    const val READ_ROM_VERSION = 0xFC6D
    const val DOWNLOAD = 0xFC20

    fun image(firmware: ByteArray, config: ByteArray, romVersion: Int): ByteArray {
        require(String(firmware, 0, 8, Charsets.US_ASCII) == "Realtech") { "Not a Realtek firmware file" }
        val patches = firmware.u16(12)
        val i = (0 until patches).firstOrNull { firmware.u16(14 + 2 * it) == romVersion + 1 }
            ?: error("No firmware for this stick (ROM version $romVersion)")
        val length = firmware.u16(14 + 2 * patches + 2 * i)
        val at = 14 + 4 * patches + 4 * i
        val offset = firmware.u16(at) or (firmware.u16(at + 2) shl 16)
        // The last four bytes of a patch are replaced with the file's version.
        return firmware.copyOfRange(offset, offset + length - 4) + firmware.copyOfRange(8, 12) + config
    }

    /** The image cut into download commands: a counter byte, then up to 252 bytes. */
    fun pieces(image: ByteArray): List<ByteArray> {
        val count = image.size / 252 + 1
        var next = 0
        return List(count) { i ->
            var index = next++
            if (index == 0x7F) next = 1
            if (i == count - 1) index = index or 0x80
            byteArrayOf(index.toByte()) + image.copyOfRange(i * 252, minOf(image.size, (i + 1) * 252))
        }
    }
}
