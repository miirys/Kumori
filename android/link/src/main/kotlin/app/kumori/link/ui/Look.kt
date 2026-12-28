package app.kumori.link.ui

import android.animation.ValueAnimator
import android.content.Context
import android.graphics.Typeface
import android.os.Build
import android.provider.Settings
import android.util.TypedValue
import android.view.View
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * Colours, type and sizes, the same as Kumori's own (`pc/qml/Theme.qml`, `TVTokens`), at half
 * their numbers: Kumori lays out for a screen 1080 points high, Android's TVs are 540 high.
 */
object Look {
    const val canvas = 0xFF010101.toInt()
    const val primary = 0xFFFFFFFF.toInt()
    /** 11.6:1 on black. */
    const val secondary = 0xFFC5C5C5.toInt()
    /** 7.1:1 on black. Never lower than this for text. */
    const val tertiary = 0xFF9A9A9A.toInt()
    /** Text on a white platter. */
    const val ink = 0xFF121212.toInt()
    const val platter = 0xFFF4F4F4.toInt()
    /** What a list lies on, and the row of it that is chosen. */
    const val grouped = 0x0FFFFFFF
    const val chosen = 0x24FFFFFF

    const val SAFE_X = 40f
    const val SAFE_Y = 30f

    lateinit var medium: Typeface; private set
    lateinit var bold: Typeface; private set
    lateinit var display: Typeface; private set

    /** False when the owner turned animations off in Android's settings. Everything then holds still. */
    var motion = true; private set

    fun load(context: Context) {
        fun font(name: String) = Typeface.createFromAsset(context.assets, "$name.ttf")
        medium = font("KumoriText-Medium")
        bold = font("KumoriText-SemiBold")
        display = font("KumoriDisplay-SemiBold")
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

fun View.dp(v: Float) = Look.dp(context, v)
fun View.dpi(v: Float) = Look.dp(context, v).toInt()

/**
 * A value on a spring, told the way Apple tells it: how long it takes, and how much of a bounce is
 * left (1 is none). A new goal keeps the speed it has, so nothing ever starts over. It is worked
 * out exactly for any step, so a late frame lands where an even one would have.
 */
class Spring(var value: Float = 0f, var response: Float = 0.4f, var damping: Float = 1f, private val near: Float = 0.002f) {
    var to = value
    var speed = 0f; private set
    val moving get() = value != to || speed != 0f

    fun snap(v: Float) { value = v; to = v; speed = 0f }
    fun push(by: Float) { speed += by }

    /** On by [dt] seconds. Says whether it is still on its way. */
    fun step(dt: Float): Boolean {
        if (!moving) return false
        if (!Look.motion) { snap(to); return false }
        val w = (2 * PI / response).toFloat()
        val x = value - to
        if (damping >= 1f) {
            val b = speed + w * x
            val e = exp(-w * dt)
            value = to + (x + b * dt) * e
            speed = (b - w * (x + b * dt)) * e
        } else {
            val d = w * sqrt(1 - damping * damping)
            val e = exp(-damping * w * dt)
            val b = (speed + damping * w * x) / d
            val c = cos(d * dt); val s = sin(d * dt)
            value = to + e * (x * c + b * s)
            speed = e * ((b * d - damping * w * x) * c - (x * d + damping * w * b) * s)
        }
        if (abs(value - to) < near && abs(speed) < near * 10) snap(to)
        return true
    }
}
