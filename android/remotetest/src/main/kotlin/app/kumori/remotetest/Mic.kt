package app.kumori.remotetest

import java.io.ByteArrayOutputStream

/** One recording: the Opus packets the remote sent, in order, with the gaps counted. */
class Recording {
    val packets = ArrayList<ByteArray>()
    var received = 0; private set
    var lost = 0; private set
    private var last = -1

    val seconds get() = packets.size * 0.02

    /** Returns false for a report that holds no sound. */
    fun add(report: ByteArray): Boolean {
        val opus = opus(report) ?: return false
        val sequence = report.u16(2)
        if (last >= 0) {
            val gap = (sequence - last - 1) and 0xFFFF
            if (gap in 1..50) {
                lost += gap
                // An empty Opus frame, which the decoder fills in by itself.
                repeat(gap) { packets += byteArrayOf(opus[0]) }
            }
        }
        last = sequence
        packets += opus
        received++
        return true
    }

    /** An Ogg Opus file, which Android's own player opens. */
    fun ogg(): ByteArray {
        val out = ByteArrayOutputStream()
        var page = 0
        fun page(body: List<ByteArray>, granule: Long, flags: Int) {
            val lacing = ByteArrayOutputStream()
            for (packet in body) {
                repeat(packet.size / 255) { lacing.write(255) }
                lacing.write(packet.size % 255)
            }
            val header = ByteArrayOutputStream()
            header.write("OggS".toByteArray())
            header.write(byteArrayOf(0, flags.toByte()))
            for (i in 0 until 8) header.write((granule shr (8 * i)).toInt() and 0xFF)
            header.write(le16(0x6B75) + le16(0x6D6F))
            header.write(le16(page++) + le16(0))
            header.write(ByteArray(4))
            header.write(lacing.size())
            header.write(lacing.toByteArray())
            body.forEach { header.write(it) }
            val bytes = header.toByteArray()
            val crc = crc(bytes)
            for (i in 0 until 4) bytes[22 + i] = (crc shr (8 * i)).toByte()
            out.write(bytes)
        }
        page(listOf("OpusHead".toByteArray() + byteArrayOf(1, 1) + le16(SKIP) + le16(48000) + le16(0) + byteArrayOf(0, 0, 0)), 0, 2)
        val maker = "Kumori".toByteArray()
        page(listOf("OpusTags".toByteArray() + le16(maker.size) + le16(0) + maker + ByteArray(4)), 0, 0)
        // Half a second a page. An Opus packet here is under 255 bytes, so 25 always fit.
        val chunks = packets.chunked(25)
        var granule = 0L
        chunks.forEachIndexed { i, chunk ->
            granule += chunk.size * 960L
            page(chunk, granule, if (i == chunks.size - 1) 4 else 0)
        }
        return out.toByteArray()
    }

    companion object {
        private const val SKIP = 312

        /** Report 0xFA: two unknown bytes, a counter, a length, then one Opus frame. */
        fun opus(report: ByteArray): ByteArray? {
            if (report.size < 7) return null
            val length = report.u8(4)
            if (length < 2 || 5 + length > report.size) return null
            return report.copyOfRange(5, 5 + length)
        }

        private fun crc(bytes: ByteArray): Int {
            var crc = 0
            for (b in bytes) {
                crc = crc xor ((b.toInt() and 0xFF) shl 24)
                repeat(8) { crc = if (crc < 0) (crc shl 1) xor 0x04C11DB7 else crc shl 1 }
            }
            return crc
        }
    }
}
