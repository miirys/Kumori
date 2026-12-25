package app.kumori.remotetest

import java.io.DataInputStream
import java.io.File
import java.net.Socket
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import kotlin.concurrent.thread
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assume.assumeNotNull
import org.junit.Test

/**
 * Pairs with tools/fake_remote.py, records it, loses it and gets it back.
 * Run it with -Dadapter=<port>. Without that it is skipped.
 */
class SimulatorTest {
    private class TcpAdapter(port: Int) : Adapter {
        private val socket = Socket("127.0.0.1", port)
        private val out = socket.getOutputStream()
        lateinit var host: RemoteHost

        fun start() = thread(isDaemon = true) {
            val input = DataInputStream(socket.getInputStream())
            runCatching {
                while (true) {
                    val event = input.readByte().toInt() == 4
                    val header = ByteArray(if (event) 2 else 4).also(input::readFully)
                    val body = ByteArray(if (event) header.u8(1) else header.u16(2)).also(input::readFully)
                    if (event) host.event(header + body) else host.acl(header + body)
                }
            }
        }

        override fun command(packet: ByteArray) = out.write(byteArrayOf(1) + packet)
        override fun data(packet: ByteArray) = out.write(byteArrayOf(2) + packet)
        override fun close() = socket.close()
    }

    @Test fun pairsRecordsAndComesBack() {
        val port = System.getProperty("adapter")
        assumeNotNull(port)
        val recordings = LinkedBlockingQueue<Recording>()
        val pressed = ArrayList<String>()
        val steps = ArrayList<RemoteHost.Step>()
        var bond: Bond? = null
        val adapter = TcpAdapter(port!!.toInt())
        val assets = File("src/main/assets")
        val host = RemoteHost(adapter, { File(assets, "rtl8761bu_fw.bin").readBytes() to File(assets, "rtl8761bu_config.bin").readBytes() }, null, object : RemoteHost.Listener {
            override fun log(line: String) = println(line)
            override fun step(step: RemoteHost.Step) { steps += step }
            override fun bonded(bond2: Bond?) { bond = Bond.load(bond2?.save()) }
            override fun button(name: String, down: Boolean) { if (down) pressed += name }
            override fun recording(started: Boolean, recording: Recording) { if (!started) recordings += recording }
        })
        adapter.host = host
        adapter.start()
        val running = thread { host.run() }
        repeat(2) { turn ->
            val recording = recordings.poll(25, TimeUnit.SECONDS)
            assertNotNull("no recording $turn", recording)
            assertEquals(1, recording!!.lost)
            // Held for 100 packets, plus the 0.3 s tail.
            assertEquals(2.3, recording.seconds, 0.25)
            System.getProperty("out")?.let { File(it, "recording$turn.ogg").writeBytes(recording.ogg()) }
        }
        assertNotNull(bond)
        assertEquals(listOf("Up", "Siri", "Up", "Siri"), pressed)
        assertEquals(1, steps.count { it == RemoteHost.Step.PAIR })
        host.stop()
        running.join(5000)
        assertEquals(false, running.isAlive)
    }
}
