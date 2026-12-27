import QtQuick
import Kumori

PanePage {
    id: page
    Row {
        x: 28
        spacing: 32
        Art { source: "qrc:/assets/icon.png"; width: 136; height: 136; radius: 30; Accessible.ignored: true }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Words { text: "Kumori"; size: Theme.title; weight: Font.Bold }
            Words { text: "Version " + App.version; color: Theme.secondary }
        }
    }
    Group {
        title: "Kumori"
        Entry { visible: App.commit !== ""; title: "Commit"; told: true; value: App.commit }
    }
    Group {
        title: "This Computer"
        Entry { title: "System"; told: true; value: App.system }
        Entry { title: "Resolution"; told: true; value: App.resolution }
        Entry { title: "Refresh Rate"; told: true; value: App.refresh }
    }
    Group {
        title: "Service"
        Entry { title: "Streams From"; told: true; value: "GeForce NOW" }
        Entry { title: "Debug"; chevron: true; onClicked: page.host.open("SettingsDebug.qml", {}) }
    }
    Group {
        title: "Legal"
        Entry {
            id: legal
            told: true
            label: words.text
            height: words.height + 44
            Words {
                id: words
                parent: legal
                x: 28
                y: 22
                width: legal.width - 56
                text: "Kumori is an independent app. It is not made, endorsed or supported by NVIDIA. GeForce NOW is a trademark of NVIDIA Corporation."
                size: Theme.caption
                color: legal.inkSoft
                wrapMode: Text.WordWrap
                lineHeight: 1.2
            }
        }
    }
}
