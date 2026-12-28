package app.kumori.link.usb

/** Buttons in Xbox layout, as bit flags. Every controller source is normalised to these. */
object Btn {
    const val A = 1 shl 0
    const val B = 1 shl 1
    const val X = 1 shl 2
    const val Y = 1 shl 3
    const val LB = 1 shl 4
    const val RB = 1 shl 5
    const val VIEW = 1 shl 6
    const val MENU = 1 shl 7
    const val LS = 1 shl 8
    const val RS = 1 shl 9
    const val GUIDE = 1 shl 10
    const val UP = 1 shl 11
    const val DOWN = 1 shl 12
    const val LEFT = 1 shl 13
    const val RIGHT = 1 shl 14

    val names = listOf(
        A to "A", B to "B", X to "X", Y to "Y", LB to "LB", RB to "RB", VIEW to "View", MENU to "Menu",
        LS to "LS", RS to "RS", GUIDE to "Guide", UP to "Up", DOWN to "Down", LEFT to "Left", RIGHT to "Right",
    )

    fun describe(buttons: Int) = names.filter { buttons and it.first != 0 }.joinToString(" ") { it.second }
}

/**
 * One controller's state. Sticks are -1..1 with Y pointing down (screen convention), triggers
 * 0..1. The driver fills the same one again for every report, so copy it to keep it.
 */
data class PadState(
    var buttons: Int = 0,
    var lx: Float = 0f,
    var ly: Float = 0f,
    var rx: Float = 0f,
    var ry: Float = 0f,
    var lt: Float = 0f,
    var rt: Float = 0f,
) {
    fun set(buttons: Int, lx: Float, ly: Float, rx: Float, ry: Float, lt: Float, rt: Float) = apply {
        this.buttons = buttons
        this.lx = lx; this.ly = ly; this.rx = rx; this.ry = ry
        this.lt = lt; this.rt = rt
    }
}
