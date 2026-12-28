package app.kumori.link.ui

import android.annotation.SuppressLint
import android.content.Context
import android.content.res.Configuration
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.text.LineBreaker
import android.os.SystemClock
import android.text.TextUtils
import android.util.TypedValue
import android.view.Choreographer
import android.view.View
import android.view.ViewGroup
import android.widget.ScrollView
import android.widget.TextView
import app.kumori.link.BuildConfig
import app.kumori.link.Link
import app.kumori.link.LogServer
import app.kumori.link.Pad
import app.kumori.link.PadView
import app.kumori.link.Relay
import app.kumori.link.plain
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

/** Words that change softly: the old ones go, the new ones rise into their place. */
@SuppressLint("AppCompatCustomView", "ViewConstructor")
class Words(context: Context, size: Float, color: Int, face: android.graphics.Typeface = Look.medium, lines: Int = 1) : TextView(context) {
    private val shown = Spring(1f, 0.34f, 1f)
    /** What it says, or is on its way to saying. */
    private var wanted = ""

    init {
        setTextSize(TypedValue.COMPLEX_UNIT_SP, size)
        setTextColor(color)
        typeface = face
        includeFontPadding = false
        maxLines = lines
        if (lines > 1) breakStrategy = LineBreaker.BREAK_STRATEGY_BALANCED
        ellipsize = TextUtils.TruncateAt.END
    }

    /** Compared with where it is going, not with what is on screen: going back halfway goes back. */
    fun say(value: String) {
        if (wanted == value) return
        wanted = value
        if (!Look.motion || !isLaidOut || text.isEmpty()) { put(); shown.snap(if (Look.motion && isLaidOut && value.isNotEmpty()) 0f else 1f); shown.to = 1f; look(); return }
        shown.response = 0.18f
        shown.to = if (text.toString() == value) 1f else 0f
    }

    /** Says it at once. For a number that only counts. */
    fun now(value: String) { if (value != wanted) { wanted = value; if (shown.to == 1f) put() } }

    /** How much of it is to be seen, and how far it is from its place, for whoever holds it. */
    var dim = 1f
        set(v) { if (field != v) { field = v; look() } }
    var slide = 0f
        set(v) { if (field != v) { field = v; look() } }

    private fun put() { text = wanted; visibility = if (wanted.isEmpty()) GONE else VISIBLE }

    fun step(dt: Float): Boolean {
        val moving = shown.step(dt)
        if (shown.to == 0f && shown.value < 0.04f) { put(); shown.response = 0.42f; shown.to = 1f }
        if (moving) look()
        return moving || shown.moving
    }

    private fun look() {
        alpha = shown.value.coerceIn(0f, 1f) * dim
        translationY = slide + if (shown.to == 1f) (1 - shown.value) * dp(7f) else 0f
    }
}

/** The one thing to do about what the words say. A white platter once it has focus. */
@SuppressLint("AppCompatCustomView", "ViewConstructor")
class Step(context: Context) : TextView(context) {
    private val on = Spring(0f, 0.28f, 1f)
    private val rise = Spring(0f, 0.42f, 0.7f)
    private val back = Paint(Paint.ANTI_ALIAS_FLAG)
    private val r = RectF()

    init {
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 14.5f)
        setTextColor(Look.primary)
        typeface = Look.bold
        includeFontPadding = false
        gravity = android.view.Gravity.CENTER
        setPadding(dpi(20f), dpi(11f), dpi(20f), dpi(11f))
        minHeight = dpi(40f)
        isFocusable = true
        isClickable = true
        defaultFocusHighlightEnabled(false)
        visibility = GONE
    }

    private fun defaultFocusHighlightEnabled(on: Boolean) { if (android.os.Build.VERSION.SDK_INT >= 26) defaultFocusHighlightEnabled = on }

    fun step(dt: Float): Boolean {
        val focus = isFocused || isPressed
        on.to = if (focus) 1f else 0f
        rise.to = if (isPressed) 0f else on.to
        val a = on.step(dt); val b = rise.step(dt)
        if (a || b) { scaleX = 1 + 0.045f * rise.value; scaleY = scaleX; setTextColor(Look.mix(Look.primary, Look.ink, on.value)); invalidate() }
        return a || b || on.moving || rise.moving
    }

    override fun drawableStateChanged() { super.drawableStateChanged(); (parent?.parent?.parent as? LinkScreen)?.wake() }

    override fun onDraw(c: Canvas) {
        r.set(0f, 0f, width.toFloat(), height.toFloat())
        back.color = Look.mix(0x1AFFFFFF, Look.platter, on.value)
        c.drawRoundRect(r, height / 2f, height / 2f, back)
        super.onDraw(c)
    }
}

/**
 * Who is playing: one row for each controller on one quiet surface. A lighter patch marks the one
 * that is drawn, and slides when that changes, its leading edge first.
 */
@SuppressLint("ViewConstructor")
class Players(context: Context) : ViewGroup(context) {
    private class Row(val number: Words, val name: Words)

    private val rows = ArrayList<Row>()
    private var ids = listOf<Pair<Int, Int>>()
    private var names = listOf<String>()
    private var at = -1
    private val top = Spring(0f, 0.3f, 0.86f, near = 0.3f); private val foot = Spring(0f, 0.3f, 0.86f, near = 0.3f)
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val r = RectF()
    private var rowHeight = 0
    /** Where the names begin. */
    private var indent = 0

    init { setWillNotDraw(false); visibility = GONE }

    /** Says whether the rows are others than before. */
    fun set(pads: List<Pad>): Boolean {
        val now = pads.map { it.deviceId to it.slot }; val called = pads.map { short(it.name) }
        if (now == ids && called == names) return false
        ids = now; names = called
        removeAllViews(); rows.clear()
        for ((i, p) in pads.withIndex()) {
            val row = Row(Words(context, 15f, Look.tertiary, Look.bold), Words(context, 15f, Look.secondary, lines = 2))
            row.number.say("${p.slot + 1}"); row.name.say(called[i])
            row.name.contentDescription = "Player ${p.slot + 1}, ${called[i]}"
            row.number.importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
            addView(row.number); addView(row.name); rows += row
        }
        visibility = if (pads.isEmpty()) GONE else VISIBLE
        at = -1
        requestLayout()
        return true
    }

    fun select(id: Int?) {
        val i = ids.indexOfFirst { it.first == id }
        if (i == at) return
        val from = at
        at = i
        for ((k, row) in rows.withIndex()) {
            row.number.setTextColor(if (k == i) Look.primary else Look.tertiary)
            row.name.setTextColor(if (k == i) Look.primary else Look.secondary)
        }
        if (i < 0) return
        top.response = if (i < from) 0.26f else 0.42f; foot.response = if (i < from) 0.42f else 0.26f
        if (from < 0 || rowHeight == 0) land() else { top.to = (i * rowHeight).toFloat(); foot.to = top.to + rowHeight }
    }

    private fun land() { top.snap((max(at, 0) * rowHeight).toFloat()); foot.snap(top.value + rowHeight); invalidate() }

    fun step(dt: Float): Boolean {
        val a = top.step(dt); val b = foot.step(dt)
        if (a || b) invalidate()
        return a || b
    }

    override fun onMeasure(wSpec: Int, hSpec: Int) {
        val w = MeasureSpec.getSize(wSpec)
        rowHeight = dpi(38f)
        for (row in rows) row.number.measure(0, 0)
        indent = dpi(32f) + (rows.maxOfOrNull { it.number.measuredWidth } ?: 0)
        for (row in rows) {
            row.name.measure(MeasureSpec.makeMeasureSpec(w - indent - dpi(16f), MeasureSpec.AT_MOST), 0)
            rowHeight = max(rowHeight, row.name.measuredHeight + dpi(18f))
        }
        setMeasuredDimension(w, rowHeight * rows.size)
    }

    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        for ((i, row) in rows.withIndex()) {
            fun put(v: View, x: Int) { val y = i * rowHeight + (rowHeight - v.measuredHeight) / 2; v.layout(x, y, x + v.measuredWidth, y + v.measuredHeight) }
            put(row.number, dpi(16f)); put(row.name, indent)
        }
        if (!top.moving && !foot.moving) land()
    }

    override fun onDraw(c: Canvas) {
        val rad = dp(12f)
        r.set(0f, 0f, width.toFloat(), height.toFloat())
        paint.color = Look.grouped
        c.drawRoundRect(r, rad, rad, paint)
        if (at < 0 || rows.size < 2) return
        r.set(0f, min(top.value, foot.value), width.toFloat(), max(top.value, foot.value))
        paint.color = Look.chosen
        c.drawRoundRect(r, rad, rad, paint)
    }

    companion object {
        private val filler = Regex("\\(USB\\)|\\b(wireless|controller|gamepad)\\b", RegexOption.IGNORE_CASE)

        /** "Xbox Wireless Controller (USB)" is "Xbox", "8BitDo Ultimate 2C Wireless Controller" is "8BitDo Ultimate 2C". */
        fun short(name: String): String = when (val s = name.replace(filler, " ").trim().replace(Regex("\\s+"), " ")) {
            "" -> "Controller"
            // Nintendo's says nothing without the rest of its name.
            "Pro" -> "Pro Controller"
            else -> s
        }
    }
}

/**
 * Everything on screen. The activity hands it the controllers there are and what the connection is
 * doing; it never touches input or the network itself.
 *
 * On the left edge what is going on, in one line, what to do about it, and who is playing. Beside
 * it, or above it on a phone held upright, the controller last picked up, as it is held right now.
 *
 * Once somebody plays there is nothing here to look at, so after a while all of it goes dark: an
 * OLED screen keeps no picture, and the box has its time for the controllers.
 */
@SuppressLint("ViewConstructor")
class LinkScreen(context: Context) : ViewGroup(context), Choreographer.FrameCallback {
    private val ambient = AmbientView(context)
    private val pad = PadView(context)
    private val name = Words(context, 13f, Look.tertiary, Look.bold)
    private val title = Words(context, 34f, Look.primary, Look.display, lines = 3).apply { letterSpacing = -0.018f }
    private val body = Words(context, 15f, Look.secondary, lines = 6).apply { setLineSpacing(0f, 1.22f) }
    private val step = Step(context)
    private val players = Players(context)
    private val column = Column(context)
    private val scroll = ScrollView(context).apply { isVerticalScrollBarEnabled = false; isFillViewport = true; isFocusable = false; clipChildren = false; clipToPadding = false; overScrollMode = OVER_SCROLL_NEVER }
    private val quiet = Words(context, 13f, Look.tertiary)

    /** What the activity does when the button is pressed: "wifi" or "bluetooth". */
    var onStep: (String) -> Unit = {}
    /** The screen goes dark, or comes back. */
    var onRest: (Boolean) -> Unit = {}

    private var pads = listOf<Pad>()
    private var shown: Pad? = null
    /** Each controller's buttons a frame ago, to tell a new press from a held one. */
    private val held = HashMap<Int, Int>()
    private var stats = Relay.Stats()
    private var ip: String? = null
    private var focused = true
    private var infoUntil = 0L
    private var action = ""

    private val turnX = Spring(0f, 0.5f, 0.8f); private val turnY = Spring(0f, 0.5f, 0.8f)
    private val swap = Spring(1f, 0.3f, 1f)
    private val dark = Spring(0f, 0.9f, 1f)
    private var lastFrame = 0L
    /** When the controller on show was last used, and when somebody last did something here. */
    private var lastInput = 0L
    private var lastTouch = SystemClock.uptimeMillis()
    private val born = System.nanoTime()
    private var visible = false
    private var running = false

    /** Nothing is being drawn. Read by the threads that read controllers. */
    @Volatile var asleep = true; private set
    private var resting = false

    init {
        isFocusable = false
        for (v in listOf(title, body, step, players)) column.addView(v)
        scroll.addView(column, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT))
        for (v in listOf(ambient, pad, scroll, name, quiet)) addView(v)
        clipChildren = false
        setBackgroundColor(Look.canvas)
        pad.cameraDistance = 9000f * resources.displayMetrics.density
        quiet.dim = 0f
        step.setOnClickListener { onStep(action) }
        setOnClickListener { info() }
        column.setOnClickListener { info() }
        refresh()
    }

    // Layout.

    private fun safeX(w: Int) = if (w < dpi(600f)) dpi(24f) else dpi(Look.SAFE_X)

    override fun onMeasure(wSpec: Int, hSpec: Int) {
        val w = MeasureSpec.getSize(wSpec); val h = MeasureSpec.getSize(hSpec)
        setMeasuredDimension(w, h)
        fun exact(v: View, a: Int, b: Int) = v.measure(MeasureSpec.makeMeasureSpec(a, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(b, MeasureSpec.EXACTLY))
        val sx = safeX(w); val sy = dpi(Look.SAFE_Y)
        exact(ambient, w, h)
        column.high = h > w
        name.measure(MeasureSpec.makeMeasureSpec(w - 2 * sx, MeasureSpec.AT_MOST), 0)
        quiet.measure(MeasureSpec.makeMeasureSpec(w - 2 * sx, MeasureSpec.AT_MOST), 0)
        val top = sy + name.measuredHeight + dpi(16f)
        if (h > w) {
            val pw = min(w - sx, dpi(560f)); val ph = min((pw / PadView.ASPECT).toInt(), (h * 0.42f).toInt())
            exact(pad, (ph * PadView.ASPECT).toInt(), ph)
            exact(scroll, min(w - 2 * sx, dpi(560f)), h - top - ph - dpi(28f) - sy)
        } else {
            val cw = min((w * 0.38f).toInt(), dpi(460f))
            val pw = min(w - cw - 2 * sx - dpi(28f), ((h - 2 * sy) * 0.86f * PadView.ASPECT).toInt())
            exact(pad, pw, (pw / PadView.ASPECT).toInt())
            exact(scroll, cw, h - top - sy)
        }
    }

    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        val w = r - l; val h = b - t
        val sx = safeX(w); val sy = dpi(Look.SAFE_Y)
        fun put(v: View, x: Int, y: Int) = v.layout(x, y, x + v.measuredWidth, y + v.measuredHeight)
        put(ambient, 0, 0)
        put(name, sx, sy)
        val top = sy + name.measuredHeight + dpi(16f)
        if (h > w) {
            put(pad, (w - pad.measuredWidth) / 2, top)
            put(scroll, sx, top + pad.measuredHeight + dpi(28f))
        } else {
            val x = sx + scroll.measuredWidth + dpi(28f)
            put(pad, x + (w - sx - x - pad.measuredWidth) / 2, (h - pad.measuredHeight) / 2)
            put(scroll, sx, top)
        }
        placeQuiet()
    }

    /** The one line left in the dark moves from time to time, so no part of the screen wears out. */
    private fun placeQuiet() {
        val n = (SystemClock.uptimeMillis() / QUIET_MOVES_MS).toInt()
        val roomX = width - quiet.measuredWidth - 2 * dpi(Look.SAFE_X); val roomY = height - quiet.measuredHeight - 2 * dpi(Look.SAFE_Y)
        val x = dpi(Look.SAFE_X) + max(0, roomX) * (n * 37 % 100) / 100; val y = dpi(Look.SAFE_Y) + max(0, roomY) * (n * 61 % 100) / 100
        quiet.layout(x, y, x + quiet.measuredWidth, y + quiet.measuredHeight)
    }

    // What there is to show.

    /** The controllers there are now, by player. */
    fun pads(now: List<Pad>) {
        val came = now.any { p -> pads.none { it === p } } || now.size < pads.size
        pads = now
        held.keys.retainAll(now.map { it.deviceId }.toSet())
        players.set(now)
        if (shown == null || shown !in now) show(now.firstOrNull())
        players.select(shown?.deviceId)
        refresh()
        if (came) touched() else wake()
    }

    private fun show(p: Pad?) {
        if (shown === p) return
        shown = p
        lastInput = SystemClock.uptimeMillis()
        players.select(p?.deviceId)
        if (!Look.motion || !isLaidOut || pad.pad == null) { pad.pad = p; swap.snap(1f) } else { swap.response = 0.16f; swap.to = 0f }
        wake()
    }

    fun status(s: Relay.Stats, ip: String?, focused: Boolean) {
        val before = situation()
        stats = s; this.ip = ip; this.focused = focused
        if (situation() != before) touched()
        refresh()
    }

    private enum class Now { NO_NETWORK, HIDDEN, PAUSED, LOST, WAITING, NO_PAD, SLOW, READY }

    private fun situation() = when {
        ip == null -> Now.NO_NETWORK
        !focused && pads.any { !it.usb } -> Now.PAUSED
        !stats.connected -> if (stats.hidden) Now.HIDDEN else if (stats.missing != null) Now.LOST else Now.WAITING
        pads.isEmpty() -> Now.NO_PAD
        (stats.rttMs ?: 0.0) > 40 -> Now.SLOW
        else -> Now.READY
    }

    private fun refresh() {
        val tv = stats.subscriberName ?: "Apple TV"
        val delay = stats.rttMs?.let { (if (it < 10) "%.1f ms" else "%.0f ms").plain(it) }
        val now = situation()
        val (head, words) = when (now) {
            Now.NO_NETWORK -> "No network" to "Connect this device to the same Wi-Fi or router as your Apple TV."
            Now.HIDDEN -> "Apple TV can\u2019t find this device" to "Turn Wi-Fi off and on again. Kumori Link keeps trying by itself."
            Now.PAUSED -> "Paused" to "Your controllers work again once Kumori Link is in front."
            Now.LOST -> "Lost ${stats.missing}" to "Open Kumori on it and it connects again by itself."
            Now.WAITING -> "Waiting for Apple TV" to "On Apple TV, open Kumori and go to Settings, then Controllers. Choose \u201C${stats.announced ?: Link.name}\u201D."
            Now.NO_PAD -> "Connect a controller" to "Pair one over Bluetooth or plug it in. If it is on already, press any button."
            Now.SLOW -> "Slow connection" to "$tv answers in $delay. Move closer to the router, or use a cable."
            Now.READY -> "Connected to $tv" to (delay?.let { "Answers in $it" } ?: "")
        }
        title.say(head)
        // A number that changes is no new sentence.
        if (now == Now.READY && body.text.startsWith("Answers in ") && words.isNotEmpty()) body.now(words) else body.say(words)
        action = when (now) { Now.NO_NETWORK, Now.HIDDEN -> "wifi"; Now.NO_PAD -> "bluetooth"; else -> "" }
        val label = when (action) { "wifi" -> "Wi-Fi settings"; "bluetooth" -> "Bluetooth settings"; else -> "" }
        val show = label.isNotEmpty()
        if (show) step.text = label
        if (show != (step.visibility == VISIBLE)) {
            step.visibility = if (show) VISIBLE else GONE
            if (show && !isInTouchMode) step.requestFocus()
        }
        quiet.say("Connected to $tv")
        val info = SystemClock.uptimeMillis() < infoUntil
        name.say(if (!info) "Kumori Link" else "Kumori Link ${BuildConfig.VERSION_NAME}" + (ip?.let { ", log at http://$it:${LogServer.PORT}" } ?: ""))
        wake()
    }

    private val endInfo = Runnable { refresh() }

    /** Shows the version and the log page's address for a few seconds. Menu on the remote, or a tap. */
    fun info() {
        touched()
        infoUntil = SystemClock.uptimeMillis() + INFO_MS
        refresh()
        removeCallbacks(endInfo)
        postDelayed(endInfo, INFO_MS)
    }

    // Dark.

    /** Somebody is at the screen, or something changed that they should see. */
    fun touched() {
        lastTouch = SystemClock.uptimeMillis()
        if (resting) { resting = false; removeCallbacks(moveQuiet); onRest(false) }
        wake()
    }

    private val moveQuiet = object : Runnable { override fun run() { placeQuiet(); postDelayed(this, QUIET_MOVES_MS) } }
    private val lookAgain = Runnable { wake() }

    /** Dark for as long as somebody plays and nobody looks. */
    private fun maybeRest() {
        if (resting || situation() != Now.READY || SystemClock.uptimeMillis() - lastTouch < REST_MS) return
        resting = true
        onRest(true)
        postDelayed(moveQuiet, QUIET_MOVES_MS)
    }

    // Motion: one callback a frame moves everything, and only while there is something to move.

    override fun onWindowVisibilityChanged(visibility: Int) {
        super.onWindowVisibilityChanged(visibility)
        visible = visibility == VISIBLE
        if (visible) { Look.readMotion(context); touched() } else sleep()
    }

    override fun onDetachedFromWindow() {
        visible = false
        sleep()
        for (r in listOf(endInfo, moveQuiet, lookAgain, wakeNow)) removeCallbacks(r)
        super.onDetachedFromWindow()
    }

    private val wakeNow = Runnable { if (!resting) wake() }

    /** From any thread: a controller did something while nothing was drawn. In the dark that changes nothing. */
    fun wakeSoon() { if (!resting) post(wakeNow) }

    internal fun wake() {
        if (!visible || running) return
        running = true; asleep = false
        lastFrame = 0
        Choreographer.getInstance().postFrameCallback(this)
    }

    private fun sleep() {
        running = false; asleep = true
        Choreographer.getInstance().removeFrameCallback(this)
    }

    override fun doFrame(now: Long) {
        if (!running) return
        val dt = if (lastFrame == 0L) 0.016f else ((now - lastFrame) / 1e9f).coerceIn(0f, 0.1f)
        lastFrame = now
        val time = SystemClock.uptimeMillis()
        maybeRest()

        // The controller last picked up is on show. While two people play it stays with the one it
        // has until they stop: going back and forth with every press showed neither.
        for (i in pads.indices) {
            val p = pads[i]
            val b = p.buttons or p.touched
            val pressed = b and (held.put(p.deviceId, b) ?: 0).inv() != 0
            if (p === shown) { if (pressed || !p.resting) lastInput = time }
            else { p.touched = 0; if (pressed && time - lastInput > 1500) show(p) }
        }

        var moving = pad.step(dt)
        if (moving) pad.invalidate()
        if (swap.moving) {
            swap.step(dt); moving = true
            if (swap.to == 0f && swap.value < 0.04f) { pad.pad = shown; pad.step(0f); swap.response = 0.5f; swap.to = 1f }
        }

        // It leans the way it is played. Left alone it turns slowly.
        val idle = if (!Look.motion || resting) 0f else ((time - lastInput - 2500) / 1500f).coerceIn(0f, 1f)
        val t = (now - born) / 1e9f
        turnY.to = if (!Look.motion) 0f else pad.leanX * 0.8f + pad.pulled * 0.35f + idle * 0.55f * sin(t * 0.45f)
        turnX.to = if (!Look.motion) 0f else -pad.leanY * 0.6f + idle * 0.35f * sin(t * 0.31f + 1.1f)
        val leaning = turnX.step(dt) or turnY.step(dt)
        if (leaning) {
            pad.rotationY = turnY.value * 15f; pad.rotationX = turnX.value * 11f
            // The light on it and the sticks' depth follow. Too little to see is not drawn.
            if (kotlin.math.abs(pad.turnX - turnX.value) + kotlin.math.abs(pad.turnY - turnY.value) > 0.012f) { pad.turnX = turnX.value; pad.turnY = turnY.value; pad.invalidate() }
            ambient.translationX = (-turnY.value * width * 0.02f).coerceIn(-width * 0.05f, width * 0.05f)
            ambient.translationY = (turnX.value * height * 0.02f).coerceIn(-height * 0.05f, height * 0.05f)
        }

        for (w in arrayOf(name, title, body, quiet)) if (w.step(dt)) moving = true
        if (step.step(dt)) moving = true
        if (players.step(dt)) moving = true
        if (column.step(dt)) moving = true

        dark.to = if (resting) 1f else 0f
        dark.response = if (resting) 1.6f else 0.4f
        if (dark.step(dt)) moving = true
        val light = 1 - dark.value.coerceIn(0f, 1f)
        ambient.alpha = light; scroll.alpha = light; name.dim = light
        pad.alpha = light * swap.value.coerceIn(0f, 1f) * (if (situation() == Now.PAUSED) 0.4f else 1f)
        pad.scaleX = 0.96f + 0.04f * swap.value; pad.scaleY = pad.scaleX
        quiet.dim = dark.value.coerceIn(0f, 1f) * 0.6f

        if (moving || leaning || idle > 0f) { Choreographer.getInstance().postFrameCallback(this); return }
        // Nothing moves until the next press, or until it is time to turn or to go dark.
        sleep()
        removeCallbacks(lookAgain)
        if (resting) return
        val turns = if (Look.motion) lastInput + 2510 - time else NEVER
        val rests = if (situation() == Now.READY) lastTouch + REST_MS - time else NEVER
        val next = min(if (turns > 0) turns else NEVER, max(rests, 1L))
        if (next != NEVER) postDelayed(lookAgain, next)
    }

    companion object {
        private const val INFO_MS = 8000L
        const val REST_MS = 60_000L
        private const val QUIET_MOVES_MS = 60_000L
        private const val NEVER = Long.MAX_VALUE
        /** The shorter side everything here is laid out for: a TV's. */
        private const val TV_HEIGHT = 540f

        /** How much larger or smaller. A phone held upright has the height, and is read from close by. */
        fun scale(c: Configuration): Float {
            val scale = min(c.screenHeightDp, c.screenWidthDp) / TV_HEIGHT
            return if (scale > 0.9f && scale < 1.1f || scale < 1 && c.screenHeightDp > c.screenWidthDp) 1f else scale.coerceIn(0.72f, 1.3f)
        }

        /** [context], with everything smaller on a screen with less room than a TV, like a phone's. */
        fun fit(context: Context): Context {
            val c = context.resources.configuration
            val scale = scale(c)
            if (scale == 1f) return context
            return context.createConfigurationContext(Configuration(c).apply { densityDpi = (c.densityDpi * scale).toInt() })
        }
    }
}

/** The words and rows, one under another, in the middle of the height there is, or right under the controller. What moves up or down does so on a spring. */
@SuppressLint("ViewConstructor")
private class Column(context: Context) : ViewGroup(context) {
    private val slides = HashMap<View, Spring>()
    var high = false

    init { clipChildren = false }

    private fun gap(v: View) = dpi(when (v) { is Players -> 26f; is Step -> 22f; else -> 10f })

    override fun onMeasure(wSpec: Int, hSpec: Int) {
        val w = MeasureSpec.getSize(wSpec)
        var h = 0
        for (i in 0 until childCount) {
            val v = getChildAt(i)
            if (v.visibility == GONE) continue
            v.measure(if (v is Players) MeasureSpec.makeMeasureSpec(w, MeasureSpec.EXACTLY) else MeasureSpec.makeMeasureSpec(w, MeasureSpec.AT_MOST), 0)
            h += v.measuredHeight + if (h > 0) gap(v) else 0
        }
        setMeasuredDimension(w, resolveSize(h, hSpec).coerceAtLeast(h))
    }

    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        val seen = (0 until childCount).map(::getChildAt).filter { it.visibility != GONE }
        var y = if (high) 0 else (b - t - seen.sumOf { it.measuredHeight } - seen.drop(1).sumOf(::gap)) / 2
        for ((i, v) in seen.withIndex()) {
            if (i > 0) y += gap(v)
            val slide = slides.getOrPut(v) { Spring(0f, 0.5f, 0.9f, near = 0.3f) }
            if (Look.motion && v.isLaidOut && v.height > 0 && v.top != y) slide.value += v.top - y
            v.layout(0, y, v.measuredWidth, y + v.measuredHeight)
            y += v.measuredHeight
        }
        for (v in slides.keys) if (v.visibility == GONE) slides[v]!!.snap(0f)
        (parent?.parent as? LinkScreen)?.wake()
    }

    fun step(dt: Float): Boolean {
        var moving = false
        for ((v, s) in slides) if (s.moving) { s.step(dt); moving = true; v.offset(s.value) }
        return moving
    }

    private fun View.offset(y: Float) { if (this is Words) slide = y else translationY = y }
}
