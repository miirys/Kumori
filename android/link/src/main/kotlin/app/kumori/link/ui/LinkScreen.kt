package app.kumori.link.ui

import android.animation.ValueAnimator
import android.annotation.SuppressLint
import android.content.Context
import android.content.res.Configuration
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.os.SystemClock
import android.graphics.text.LineBreaker
import android.text.TextUtils
import android.util.TypedValue
import android.view.Choreographer
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.animation.DecelerateInterpolator
import android.view.animation.PathInterpolator
import android.widget.LinearLayout
import android.widget.TextView
import app.kumori.link.BuildConfig
import app.kumori.link.Link
import app.kumori.link.LogServer
import app.kumori.link.Pad
import app.kumori.link.PadView
import app.kumori.link.Relay
import app.kumori.link.plain
import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.exp
import kotlin.math.min
import kotlin.math.sin

fun View.dp(v: Float) = Look.dp(context, v)
fun View.dpi(v: Float) = Look.dp(context, v).toInt()

/** One line of text that can change with a short cross-fade. */
@SuppressLint("AppCompatCustomView", "ViewConstructor")
class Label(context: Context, size: Float, color: Int, bold: Boolean = false) : TextView(context) {
    init {
        setTextSize(TypedValue.COMPLEX_UNIT_SP, size)
        setTextColor(color)
        typeface = if (bold) Look.bold else Look.regular
        includeFontPadding = false
        isSingleLine = true
        ellipsize = TextUtils.TruncateAt.END
    }

    /** What the label says, or is on its way to saying. */
    private var wanted = ""

    fun say(value: String) {
        // Compared with where the fade is going, not with what is on screen: the same text
        // asked for twice must not start the fade over, and going back halfway must go back.
        if (wanted == value) return
        wanted = value
        animate().cancel()
        if (!Look.motion || !isLaidOut) { text = value; alpha = 1f; return }
        animate().alpha(0f).setDuration(120).withEndAction {
            text = wanted
            animate().alpha(1f).setDuration(220).setInterpolator(DecelerateInterpolator()).start()
        }.start()
    }
}

/**
 * Everything on screen. The activity hands it controllers and connection readings; it never
 * touches input or the network itself.
 *
 * One controller at a time, large, under a light, with its name above it, the way Apple shows
 * a product. With more than one, a glass switcher along the bottom shows who's playing, and
 * the stage follows whoever plays. The connection sits in a glass capsule in the top corner.
 * Instructions appear only while something needs doing.
 */
@SuppressLint("ViewConstructor")
class LinkScreen(context: Context) : ViewGroup(context), Choreographer.FrameCallback {
    private val stage = StageView(context)
    private val pad = PadView(context)
    private val reflection = Reflection(context, pad)
    private val title = Label(context, 30f, Look.primary, bold = true).apply { gravity = Gravity.CENTER; letterSpacing = -0.015f }
    private val subtitle = Label(context, 17f, Look.secondary).apply { gravity = Gravity.CENTER }
    private val hint = Label(context, 15f, Look.tertiary).apply {
        // Long, and with large text too long for one line. It ends with the name to look for.
        gravity = Gravity.CENTER; isSingleLine = false; maxLines = 2
        breakStrategy = LineBreaker.BREAK_STRATEGY_BALANCED
    }
    private val status = StatusPill(context, stage)
    private val switcher = PlayerSwitcher(context, stage)

    private val pads = LinkedHashMap<Int, Pad>()
    /** Each controller's buttons the last time it was shown, to tell a new press from a held one. */
    private val held = HashMap<Int, Int>()
    private var shown: Pad? = null
    private var focused = true
    private var connected = false
    private var ip: String? = null
    private var announced: String? = null
    private var infoUntil = 0L
    /** The most room the hint has needed. Kept, so the controller doesn't grow when it fades out. */
    private var hintRoom = 0

    // Motion.
    private var tiltX = 0f; private var tiltY = 0f; private var lift = 0f
    private var energy = 0f
    private var lastFrame = 0L
    /** When the controller on stage was last used at all. */
    private var lastInput = System.nanoTime() - 10_000_000_000L
    private var frame = 0
    private var visible = false
    private var running = false
    private var swapping = false
    private val born = System.nanoTime()

    init {
        addView(stage); addView(reflection); addView(pad)
        addView(title); addView(subtitle); addView(hint); addView(status); addView(switcher)
        clipChildren = false
        switcher.visibility = View.GONE
        pad.cameraDistance = 14000f * resources.displayMetrics.density
        reflection.cameraDistance = pad.cameraDistance
        refreshTitle()
    }

    // Layout.

    override fun onMeasure(wSpec: Int, hSpec: Int) {
        val w = MeasureSpec.getSize(wSpec); val h = MeasureSpec.getSize(hSpec)
        setMeasuredDimension(w, h)
        fun exact(v: View, cw: Int, ch: Int) = v.measure(MeasureSpec.makeMeasureSpec(cw, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(ch, MeasureSpec.EXACTLY))
        fun loose(v: View, maxW: Int) = v.measure(MeasureSpec.makeMeasureSpec(maxW, MeasureSpec.AT_MOST), MeasureSpec.makeMeasureSpec(h, MeasureSpec.AT_MOST))
        exact(stage, w, h)
        val wide = w - dpi(112f)
        loose(status, w / 2)
        loose(title, wide); loose(subtitle, wide); loose(hint, wide); loose(switcher, wide)
        // The controller gets the room between the text above it and the hint and switcher
        // below, whether those show right now or not.
        hintRoom = maxOf(hintRoom, hint.measuredHeight)
        val above = dpi(34f + 14f + 8f + 22f) + status.measuredHeight + title.measuredHeight + subtitle.measuredHeight
        val below = dpi(30f + 18f) + switcher.height() + hintRoom
        val ph = min(min(h * 0.46f, w * 0.42f * 74f / 102f), (h - above - below).coerceAtLeast(0) / PadView.STANDS_AT).toInt()
        val pw = (ph * 102f / 74f).toInt()
        exact(pad, pw, ph); exact(reflection, pw, ph)
    }

    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        val w = r - l; val h = b - t
        val sx = dpi(56f); val top = dpi(34f)
        fun place(v: View, x: Int, y: Int) = v.layout(x, y, x + v.measuredWidth, y + v.measuredHeight)
        place(stage, 0, 0)
        place(status, w - sx - status.measuredWidth, top)
        val ty = top + status.measuredHeight + dpi(14f)
        place(title, (w - title.measuredWidth) / 2, ty)
        place(subtitle, (w - subtitle.measuredWidth) / 2, ty + title.measuredHeight + dpi(8f))
        val py = subtitle.bottom + dpi(22f)
        place(pad, (w - pad.measuredWidth) / 2, py)
        // The reflection is the controller flipped about the line where it meets the floor.
        val floor = py + pad.floorY
        place(reflection, pad.left, (2 * floor - pad.bottom).toInt())
        reflection.pivotY = 0f
        if (abs(stage.horizon - floor / h) > 0.001f) {
            stage.horizon = floor / h
            status.invalidate(); switcher.invalidate()
        }
        val bottom = h - dpi(30f)
        place(switcher, (w - switcher.measuredWidth) / 2, bottom - switcher.measuredHeight)
        val hy = if (switcher.visibility == View.VISIBLE) switcher.top - dpi(18f) - hint.measuredHeight else bottom - hint.measuredHeight - dpi(6f)
        place(hint, (w - hint.measuredWidth) / 2, hy)
    }

    // What's shown.

    /** Adds the pad the first time, then shows its latest state. */
    fun show(p: Pad, focused: Boolean) {
        val fresh = pads.put(p.deviceId, p) == null
        if (fresh) {
            switcher.set(pads.values.sortedBy { it.slot })
            refreshSwitcher()
        }
        setFocused(focused)
        val pressed = p.buttons and (held.put(p.deviceId, p.buttons) ?: 0).inv() != 0
        // The stage follows whoever plays. While two people play at once it stays with the one
        // it has until they stop: going back and forth with every press showed neither.
        val idle = System.nanoTime() - lastInput > 1_500_000_000L
        if (shown == null || (shown !== p && pressed && idle)) swap(p)
        if (shown === p) {
            if (pad.pressedSinceLast()) energy = min(1f, energy + 0.35f)
            if (pressed || !p.resting) lastInput = System.nanoTime()
        }
        wake()
    }

    fun remove(deviceId: Int) {
        val gone = pads.remove(deviceId) ?: return
        held.remove(deviceId)
        switcher.set(pads.values.sortedBy { it.slot })
        refreshSwitcher()
        if (shown === gone) swap(pads.values.minByOrNull { it.slot })
    }

    private fun refreshSwitcher() {
        val want = pads.size > 1
        if (want == (switcher.visibility == View.VISIBLE)) return
        switcher.visibility = if (want) View.VISIBLE else View.GONE
        switcher.animate().cancel()
        switcher.alpha = 1f; switcher.translationY = 0f
        if (want && Look.motion) {
            switcher.alpha = 0f; switcher.translationY = dp(14f)
            switcher.animate().alpha(1f).translationY(0f).setDuration(380).setInterpolator(DecelerateInterpolator()).start()
        }
        requestLayout()
    }

    /** Puts [p] on the stage, fading the last one out and this one in. */
    private fun swap(p: Pad?) {
        if (shown === p) return
        shown = p
        switcher.select(p?.deviceId)
        refreshTitle()
        pad.animate().cancel()
        wake()
        if (!Look.motion || !isLaidOut) { pad.pad = p; settle(); return }
        swapping = true
        pad.animate().alpha(0f).scaleX(0.97f).scaleY(0.97f).setDuration(140).withEndAction {
            pad.pad = shown
            pad.animate().alpha(padAlpha()).scaleX(1f).scaleY(1f).setDuration(320).setInterpolator(PathInterpolator(0.2f, 0f, 0f, 1f))
                .withEndAction(::settle).start()
        }.start()
    }

    private fun settle() {
        swapping = false
        pad.scaleX = 1f; pad.scaleY = 1f
        pad.alpha = padAlpha()
        wake()
    }

    private val paused get() = !focused && shown?.usb == false
    private fun padAlpha() = if (paused) 0.45f else 1f

    private fun setFocused(now: Boolean) {
        if (focused == now) return
        focused = now
        refreshTitle()
        if (!swapping) pad.alpha = padAlpha()
        wake()
    }

    private fun refreshTitle() {
        val p = shown
        title.say(if (p == null) "No Controller" else p.name.trim().ifEmpty { "Controller" })
        subtitle.say(when {
            p == null -> "Turn on a controller, or press any of its buttons."
            paused -> "Player ${p.slot + 1}, paused"
            else -> "Player ${p.slot + 1}"
        })
    }

    private val endInfo = Runnable { refreshHint() }

    /** Shows the version and the log page address for a few seconds. Menu on the remote, or a tap. */
    fun info() {
        infoUntil = SystemClock.uptimeMillis() + INFO_MS
        refreshHint()
        removeCallbacks(endInfo)
        postDelayed(endInfo, INFO_MS)
    }

    /** The connection, from the relay's latest reading. */
    fun status(s: Relay.Stats, ip: String?, focused: Boolean) {
        this.ip = ip
        announced = s.announced
        setFocused(focused)
        connected = s.connected && ip != null
        when {
            ip == null -> status.set("No Network", null, false)
            !focused -> status.set("Paused", null, false)
            s.connected -> status.set(s.subscriberName ?: "Apple TV",
                s.rttMs?.let { (if (it < 10) "%.1f ms" else "%.0f ms").plain(it) }, true)
            else -> status.set("Not Connected", null, false)
        }
        refreshHint()
    }

    private fun refreshHint() = hint.say(when {
        SystemClock.uptimeMillis() < infoUntil -> "Kumori Link ${BuildConfig.VERSION_NAME}" + (ip?.let { ". Logs at http://$it:${LogServer.PORT}" } ?: "")
        ip == null -> "Connect this box to the same network as your Apple TV."
        !connected -> "On Apple TV, open Kumori, go to Settings, then Controllers, and choose “${announced ?: Link.name}”."
        else -> ""
    })

    // Motion: one frame callback moves the controller, its light and its reflection together.
    // It runs only while the screen can be seen.

    override fun onWindowVisibilityChanged(visibility: Int) {
        super.onWindowVisibilityChanged(visibility)
        visible = visibility == View.VISIBLE
        if (visible) { Look.readMotion(context); wake() } else sleep()
    }

    override fun onDetachedFromWindow() {
        visible = false
        sleep()
        removeCallbacks(endInfo)
        super.onDetachedFromWindow()
    }

    private fun wake() {
        if (!visible || running) return
        running = true
        lastFrame = 0
        Choreographer.getInstance().postFrameCallback(this)
    }

    private fun sleep() {
        running = false
        Choreographer.getInstance().removeFrameCallback(this)
    }

    override fun doFrame(now: Long) {
        if (!running) return
        val dt = if (lastFrame == 0L) 0.016f else ((now - lastFrame) / 1e9f).coerceIn(0f, 0.1f)
        lastFrame = now
        frame++
        val motion = Look.motion
        val moving = pad.step(dt)

        // Left alone for a few seconds, the controller turns slowly under the light. A stick
        // held still sends nothing new, but it isn't left alone.
        if (shown?.resting == false) lastInput = now
        val t = (now - born) / 1e9f
        val rest = if (shown == null) 1f else ((now - lastInput) / 1e9f - 3f).coerceIn(0f, 1.5f) / 1.5f
        if (motion) {
            val ty = pad.leftX * 10f * (1f - rest) + rest * 7f * sin(t * 0.42f)
            val tx = -pad.leftY * 7f * (1f - rest) + rest * 3f * sin(t * 0.29f + 1.1f)
            val ly = rest * dp(4f) * sin(t * 0.7f)
            val k = 1f - exp(-dt / 0.14f)
            tiltY += (ty - tiltY) * k; tiltX += (tx - tiltX) * k; lift += (ly - lift) * k
            energy *= exp(-dt / 0.6f)
            if (energy < 0.005f) energy = 0f
        } else {
            tiltY = 0f; tiltX = 0f; lift = 0f; energy = 0f
        }
        stage.energy = energy

        pad.rotationY = tiltY; pad.rotationX = tiltX; pad.translationY = -lift
        reflection.rotationY = tiltY; reflection.rotationX = -tiltX; reflection.translationY = lift
        reflection.scaleX = pad.scaleX; reflection.scaleY = pad.scaleY; reflection.alpha = pad.alpha
        // Turning costs next to nothing; drawing the controller, its reflection and the glass
        // again does. The light on them drifts too slowly while idle to need that every frame.
        if (moving || rest == 0f || frame % 4 == 0) light(moving)

        // Without motion there is nothing to do until the next press.
        if (motion || moving || swapping) Choreographer.getInstance().postFrameCallback(this) else running = false
    }

    private fun light(redraw: Boolean) {
        val x = tiltY / 10f; val y = tiltX / 7f
        if (!redraw && abs(x - pad.lightX) + abs(y - pad.lightY) < 0.002f) return
        pad.lightX = x; pad.lightY = y
        Lighting.angle = -90f - tiltY * 4f
        pad.invalidate(); reflection.invalidate()
    }

    companion object {
        private const val INFO_MS = 8000L
        /** The height everything here is laid out for: a TV's. */
        private const val TV_HEIGHT = 540f

        /** [context], with everything smaller on a screen with less height than a TV, like a phone's. */
        fun fit(context: Context): Context {
            val c = context.resources.configuration
            val scale = min(1f, c.screenHeightDp / TV_HEIGHT)
            if (scale > 0.9f) return context
            return context.createConfigurationContext(Configuration(c).apply { densityDpi = (c.densityDpi * scale).toInt() })
        }
    }
}

/** The small Apple TV mark beside the connection status. */
class TvGlyph(context: Context) : View(context) {
    var on = false
        set(v) { if (field != v) { field = v; invalidate() } }
    private val p = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND }
    private val r = RectF()

    override fun onDraw(c: Canvas) {
        val w = width.toFloat(); val h = height.toFloat()
        p.color = if (on) Look.primary else Look.tertiary
        p.strokeWidth = dp(1.6f)
        r.set(p.strokeWidth, h * 0.12f, w - p.strokeWidth, h * 0.72f)
        c.drawRoundRect(r, dp(2.5f), dp(2.5f), p)
        c.drawLine(w * 0.32f, h * 0.9f, w * 0.68f, h * 0.9f, p)
    }
}

/** The connection, top right: the Apple TV mark, its name and the delay, on glass. */
class StatusPill(context: Context, stage: StageView) : GlassCapsule(context, stage) {
    private val glyph = TvGlyph(context)
    private val name = Label(context, 16f, Look.primary, bold = true).apply { maxWidth = (textSize * 15f).toInt() }
    // Digits of one width, so the glass doesn't twitch with every reading.
    private val delay = Label(context, 16f, Look.tertiary).apply { fontFeatureSettings = "tnum" }
    private val row = LinearLayout(context).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }

    init {
        row.addView(glyph, LinearLayout.LayoutParams(dpi(20f), dpi(18f)).apply { marginEnd = dpi(10f) })
        row.addView(name)
        row.addView(delay, LinearLayout.LayoutParams(-2, -2).apply { marginStart = dpi(8f) })
        addView(row, LayoutParams(-2, -2, Gravity.CENTER_VERTICAL))
        setPadding(dpi(18f), 0, dpi(20f), 0)
        minimumHeight = dpi(46f)
    }

    override fun onMeasure(wSpec: Int, hSpec: Int) {
        super.onMeasure(wSpec, MeasureSpec.makeMeasureSpec(dpi(46f), MeasureSpec.EXACTLY))
    }

    fun set(label: String, ms: String?, on: Boolean) {
        glyph.on = on
        name.setTextColor(if (on) Look.primary else Look.secondary)
        if (name.text.toString() != label || (delay.visibility == View.VISIBLE) != (ms != null)) morph()
        if (name.text.toString() != label) name.text = label
        if (ms == null) delay.visibility = View.GONE else {
            delay.visibility = View.VISIBLE
            if (delay.text.toString() != ms) delay.text = ms
        }
    }

    private var anim: ValueAnimator? = null
    /** The width it had, on screen, when the text changed. Negative when there is nothing to stretch from. */
    private var fromW = -1f

    private fun morph() { if (Look.motion && isLaidOut) fromW = width * scaleX }

    /**
     * When the text changes width, the glass stretches to it rather than jumping. The text
     * itself keeps its shape and fades in as the glass makes room.
     */
    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        super.onLayout(changed, l, t, r, b)
        val from = fromW
        fromW = -1f
        val to = (r - l).toFloat()
        if (from <= 0f || to <= 0f || from == to) return
        anim?.cancel()
        pivotX = to
        row.pivotX = row.width.toFloat()
        fun stretch(s: Float) { scaleX = s; row.scaleX = 1f / s }
        stretch(from / to)
        row.alpha = 0f
        anim = ValueAnimator.ofFloat(0f, 1f).apply {
            duration = 420
            val ease = PathInterpolator(0.3f, 1.25f, 0.4f, 1f)
            addUpdateListener {
                val f = it.animatedFraction
                stretch(from / to + (1f - from / to) * ease.getInterpolation(f))
                row.alpha = f
            }
            start()
        }
    }

    override fun onDetachedFromWindow() { anim?.cancel(); super.onDetachedFromWindow() }
}

/**
 * Who's playing, along the bottom, once there's more than one controller. The current one sits
 * under a brighter drop of glass that slides across when the stage moves to another player,
 * stretching a little on the way.
 */
class PlayerSwitcher(context: Context, stage: StageView) : GlassCapsule(context, stage) {
    private val row = LinearLayout(context).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
    private val ids = ArrayList<Int>()
    private var selected: Int? = null
    private var dropL = 0f; private var dropR = 0f
    private var anim: ValueAnimator? = null
    private val drop = Paint(Paint.ANTI_ALIAS_FLAG)
    private val r = RectF()

    init {
        addView(row, LayoutParams(-2, -1))
        setPadding(dpi(6f), dpi(6f), dpi(6f), dpi(6f))
    }

    /** Its height, also while it isn't there. */
    fun height() = dpi(54f)

    override fun onMeasure(wSpec: Int, hSpec: Int) {
        super.onMeasure(wSpec, MeasureSpec.makeMeasureSpec(height(), MeasureSpec.EXACTLY))
    }

    fun set(list: List<Pad>) {
        row.removeAllViews(); ids.clear()
        // Two words of each name, or one when four long ones would leave the last no room.
        val room = resources.displayMetrics.widthPixels - dpi(112f + 12f)
        var names = list.map { short(it.name, 2) }
        if (names.sumOf { width(it) } > room) names = list.map { short(it.name, 1) }
        for ((i, p) in list.withIndex()) {
            ids += p.deviceId
            val seg = LinearLayout(context).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL; setPadding(dpi(18f), 0, dpi(20f), 0) }
            seg.addView(Label(context, 15f, Look.primary, bold = true).apply { text = "${p.slot + 1}" }, LinearLayout.LayoutParams(-2, -2).apply { marginEnd = dpi(9f) })
            seg.addView(Label(context, 15f, Look.secondary).apply { text = names[i]; maxWidth = longest(textSize) })
            row.addView(seg, LinearLayout.LayoutParams(-2, -1))
        }
        // The names move, so the drop goes straight to its place once they are laid out.
        anim?.cancel()
        requestLayout()
    }

    private fun longest(textSize: Float) = (textSize * 9.5f).toInt()

    /** The room one player takes: the number, the name and the space around them. */
    private fun width(name: String): Int {
        val number = Label(context, 15f, Look.primary, bold = true).paint
        val text = Label(context, 15f, Look.secondary).paint
        return dpi(18f + 9f + 20f) + ceil(number.measureText("4")).toInt() + min(ceil(text.measureText(name)).toInt(), longest(text.textSize))
    }

    /** "Xbox Wireless Controller (USB)" is "Xbox", "8BitDo Ultimate 2.4G" is "8BitDo Ultimate". */
    private fun short(name: String, most: Int): String {
        val words = name.replace(filler, " ").trim().split(Regex("\\s+")).filter { it.isNotEmpty() }
        return when (val s = words.take(most).joinToString(" ")) {
            "" -> "Controller"
            // Nintendo's says nothing without the rest of its name.
            "Pro" -> "Pro Controller"
            else -> s
        }
    }
    private val filler = Regex("\\(USB\\)|\\b(wireless|controller|gamepad)\\b", RegexOption.IGNORE_CASE)

    fun select(id: Int?) {
        selected = id
        place(true)
    }

    override fun onDetachedFromWindow() { anim?.cancel(); super.onDetachedFromWindow() }

    private fun place(animate: Boolean) {
        val i = ids.indexOf(selected)
        for (k in 0 until row.childCount) {
            val seg = row.getChildAt(k) as LinearLayout
            (seg.getChildAt(1) as TextView).setTextColor(if (k == i) Look.primary else Look.tertiary)
            (seg.getChildAt(0) as TextView).setTextColor(if (k == i) Look.primary else Look.tertiary)
        }
        val seg = row.getChildAt(i) ?: return
        // Not laid out yet: [onLayout] places the drop.
        if (animate && isLayoutRequested) return
        val toL = row.left + seg.left.toFloat(); val toR = row.left + seg.right.toFloat()
        anim?.cancel()
        if (!animate || !Look.motion || dropR <= dropL) { dropL = toL; dropR = toR; invalidate(); return }
        val fromL = dropL; val fromR = dropR
        val right = toL > fromL
        anim = ValueAnimator.ofFloat(0f, 1f).apply {
            duration = 460
            interpolator = DecelerateInterpolator(1.6f)
            addUpdateListener {
                val f = it.animatedValue as Float
                // The leading edge goes first and the trailing edge follows, so the drop
                // stretches as it moves and gathers up when it arrives.
                val lead = 1f - (1f - f) * (1f - f)
                val trail = f * f * (3f - 2f * f)
                if (right) { dropR = fromR + (toR - fromR) * lead; dropL = fromL + (toL - fromL) * trail }
                else { dropL = fromL + (toL - fromL) * lead; dropR = fromR + (toR - fromR) * trail }
                invalidate()
            }
            start()
        }
    }

    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        super.onLayout(changed, l, t, r, b)
        if (anim?.isRunning != true) place(false)
    }

    override fun dispatchDraw(c: Canvas) {
        if (dropR > dropL) {
            r.set(dropL, paddingTop.toFloat(), dropR, (height - paddingBottom).toFloat())
            val rad = r.height() / 2
            drop.color = 0x26FFFFFF
            c.drawRoundRect(r, rad, rad, drop)
        }
        super.dispatchDraw(c)
    }
}
