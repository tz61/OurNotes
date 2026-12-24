import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// Where one is in what scrolls: a thin line at the side while it moves.
T.ScrollIndicator {
    id: slim
    implicitWidth: 6
    padding: 1.5
    contentItem: Rectangle {
        implicitWidth: 3
        radius: 1.5
        color: Theme.ink
        visible: slim.size < 1
        opacity: slim.active ? 0.35 : 0
        Behavior on opacity { NumberAnimation { duration: slim.active ? 80 : 400 } }
    }
}
