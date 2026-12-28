package app.kumori.link.ui

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.view.View
import kotlin.math.exp
import kotlin.random.Random

/**
 * What lies behind everything: Kumori's own background, two soft lights of a warm grey over
 * black. It is worked out once, small, and moves as one piece when the controller leans, so it
 * costs next to nothing.
 */
class AmbientView(context: Context) : View(context) {
    private companion object {
        const val W = 480; const val H = 270
        /** How much larger than the screen it is drawn, for the room to move. */
        const val SPARE = 1.12f
    }

    private val paint = Paint(Paint.FILTER_BITMAP_FLAG or Paint.DITHER_FLAG)
    private val at = RectF()
    private var lights: Bitmap? = null

    init { importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO }

    /** The same two lights as `ambient.frag`, held where the controller stands and beside the words. */
    private fun draw(tall: Boolean) = Bitmap.createBitmap(W, H, Bitmap.Config.ARGB_8888).also { bmp ->
        val px = IntArray(W * H)
        val rnd = Random(7)
        fun spot(x: Float, y: Float, w: Float, h: Float) = exp(-0.5f * (x * x / (w * w) + y * y / (h * h)))
        for (j in 0 until H) for (i in 0 until W) {
            val u = (i + 0.5f) / W; val v = (j + 0.5f) / H
            val a = if (tall) 0.85f * spot(u - 0.62f, v - 0.30f, 0.34f, 0.17f) else 0.85f * spot(u - 0.68f, v - 0.40f, 0.17f, 0.32f)
            val b = if (tall) 0.35f * spot(u - 0.18f, v - 0.70f, 0.30f, 0.14f) else 0.35f * spot(u - 0.16f, v - 0.66f, 0.15f, 0.24f)
            val k = 1 - (1 - a) * (1 - b)
            // Finer than one step of eight bits, so the slope shows no bands.
            val n = rnd.nextFloat()
            fun ch(c: Float) = ((c * k + 0.004f) * 255 + n).toInt().coerceIn(0, 255)
            px[j * W + i] = (0xFF shl 24) or (ch(0.216f) shl 16) or (ch(0.192f) shl 8) or ch(0.196f)
        }
        bmp.setPixels(px, 0, W, 0, 0, W, H)
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        val dx = w * (SPARE - 1) / 2; val dy = h * (SPARE - 1) / 2
        at.set(-dx, -dy, w + dx, h + dy)
        if (lights == null || (w > h) != (oldw > oldh)) lights = if (w > 0 && h > 0) draw(tall = h > w) else null
    }

    override fun onDraw(c: Canvas) { lights?.let { c.drawBitmap(it, null, at, paint) } }
}
