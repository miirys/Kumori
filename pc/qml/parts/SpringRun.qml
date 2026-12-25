import QtQuick
import Kumori

QtObject {
    id: run
    property real from: 0
    signal stepped(real v)
    function start() { inner.snap(from); inner.to = 1; }
    function stop() { inner.snap(inner.value); }
    readonly property Spring inner: Spring { response: App.reduced ? 0.09 : 0.55; damping: App.reduced ? 1 : 0.74; onValueChanged: run.stepped(value) }
}
