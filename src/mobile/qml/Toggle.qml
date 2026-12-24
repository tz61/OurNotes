import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

T.Switch {
    id: toggle
    implicitWidth: 50
    implicitHeight: 30
    indicator: Rectangle {
        width: 50
        height: 30
        radius: 15
        color: toggle.checked ? Theme.accent : Theme.dark ? "#454a55" : "#ccd0d8"
        Behavior on color { ColorAnimation { duration: Theme.quick } }
        Rectangle {
            x: 3 + toggle.visualPosition * 20
            y: 3
            width: 24
            height: 24
            radius: 12
            color: toggle.checked ? Theme.overAccent : "white"
            Behavior on x { enabled: !toggle.down; NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
        }
    }
}
