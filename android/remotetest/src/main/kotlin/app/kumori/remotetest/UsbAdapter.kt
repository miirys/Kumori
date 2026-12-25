package app.kumori.remotetest

import android.hardware.usb.UsbConstants
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbEndpoint
import android.hardware.usb.UsbInterface
import android.hardware.usb.UsbManager
import android.hardware.usb.UsbRequest
import java.nio.ByteBuffer
import java.util.concurrent.TimeoutException
import kotlin.concurrent.thread

/** A USB Bluetooth adapter, claimed from Android. Volume 4, part B of the Bluetooth specification. */
class UsbAdapter(usb: UsbManager, device: UsbDevice, private val lost: () -> Unit) : Adapter {
    lateinit var host: RemoteHost

    private val connection = usb.openDevice(device) ?: error("Android wouldn't open the adapter")
    private val radio = radio(device)!!
    private val events: UsbEndpoint
    private val dataIn: UsbEndpoint
    private val dataOut: UsbEndpoint
    @Volatile private var open = true
    private var reader: Thread? = null

    init {
        // Forcing the claim takes the adapter from the box's own Bluetooth driver, if it has one.
        if (!connection.claimInterface(radio, true)) {
            connection.close()
            error("Another app is using the adapter")
        }
        val ends = (0 until radio.endpointCount).map(radio::getEndpoint)
        fun end(type: Int, direction: Int) = ends.first { it.type == type && it.direction == direction }
        events = end(UsbConstants.USB_ENDPOINT_XFER_INT, UsbConstants.USB_DIR_IN)
        dataIn = end(UsbConstants.USB_ENDPOINT_XFER_BULK, UsbConstants.USB_DIR_IN)
        dataOut = end(UsbConstants.USB_ENDPOINT_XFER_BULK, UsbConstants.USB_DIR_OUT)
    }

    fun start() {
        reader = thread(name = "adapter", isDaemon = true) { read() }
    }

    private fun read() {
        // One wire packet per request, so a full-sized one never waits for the next.
        val requests = List(4) { request(events) } + List(16) { request(dataIn) }
        val eventStream = Splitter(2, { it.u8(1) }, host::event)
        val dataStream = Splitter(4, { it.u16(2) }, host::acl)
        try {
            while (open) {
                val done = try { connection.requestWait(200) } catch (_: TimeoutException) { continue } ?: break
                val buffer = done.clientData as ByteBuffer
                val bytes = ByteArray(buffer.position())
                buffer.flip()
                buffer.get(bytes)
                (if (done.endpoint == events) eventStream else dataStream).add(bytes)
                buffer.clear()
                if (!done.queue(buffer)) break
            }
        } catch (_: Exception) {
            // The adapter was pulled out or closed.
        }
        requests.forEach { runCatching { it.close() } }
        if (open) lost()
    }

    private fun request(end: UsbEndpoint) = UsbRequest().apply {
        initialize(connection, end)
        val buffer = ByteBuffer.allocateDirect(end.maxPacketSize)
        clientData = buffer
        queue(buffer)
    }

    override fun command(packet: ByteArray) {
        val sent = connection.controlTransfer(0x20, 0, 0, radio.id, packet, packet.size, 2000)
        check(sent == packet.size) { "The adapter didn't take a command" }
    }

    override fun data(packet: ByteArray) {
        val sent = connection.bulkTransfer(dataOut, packet, packet.size, 2000)
        check(sent == packet.size) { "The adapter didn't take data" }
    }

    override fun close() {
        if (!open) return
        open = false
        // Closing the connection under a waiting reader can crash the app.
        reader?.join(2000)
        runCatching { connection.releaseInterface(radio) }
        connection.close()
    }

    companion object {
        /** The interface every standard Bluetooth adapter has: wireless, radio, Bluetooth. */
        fun radio(device: UsbDevice): UsbInterface? = (0 until device.interfaceCount).map(device::getInterface).firstOrNull {
            it.interfaceClass == UsbConstants.USB_CLASS_WIRELESS_CONTROLLER && it.interfaceSubclass == 1 &&
                it.interfaceProtocol == 1 && it.endpointCount >= 3
        }
    }
}

/** Puts packets that arrive in pieces back together. [length] reads the body size from the header. */
class Splitter(private val header: Int, private val length: (ByteArray) -> Int, private val emit: (ByteArray) -> Unit) {
    private var held = ByteArray(0)

    fun add(bytes: ByteArray) {
        held += bytes
        while (held.size >= header) {
            val size = header + length(held)
            if (held.size < size) return
            emit(held.copyOfRange(0, size))
            held = held.copyOfRange(size, held.size)
        }
    }
}
