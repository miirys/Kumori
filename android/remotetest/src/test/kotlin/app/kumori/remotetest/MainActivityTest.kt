package app.kumori.remotetest

import android.graphics.Bitmap
import android.graphics.Canvas
import android.view.ViewGroup
import android.widget.TextView
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [30], qualifiers = "w960dp-h540dp-land-xhdpi")
@GraphicsMode(GraphicsMode.Mode.NATIVE)
class MainActivityTest {
    @Test fun walksThroughTheTest() {
        val screen = Robolectric.buildActivity(MainActivity::class.java).setup()
        val activity = screen.get()
        val root = activity.findViewById<ViewGroup>(android.R.id.content).getChildAt(0) as ViewGroup
        fun title() = (root.getChildAt(0) as TextView).text.toString()
        assertEquals("Plug in the USB Bluetooth adapter", title())
        activity.step(RemoteHost.Step.PAIR)
        assertEquals("Hold Back and Volume Up on the Siri Remote", title())
        shoot(root, "pair")
        activity.step(RemoteHost.Step.READY)
        activity.log("Siri down")
        val recording = Recording().apply {
            repeat(120) { add(byteArrayOf(0, 0) + le16(it) + byteArrayOf(3, 0xB8.toByte(), 1, 2) + ByteArray(91)) }
        }
        activity.recording(true, recording)
        activity.recording(false, recording)
        shadowOf(activity.mainLooper).idle()
        shoot(root, "recorded")
        screen.pause().stop().destroy()
    }

    private fun shoot(root: ViewGroup, name: String) {
        val folder = System.getProperty("out") ?: return
        shadowOf(root.context.mainLooper).idle()
        val picture = Bitmap.createBitmap(root.width, root.height, Bitmap.Config.ARGB_8888)
        root.draw(Canvas(picture))
        File(folder, "$name.png").outputStream().use { picture.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }
}
