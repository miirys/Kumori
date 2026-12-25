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
        order: 1
        Entry { visible: App.commit !== ""; title: "Commit"; value: App.commit; order: 1 }
        Entry { title: "Reduce Motion"; value: App.settings.reduceMotion ? "On" : "Off"; order: 2; onClicked: App.settings.reduceMotion = !App.settings.reduceMotion }
    }
    Group {
        title: "This Computer"
        order: 3
        Entry { title: "System"; value: App.system; order: 3 }
        Entry { title: "Resolution"; value: App.resolution; order: 4 }
        Entry { title: "Refresh Rate"; value: App.refresh; order: 5 }
    }
    Group {
        title: "Service"
        order: 6
        Entry { title: "Streams From"; value: "GeForce NOW"; order: 6 }
        Entry { title: "Server Location"; value: Name.region(App.settings.region); order: 7 }
    }
    Group {
        title: "Legal"
        order: 8
        Entry {
            id: legal
            label: words.text
            height: words.height + 44
            order: 8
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
