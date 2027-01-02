import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// A slider, with room at its ends for what it goes from and to.
T.Slider {
    id: slider
    readonly property bool movesSideways: true  // (SwipeBack leaves it alone)
    implicitWidth: 250
    implicitHeight: 48
    leftPadding: 44
    rightPadding: 46
    background: Rectangle {
        x: slider.leftPadding
        y: (slider.height - height) / 2
        width: slider.availableWidth
        height: 4
        radius: 2
        color: Theme.off
        Rectangle {
            width: slider.visualPosition * parent.width
            height: parent.height
            radius: 2
            color: Theme.accent
        }
    }
    handle: Rectangle {
        x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
        y: (slider.height - height) / 2
        width: 24
        height: 24
        radius: 12
        color: Theme.dark ? Theme.accent : "#ffffff"
        border.color: Theme.dark ? "transparent" : Theme.colors.border
        scale: slider.pressed ? 1.15 : 1
        Behavior on scale { NumberAnimation { duration: Theme.quick } }
    }
}
