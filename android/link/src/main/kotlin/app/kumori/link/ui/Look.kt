package app.kumori.link.ui

import android.animation.ValueAnimator
import android.content.Context
import android.graphics.Typeface
import android.os.Build
import android.provider.Settings
import android.util.TypedValue

/**
 * Text colours, type and motion, taken from Kumori on the Apple TV (`TVTokens`, `TVPanels`) so
 * the two screens look like one product: true black, clear glass, white and grey text.
 */
object Look {
    const val primary = 0xFFFFFFFF.toInt()
    /** 11.6:1 on black. */
    const val secondary = 0xFFC5C5C5.toInt()
    /** 7.1:1 on black. Never lower than this for text. */
    const val tertiary = 0xFF9A9A9A.toInt()

    lateinit var regular: Typeface; private set
    lateinit var bold: Typeface; private set

    /** False when the owner turned animations off in Android's settings. Everything then holds still. */
    var motion = true; private set

    fun load(context: Context) {
        regular = Typeface.createFromAsset(context.assets, "inter_medium.ttf")
        bold = Typeface.createFromAsset(context.assets, "inter_semibold.ttf")
        readMotion(context)
    }

    /** Reads the setting again. It can only change while another app is in front. */
    fun readMotion(context: Context) {
        motion = if (Build.VERSION.SDK_INT >= 26) ValueAnimator.areAnimatorsEnabled()
            else Settings.Global.getFloat(context.contentResolver, Settings.Global.ANIMATOR_DURATION_SCALE, 1f) != 0f
    }

    fun dp(context: Context, v: Float) = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, context.resources.displayMetrics)

    fun mix(a: Int, b: Int, t: Float): Int {
        val k = t.coerceIn(0f, 1f)
        fun ch(shift: Int) = (((a shr shift) and 0xFF) + (((b shr shift) and 0xFF) - ((a shr shift) and 0xFF)) * k).toInt()
        return (ch(24) shl 24) or (ch(16) shl 16) or (ch(8) shl 8) or ch(0)
    }

    fun alpha(c: Int, a: Float) = (c and 0x00FFFFFF) or ((((c ushr 24) * a.coerceIn(0f, 1f)).toInt()) shl 24)
}
