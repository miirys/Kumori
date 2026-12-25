package app.kumori.remotetest

import android.annotation.SuppressLint
import android.app.Activity
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.graphics.Color
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbManager
import android.media.MediaPlayer
import android.net.ConnectivityManager
import android.os.Build
import android.os.Bundle
import android.view.Gravity
import android.view.KeyEvent
import android.view.WindowManager
import android.widget.LinearLayout
import android.widget.TextView
import java.io.File
import java.net.Inet4Address
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.concurrent.thread

class MainActivity : Activity(), RemoteHost.Listener {
    private lateinit var usb: UsbManager
    private lateinit var title: TextView
    private lateinit var help: TextView
    private lateinit var result: TextView
    private lateinit var tail: TextView
    private val saved by lazy { getSharedPreferences("remote", MODE_PRIVATE) }
    private val lines = ArrayList<String>()
    private val clock = SimpleDateFormat("HH:mm:ss.SSS", Locale.US)
    private val page = LogPage { synchronized(lines) { lines.joinToString("\n", postfix = "\n") } }
    private var player: MediaPlayer? = null

    private var device: UsbDevice? = null
    private var adapter: UsbAdapter? = null
    private var host: RemoteHost? = null
    private var worker: Thread? = null
    private var asked = false

    private val receiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            when (intent.action) {
                PERMISSION -> look()
                UsbManager.ACTION_USB_DEVICE_ATTACHED -> { asked = false; look() }
                UsbManager.ACTION_USB_DEVICE_DETACHED -> {
                    // Any USB device can leave. Only ours matters.
                    val current = device ?: return
                    if (usb.deviceList.values.none { it.deviceName == current.deviceName }) {
                        log("Adapter unplugged")
                        close()
                        asked = false
                        look()
                    }
                }
            }
        }
    }

    @SuppressLint("UnspecifiedRegisterReceiverFlag") // The flag is given wherever Android has it.
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        usb = getSystemService(UsbManager::class.java)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        fun text(size: Float, color: Int, gap: Int) = TextView(this).apply {
            textSize = size
            setTextColor(color)
            setPadding(0, 0, 0, (gap * resources.displayMetrics.density).toInt())
        }
        title = text(34f, Color.WHITE, 12)
        help = text(20f, 0xFFB8B8B8.toInt(), 24)
        result = text(24f, Color.WHITE, 24)
        tail = text(13f, 0xFF8A8A8A.toInt(), 0)
        val edge = (48 * resources.displayMetrics.density).toInt()
        setContentView(LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_VERTICAL
            setBackgroundColor(Color.BLACK)
            setPadding(edge, edge, edge, edge)
            listOf(title, help, result, tail).forEach(::addView)
        })
        val filter = IntentFilter(PERMISSION).apply {
            addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED)
            addAction(UsbManager.ACTION_USB_DEVICE_DETACHED)
        }
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(receiver, filter, RECEIVER_NOT_EXPORTED) else registerReceiver(receiver, filter)
        page.start()
        log("Remote Test 0.1 on ${Build.MODEL}, Android ${Build.VERSION.RELEASE}")
        look()
    }

    override fun onDestroy() {
        unregisterReceiver(receiver)
        page.stop()
        player?.release()
        close()
        super.onDestroy()
    }

    /** Opens the adapter when it is plugged in and allowed. */
    private fun look() {
        if (device != null) return
        val found = usb.deviceList.values.firstOrNull { UsbAdapter.radio(it) != null }
        if (found == null) {
            show("Plug in the USB Bluetooth adapter", "Any USB port on this box works.")
            return
        }
        if (!usb.hasPermission(found)) {
            show("Allow the USB adapter", "Press OK when the box asks. If it doesn't ask, unplug the adapter and plug it in again.")
            if (asked) return
            asked = true
            val flags = if (Build.VERSION.SDK_INT >= 31) PendingIntent.FLAG_MUTABLE else 0
            usb.requestPermission(found, PendingIntent.getBroadcast(this, 0, Intent(PERMISSION).setPackage(packageName), flags))
            return
        }
        device = found
        log("Adapter plugged in: %04x:%04x %s".format(found.vendorId, found.productId, found.productName ?: ""))
        show("Starting the adapter", "This takes a few seconds.")
        val previous = worker
        worker = thread(name = "remote") {
            previous?.join(5000)
            try {
                val opened = UsbAdapter(usb, found) { runOnUiThread { failed("The adapter stopped responding") } }
                val made = RemoteHost(opened, { asset("rtl8761bu_fw.bin") to asset("rtl8761bu_config.bin") }, Bond.load(saved.getString("bond", null)), this)
                opened.host = made
                runOnUiThread { if (isDestroyed || device != found) { made.stop(); opened.close() } else { adapter = opened; host = made } }
                opened.start()
                made.run()
                opened.close()
            } catch (e: Exception) {
                runOnUiThread { if (device == found) failed(e.message ?: e.toString()) }
            }
        }
    }

    private fun asset(name: String) = assets.open(name).use { it.readBytes() }

    private fun failed(why: String) {
        if (device == null) return
        log("Stopped: $why")
        close()
        show("The adapter isn't working", "$why. Unplug it, wait a few seconds and plug it in again.")
    }

    /** The remote's thread says goodbye to the remote, then closes the adapter. */
    private fun close() {
        host?.stop()
        val old = adapter
        val running = worker
        host = null
        adapter = null
        device = null
        if (old != null) thread(name = "close") { running?.join(4000); old.close() }
    }

    override fun onKeyDown(code: Int, event: KeyEvent): Boolean {
        when (code) {
            KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER -> play()
            KeyEvent.KEYCODE_MENU -> if (host != null) {
                saved.edit().remove("bond").apply()
                log("Forgot the remote")
                close()
                look()
            }
            else -> return super.onKeyDown(code, event)
        }
        return true
    }

    private fun play() {
        val file = File(cacheDir, "recording.ogg")
        if (!file.exists()) return
        player?.release()
        player = null
        try {
            player = MediaPlayer().apply {
                setDataSource(file.path)
                prepare()
                start()
            }
        } catch (e: Exception) {
            log("Couldn't play the recording: $e")
            result.text = "Sound arrived, but this box couldn't play it. Send me the log."
        }
    }

    private fun show(heading: String, body: String) {
        title.text = heading
        help.text = body
    }

    // Everything below arrives on the remote's thread.

    override fun log(line: String) {
        val recent = synchronized(lines) {
            lines += "${clock.format(Date())}  $line"
            if (lines.size > 4000) lines.subList(0, 1000).clear()
            lines.takeLast(7)
        }
        runOnUiThread { tail.text = (recent + "Full log: http://${address()}:${LogPage.PORT}").joinToString("\n") }
    }

    override fun step(step: RemoteHost.Step) = runOnUiThread {
        when (step) {
            RemoteHost.Step.STARTING -> show("Starting the adapter", "This takes a few seconds.")
            RemoteHost.Step.PAIR -> show("Hold Back and Volume Up on the Siri Remote", "Hold both for about five seconds, right next to the adapter. Unplug the Apple TV first, or it may take the remote back.")
            RemoteHost.Step.WAKE -> show("Press any button on the Siri Remote", "It's already paired with this box. To pair it again, press Menu on the box's own remote.")
            RemoteHost.Step.FOUND -> show("Found the remote", "Keep it close while it connects.")
            RemoteHost.Step.READY -> show("Hold the Siri button and say something", "Let go when you're done, and it plays back here.")
        }
    }

    override fun bonded(bond: Bond?) {
        saved.edit().apply { if (bond == null) remove("bond") else putString("bond", bond.save()) }.apply()
    }

    override fun button(name: String, down: Boolean) = runOnUiThread {
        if (down) result.text = "$name pressed"
    }

    override fun recording(started: Boolean, recording: Recording) {
        if (started) {
            runOnUiThread { player?.release(); player = null; result.text = "Listening" }
            return
        }
        File(cacheDir, "recording.ogg").writeBytes(recording.ogg())
        val total = recording.received + recording.lost
        runOnUiThread {
            result.text = String.format(Locale.US, "%.1f seconds of sound arrived, %d of %d pieces. Playing it back. Press OK on the box's remote to hear it again.", recording.seconds, recording.received, total)
            play()
        }
    }

    private fun address(): String {
        val network = getSystemService(ConnectivityManager::class.java)
        return network.getLinkProperties(network.activeNetwork)?.linkAddresses?.map { it.address }
            ?.firstOrNull { it is Inet4Address }?.hostAddress ?: "this-box"
    }

    companion object { private const val PERMISSION = "app.kumori.remotetest.USB" }
}
