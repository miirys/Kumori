package app.kumori.link

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BlurMaskFilter
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RadialGradient
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.SweepGradient
import android.view.View
import app.kumori.link.ui.Look
import app.kumori.link.ui.Spring
import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.min

/**
 * One controller, as it is held right now: what the Apple TV is being told, as it happens.
 *
 * A pressed button turns white and sinks. Sticks lean, triggers fill with how far they are
 * pulled, and the two short lights in the edge, the ones Kumori gives whatever has focus, run
 * round as it is played. PlayStation controllers have their own shape and symbols.
 *
 * What doesn't change is drawn once into a picture. With no pad only that shows, nearly dark.
 *
 * [step] moves everything on, once a frame. Drawing moves nothing.
 */
class PadView(context: Context) : View(context) {
    var pad: Pad? = null
        set(value) {
            if (field === value) return
            field = value
            val ps = value != null && (value.vendor == 0x054c || value.name.contains("DualSense", true) || value.name.contains("DualShock", true))
            val look = if (ps) PLAYSTATION else XBOX
            if (look !== form) { form = look; shape() }
            snap = true
            invalidate()
        }

    /** How far the controller is turned, -1 to 1 each way. The light on it goes the other way. */
    var turnX = 0f
    var turnY = 0f

    /** Where things sit, in a drawing 100 wide. Triggers and bumpers rise above it. */
    private class Form(
        val body: Path, val lsx: Float, val lsy: Float, val rsx: Float, val rsy: Float,
        val dx: Float, val dy: Float, val fx: Float, val fy: Float,
        val viewX: Float, val viewY: Float, val homeX: Float, val homeY: Float, val touchpad: Boolean,
        val bumper: Path, val trigger: Path,
    )

    companion object {
        private const val UX0 = -4f; private const val UY0 = -3f; private const val UW = 108f; private const val UH = 76f
        /** Its shape, wide by high. */
        const val ASPECT = UW / UH

        private val BITS = intArrayOf(Btn.A, Btn.B, Btn.X, Btn.Y, Btn.UP, Btn.DOWN, Btn.LEFT, Btn.RIGHT,
            Btn.LB, Btn.RB, Btn.BACK, Btn.START, Btn.GUIDE, Btn.LS, Btn.RS)
        private const val IA = 0; private const val IB = 1; private const val IX = 2; private const val IY = 3
        private const val IUP = 4; private const val IDOWN = 5; private const val ILEFT = 6; private const val IRIGHT = 7
        private const val ILB = 8; private const val IRB = 9; private const val IVIEW = 10; private const val IMENU = 11; private const val IGUIDE = 12
        private const val ILS = 13; private const val IRS = 14

        private const val FACE = 6.5f
        private const val WELL = 8.4f
        private const val CAP = 5.9f

        /** The right half of an outline, from the middle of the top to the middle of the foot, and its mirror. */
        private fun whole(right: Path.() -> Unit): Path {
            val half = Path().apply { moveTo(50f, 30f); right(); lineTo(50f, 30f); close() }
            val other = Path().also { half.transform(Matrix().apply { setScale(-1f, 1f, 50f, 0f) }, it) }
            return Path().apply { op(half, other, Path.Op.UNION) }
        }

        private val XBOX = Form(
            whole {
                lineTo(50f, 9.4f)
                cubicTo(58f, 9.4f, 63f, 8.6f, 68f, 7.4f)
                cubicTo(73f, 6.2f, 80f, 5.6f, 85f, 8.2f)
                cubicTo(90.5f, 11f, 93.2f, 17f, 95.4f, 24.5f)
                cubicTo(98.6f, 35.5f, 101.6f, 49f, 101.4f, 58f)
                cubicTo(101.2f, 66.5f, 96.6f, 70.6f, 91.6f, 69.4f)
                cubicTo(86.4f, 68.2f, 83.4f, 62.4f, 79.6f, 57.2f)
                cubicTo(76f, 52.4f, 71.6f, 50f, 65f, 49.8f)
                lineTo(50f, 49.8f)
            },
            lsx = 22.4f, lsy = 24.5f, rsx = 63.6f, rsy = 38.4f, dx = 36.4f, dy = 38.4f, fx = 77.6f, fy = 24.5f,
            viewX = 42.6f, viewY = 25f, homeX = 50f, homeY = 16f, touchpad = false,
            bumper = Path().apply {
                moveTo(7.6f, 15f); cubicTo(9f, 7.6f, 13.4f, 4.4f, 20f, 3.8f); cubicTo(28f, 3.2f, 35f, 4.4f, 40.4f, 6.6f)
                lineTo(41f, 14f); close()
            },
            trigger = Path().apply { moveTo(9.6f, 10f); cubicTo(10f, 2.6f, 13.4f, -0.4f, 20f, -0.8f); cubicTo(27.6f, -1.2f, 31.6f, 0f, 32.8f, 3.6f); lineTo(33.4f, 10f); close() },
        )

        private val PLAYSTATION = Form(
            whole {
                lineTo(50f, 8f)
                lineTo(68f, 8f)
                cubicTo(75f, 6.8f, 82f, 6.6f, 87f, 8.6f)
                cubicTo(92f, 10.8f, 94.2f, 15.5f, 95.8f, 22f)
                cubicTo(98.8f, 34f, 102.4f, 49f, 102f, 59f)
                cubicTo(101.7f, 67.4f, 97f, 71.6f, 92f, 70.2f)
                cubicTo(87.4f, 68.8f, 85.2f, 62.6f, 82.2f, 56.6f)
                cubicTo(80.2f, 52.6f, 77.6f, 51f, 73f, 51f)
                lineTo(50f, 51f)
            },
            lsx = 34f, lsy = 40.6f, rsx = 66f, rsy = 40.6f, dx = 19.6f, dy = 24.5f, fx = 80.4f, fy = 24.5f,
            viewX = 30.4f, viewY = 13.6f, homeX = 50f, homeY = 41f, touchpad = true,
            bumper = Path().apply {
                moveTo(7.6f, 15f); cubicTo(8.6f, 7.8f, 12.6f, 4.6f, 18.6f, 4.2f); cubicTo(24.6f, 3.9f, 28.6f, 4.4f, 31.4f, 5.8f)
                lineTo(32f, 14f); close()
            },
            trigger = Path().apply { moveTo(9.4f, 10f); cubicTo(9.6f, 2.6f, 12.8f, -0.8f, 18.6f, -1f); cubicTo(25f, -1.2f, 28.2f, 0.2f, 28.8f, 3.6f); lineTo(29f, 10f); close() },
        )
    }

    private var form = XBOX
    private var s = 1f
    private var ox = 0f
    private var oy = 0f
    private fun X(u: Float) = ox + (u - UX0) * s
    private fun Y(v: Float) = oy + (v - UY0) * s

    private val m = Matrix()
    private val mirror = Matrix().apply { setScale(-1f, 1f, 50f, 0f) }
    private val body = Path(); private val bl = Path(); private val br = Path(); private val tl = Path(); private val tr = Path()
    private val cross = Path(); private val glyph = Path()
    private val r = RectF()

    private val fill = Paint(Paint.ANTI_ALIAS_FLAG or Paint.DITHER_FLAG)
    private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND; strokeJoin = Paint.Join.ROUND }
    private val picture = Paint(Paint.FILTER_BITMAP_FLAG)
    private val lights = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE }
    private val letter = Paint(Paint.ANTI_ALIAS_FLAG).apply { textAlign = Paint.Align.CENTER }
    private var shell: Bitmap? = null
    private var key: Shader? = null
    private var cap: Shader? = null
    private var shoulder: Shader? = null
    private var round: SweepGradient? = null
    private val place = Matrix()

    // What is on screen, on its way to what the pad says.
    private val level = FloatArray(BITS.size)
    private var snap = true
    private var lx = 0f; private var ly = 0f; private var rx = 0f; private var ry = 0f
    private var lt = 0f; private var rt = 0f
    /** The lights in the edge: how bright, and how far round. */
    private val shine = Spring(0.4f, 0.5f, 1f)
    private val run = Spring(0f, 1.1f, 1f, near = 0.0005f)
    /** How present the controller is: hardly at all with none there. */
    private val there = Spring(0f, 0.7f, 1f)

    /** The left stick as drawn, so the screen can lean the controller with it. */
    val leanX get() = lx
    val leanY get() = ly
    val pulled get() = rt - lt

    init { importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO }

    /** Moves everything on by [dt] seconds. Says whether anything changed and needs drawing. */
    fun step(dt: Float): Boolean {
        val first = snap
        snap = false
        val still = first || !Look.motion
        val p = pad
        var changed = first
        // A tap shorter than a frame was held all the same.
        val held = if (p == null) 0 else (p.buttons or p.touched).also { p.touched = 0 }
        var pressed = false
        for (i in BITS.indices) {
            val to = if (held and BITS[i] != 0) 1f else 0f
            if (to > level[i] && level[i] < 0.05f) pressed = true
            // In at once, out a little slower.
            val next = follow(level[i], to, if (to > level[i]) 0.012f else 0.09f, dt, still)
            if (next != level[i]) { level[i] = next; changed = true }
        }
        fun near(shown: Float, to: Float): Float {
            val v = follow(shown, to, 0.022f, dt, still)
            if (v != shown) changed = true
            return v
        }
        lx = near(lx, p?.sentLx ?: 0f); ly = near(ly, p?.sentLy ?: 0f)
        rx = near(rx, p?.sentRx ?: 0f); ry = near(ry, p?.sentRy ?: 0f)
        lt = near(lt, (p?.ltByte() ?: 0) / 255f); rt = near(rt, (p?.rtByte() ?: 0) / 255f)
        there.to = if (p == null) 0f else 1f
        if (first && p != null && there.value < 0.02f) there.snap(if (Look.motion) 0.02f else 1f)
        shine.to = if (p == null) 0f else if (p.resting) 0.4f else 1f
        if (pressed && Look.motion) run.to += 0.09f
        for (spring in arrayOf(there, shine, run)) if (spring.moving) { spring.step(dt); changed = true }
        return changed
    }

    /** One step from [shown] toward [to], landing on it exactly once it is too close to see. */
    private fun follow(shown: Float, to: Float, tau: Float, dt: Float, still: Boolean): Float {
        if (still || shown == to) return to
        val v = shown + (to - shown) * (1f - exp(-dt / tau))
        return if (abs(to - v) > 0.003f) v else to
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) = shape()

    /** Everything that depends on the size or the form. */
    private fun shape() {
        if (width == 0 || height == 0) return
        s = min(width / UW, height / UH)
        ox = (width - UW * s) / 2f
        oy = (height - UH * s) / 2f
        m.setScale(s, s)
        m.postTranslate(ox - UX0 * s, oy - UY0 * s)
        fun at(src: Path, dst: Path, flip: Boolean = false) {
            dst.reset()
            if (flip) { val t = Path(); src.transform(mirror, t); t.transform(m, dst) } else src.transform(m, dst)
        }
        at(form.body, body)
        at(form.bumper, bl); at(form.bumper, br, true); at(form.trigger, tl); at(form.trigger, tr, true)
        at(Path().apply {
            val a = 2.45f; val l = 6.5f; val c = 1f
            addRoundRect(RectF(form.dx - a, form.dy - l, form.dx + a, form.dy + l), c, c, Path.Direction.CW)
            op(Path().apply { addRoundRect(RectF(form.dx - l, form.dy - a, form.dx + l, form.dy + a), c, c, Path.Direction.CW) }, Path.Op.UNION)
        }, cross)
        // Buttons and sticks are domes lit from above, one gradient each, moved to where it is needed.
        key = RadialGradient(-0.1f, -0.7f, 1.7f, intArrayOf(0xFF4B484B.toInt(), 0xFF29272A.toInt(), 0xFF171618.toInt()), floatArrayOf(0f, 0.5f, 1f), Shader.TileMode.CLAMP)
        cap = RadialGradient(0f, -0.75f, 1.7f, intArrayOf(0xFF5A575A.toInt(), 0xFF312F32.toInt(), 0xFF151416.toInt()), floatArrayOf(0f, 0.45f, 1f), Shader.TileMode.CLAMP)
        shoulder = LinearGradient(0f, Y(-1f), 0f, Y(11f), 0xFF454245.toInt(), 0xFF141315.toInt(), Shader.TileMode.CLAMP)
        round = SweepGradient(0f, 0f, intArrayOf(0, 0, -1, 0, 0, -1, 0, 0), floatArrayOf(0f, 0.03f, 0.105f, 0.18f, 0.53f, 0.605f, 0.68f, 1f))
        lights.shader = round
        lights.strokeWidth = 0.55f * s
        letter.typeface = Look.bold
        shell = paintShell()
        invalidate()
    }

    /** The shell with everything on it that never moves: seams, wells, the touchpad. */
    private fun paintShell(): Bitmap {
        val bmp = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
        val c = Canvas(bmp)
        val p = Paint(Paint.ANTI_ALIAS_FLAG or Paint.DITHER_FLAG)
        fun blur(u: Float) = BlurMaskFilter((u * s).coerceAtLeast(0.5f), BlurMaskFilter.Blur.NORMAL)

        // Lit from above, falling away toward the grips.
        p.shader = LinearGradient(0f, Y(6f), 0f, Y(70f), intArrayOf(0xFF343134.toInt(), 0xFF252326.toInt(), 0xFF171618.toInt(), 0xFF0E0D0F.toInt()), floatArrayOf(0f, 0.32f, 0.7f, 1f), Shader.TileMode.CLAMP)
        c.drawPath(body, p)
        c.save()
        c.clipPath(body)
        // The broad light on the face.
        p.shader = RadialGradient(0f, 0f, 1f, intArrayOf(0x30FFF6F2, 0x10FFF6F2, 0), floatArrayOf(0f, 0.5f, 1f), Shader.TileMode.CLAMP)
            .apply { setLocalMatrix(Matrix().apply { setScale(52f * s, 26f * s); postTranslate(X(50f), Y(12f)) }) }
        c.drawPaint(p)
        p.shader = null
        // Its edge is round: the top turns into the light and the foot out of it.
        p.style = Paint.Style.STROKE
        p.maskFilter = blur(1.5f)
        p.strokeWidth = 2.4f * s
        p.shader = LinearGradient(0f, Y(6f), 0f, Y(46f), 0x52FFF4F0, 0x00FFF4F0, Shader.TileMode.CLAMP)
        c.drawPath(body, p)
        p.maskFilter = blur(3f)
        p.strokeWidth = 6f * s
        p.shader = LinearGradient(0f, Y(26f), 0f, Y(66f), 0x00000000, 0xB0000000.toInt(), Shader.TileMode.CLAMP)
        c.drawPath(body, p)
        p.shader = null; p.maskFilter = null; p.style = Paint.Style.FILL

        if (form.touchpad) {
            val pad = Path().apply {
                moveTo(X(34.5f), Y(7f)); lineTo(X(65.5f), Y(7f)); lineTo(X(63.6f), Y(26f))
                quadTo(X(63.2f), Y(29f), X(60f), Y(29f)); lineTo(X(40f), Y(29f)); quadTo(X(36.8f), Y(29f), X(36.4f), Y(26f)); close()
            }
            p.color = 0x73000000; p.maskFilter = blur(0.7f); c.drawPath(pad, p); p.maskFilter = null; p.color = -1
            p.shader = LinearGradient(0f, Y(7f), 0f, Y(29f), 0xFF383538.toInt(), 0xFF242225.toInt(), Shader.TileMode.CLAMP)
            c.drawPath(pad, p); p.shader = null
        }

        // A dish round each stick and the cross, then the well the stick stands in.
        fun dish(u: Float, v: Float, rad: Float) {
            p.shader = RadialGradient(X(u), Y(v), rad * s, intArrayOf(0x66000000, 0x4D000000, 0x00000000), floatArrayOf(0f, 0.78f, 1f), Shader.TileMode.CLAMP)
            c.drawCircle(X(u), Y(v), rad * s, p)
            p.shader = null
        }
        fun well(u: Float, v: Float) {
            dish(u, v, WELL * 1.32f)
            // The far lip catches the light.
            p.color = 0x2EFFF4F0; p.maskFilter = blur(0.35f)
            c.drawCircle(X(u), Y(v) + 0.45f * s, WELL * s, p)
            p.maskFilter = null; p.color = -1
            p.shader = LinearGradient(0f, Y(v - WELL), 0f, Y(v + WELL), 0xFF030303.toInt(), 0xFF131214.toInt(), Shader.TileMode.CLAMP)
            c.drawCircle(X(u), Y(v), WELL * s, p)
            p.shader = null
        }
        well(form.lsx, form.lsy); well(form.rsx, form.rsy)
        dish(form.dx, form.dy, 10f)
        // Keys sit in the shell, not on it.
        p.color = 0x99000000.toInt(); p.maskFilter = blur(0.6f)
        for ((u, v) in listOf(form.fx to form.fy - FACE, form.fx - FACE to form.fy, form.fx + FACE to form.fy, form.fx to form.fy + FACE)) c.drawCircle(X(u), Y(v) + 0.3f * s, 4f * s, p)
        p.maskFilter = null
        c.restore()
        return bmp
    }

    override fun onDraw(c: Canvas) {
        val shell = shell ?: return
        val on = there.value.coerceIn(0f, 1f)
        val layer = if (on < 0.999f) c.saveLayerAlpha(0f, 0f, width.toFloat(), height.toFloat(), (255 * (0.34f + 0.66f * on)).toInt()) else 0

        trigger(c, tl, lt); trigger(c, tr, rt)
        bumper(c, bl, level[ILB]); bumper(c, br, level[IRB])
        c.drawBitmap(shell, 0f, 0f, picture)

        crossDraw(c)
        face(c)
        val side = 50f - (form.viewX - 50f)
        small(c, form.viewX, form.viewY, level[IVIEW], false)
        small(c, side, form.viewY, level[IMENU], true)
        home(c)
        stick(c, form.lsx, form.lsy, lx, ly, level[ILS])
        stick(c, form.rsx, form.rsy, rx, ry, level[IRS])

        // Two lights at opposite corners of the edge, fading out along it.
        val a = shine.value * on
        if (a > 0.01f) {
            place.setRotate(-176f + 360f * run.value - turnY * 14f)
            place.postScale(1f, 0.62f)
            place.postTranslate(X(50f), Y(36f))
            round?.setLocalMatrix(place)
            lights.alpha = (150 * a).toInt().coerceIn(0, 255)
            c.drawPath(body, lights)
        }
        if (on < 0.999f) c.restoreToCount(layer)
    }

    // Parts.

    private val lit = 0xFFF4F4F4.toInt()
    private fun ink(k: Float) = Look.mix(0xFFA6A3A5.toInt(), Look.ink, k)

    /** A round key: a dark dome that turns white and sinks as [k] goes to 1. */
    private fun dome(c: Canvas, cx: Float, cy: Float, rad: Float, k: Float, base: Shader?) {
        val rr = rad * (1f - 0.07f * k)
        place.setScale(rr, rr); place.postTranslate(cx, cy)
        base?.setLocalMatrix(place)
        fill.shader = base
        fill.alpha = 255
        c.drawCircle(cx, cy, rr, fill)
        fill.shader = null
        if (k > 0.004f) { fill.color = Look.alpha(lit, k); c.drawCircle(cx, cy, rr, fill) }
    }

    /** Fills from its foot as it is pulled, and gives way a little. */
    private fun trigger(c: Canvas, path: Path, v: Float) {
        c.save()
        c.translate(0f, 1.3f * s * v)
        fill.shader = shoulder; fill.alpha = 255
        c.drawPath(path, fill)
        fill.shader = null
        if (v > 0f) {
            fill.color = lit
            c.clipRect(0f, Y(5f - 6.4f * v), width.toFloat(), height.toFloat())
            c.drawPath(path, fill)
        }
        c.restore()
    }

    private fun bumper(c: Canvas, path: Path, k: Float) {
        c.save()
        c.translate(0f, 0.7f * s * k)
        // A dark seam between it and the trigger behind.
        line.shader = null; line.color = 0xFF020202.toInt(); line.strokeWidth = 0.9f * s
        c.drawPath(path, line)
        fill.shader = shoulder; fill.alpha = 255
        c.drawPath(path, fill)
        fill.shader = null
        if (k > 0.004f) { fill.color = Look.alpha(lit, k); c.drawPath(path, fill) }
        c.restore()
    }

    private fun stick(c: Canvas, u: Float, v: Float, x: Float, y: Float, k: Float) {
        // It stands up out of the shell, so it also moves against it as the controller turns.
        val travel = 3.1f * s
        val px = X(u) + x * travel + turnY * 0.8f * s; val py = Y(v) + y * travel - turnX * 0.8f * s
        val cr = CAP * s
        fill.shader = null
        fill.color = 0x73000000
        c.drawCircle(px - x * travel * 0.45f, py - y * travel * 0.45f + 1.3f * s, cr * 1.04f, fill)
        dome(c, px, py, cr, k, cap)
        // The dished top.
        fill.color = Look.alpha(if (k > 0.5f) 0xFF000000.toInt() else 0xFF050505.toInt(), if (k > 0.5f) 0.10f else 0.34f)
        c.drawCircle(px, py + 0.1f * s, cr * 0.72f, fill)
    }

    private fun crossDraw(c: Canvas) {
        val cx = X(form.dx); val cy = Y(form.dy)
        place.setScale(7f * s, 7f * s); place.postTranslate(cx, cy)
        key?.setLocalMatrix(place)
        fill.shader = key; fill.alpha = 255
        c.drawPath(cross, fill)
        fill.shader = null
        arm(c, cx, cy, 0f, level[IUP]); arm(c, cx, cy, 90f, level[IRIGHT]); arm(c, cx, cy, 180f, level[IDOWN]); arm(c, cx, cy, 270f, level[ILEFT])
    }

    private fun arm(c: Canvas, cx: Float, cy: Float, angle: Float, k: Float) {
        c.save()
        c.rotate(angle, cx, cy)
        if (k > 0.004f) {
            fill.color = Look.alpha(lit, k)
            r.set(cx - 2.45f * s, cy - 6.5f * s, cx + 2.45f * s, cy - 1.7f * s)
            c.drawRoundRect(r, s, s, fill)
        }
        fill.color = ink(k)
        val q = 0.85f * s; val y = cy - 4.4f * s
        glyph.rewind(); glyph.moveTo(cx, y - q * 0.8f); glyph.lineTo(cx + q, y + q * 0.7f); glyph.lineTo(cx - q, y + q * 0.7f); glyph.close()
        c.drawPath(glyph, fill)
        c.restore()
    }

    private fun face(c: Canvas) {
        one(c, IY, 0f, -FACE, "Y"); one(c, IX, -FACE, 0f, "X"); one(c, IB, FACE, 0f, "B"); one(c, IA, 0f, FACE, "A")
    }

    private fun one(c: Canvas, i: Int, du: Float, dv: Float, name: String) {
        val k = level[i]
        val cx = X(form.fx + du); val cy = Y(form.fy + dv)
        dome(c, cx, cy, 3.7f * s, k, key)
        val color = ink(k)
        if (!form.touchpad) {
            letter.textSize = 3.5f * s
            letter.color = color
            c.drawText(name, cx, cy + letter.textSize * 0.36f, letter)
            return
        }
        val g = 1.35f * s
        line.shader = null; line.color = color; line.strokeWidth = 0.5f * s
        when (i) {
            IY -> { glyph.rewind(); glyph.moveTo(cx, cy - g * 1.05f); glyph.lineTo(cx + g, cy + g * 0.72f); glyph.lineTo(cx - g, cy + g * 0.72f); glyph.close(); c.drawPath(glyph, line) }
            IB -> c.drawCircle(cx, cy, g, line)
            IA -> { c.drawLine(cx - g * 0.85f, cy - g * 0.85f, cx + g * 0.85f, cy + g * 0.85f, line); c.drawLine(cx - g * 0.85f, cy + g * 0.85f, cx + g * 0.85f, cy - g * 0.85f, line) }
            else -> c.drawRect(cx - g * 0.85f, cy - g * 0.85f, cx + g * 0.85f, cy + g * 0.85f, line)
        }
    }

    private fun small(c: Canvas, u: Float, v: Float, k: Float, menu: Boolean) {
        val cx = X(u); val cy = Y(v)
        if (form.touchpad) {
            // Two slim keys beside the touchpad.
            r.set(cx - 0.85f * s, cy - 2f * s, cx + 0.85f * s, cy + 2f * s)
            fill.shader = null
            fill.color = Look.mix(0xFF4A474A.toInt(), lit, k)
            c.drawRoundRect(r, 0.85f * s, 0.85f * s, fill)
            return
        }
        dome(c, cx, cy, 2.1f * s, k, key)
        line.shader = null; line.color = ink(k); line.strokeWidth = 0.36f * s
        val g = 0.85f * s
        if (menu) for (j in -1..1) c.drawLine(cx - g, cy + j * g * 0.72f, cx + g, cy + j * g * 0.72f, line)
        else {
            r.set(cx - g, cy - g * 0.9f, cx + g * 0.35f, cy + g * 0.25f); c.drawRoundRect(r, 0.2f * s, 0.2f * s, line)
            r.set(cx - g * 0.35f, cy - g * 0.25f, cx + g, cy + g * 0.9f); c.drawRoundRect(r, 0.2f * s, 0.2f * s, line)
        }
    }

    private fun home(c: Canvas) {
        val k = level[IGUIDE]
        val cx = X(form.homeX); val cy = Y(form.homeY)
        dome(c, cx, cy, (if (form.touchpad) 2.2f else 3.3f) * s, k, key)
        // Kumori's mark: a small cloud.
        fill.shader = null
        fill.color = ink(k)
        val g = (if (form.touchpad) 0.62f else 0.95f) * s
        c.drawCircle(cx - 0.9f * g, cy + 0.3f * g, 0.9f * g, fill)
        c.drawCircle(cx + 0.2f * g, cy - 0.3f * g, 1.2f * g, fill)
        c.drawCircle(cx + 1.2f * g, cy + 0.4f * g, 0.75f * g, fill)
        r.set(cx - 1.8f * g, cy + 0.2f * g, cx + 1.95f * g, cy + 1.15f * g)
        c.drawRoundRect(r, 0.5f * g, 0.5f * g, fill)
    }
}
