import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// How bright the paper of a PDF's pages is, of light ones or of dark ones: moved, and the pages
// follow at once. The same for every PDF, kept.
T.Slider {
    id: slider
    property bool dark: false
    readonly property bool movesSideways: true  // (SwipeBack leaves it alone)
    implicitWidth: 250
    implicitHeight: 48
    leftPadding: 44
    rightPadding: 46
    from: 0
    to: 100
    stepSize: 1
    value: dark ? App.darkBrightness : App.lightBrightness
    onMoved: dark ? App.darkBrightness = value : App.lightBrightness = value
    onPressedChanged: if (!pressed) App.keepBrightness()
    Accessible.name: dark ? qsTr("Brightness of dark pages") : qsTr("Brightness of light pages")
    Icon { x: 16; anchors.verticalCenter: parent.verticalCenter; name: "sun"; size: 16; color: Theme.faint }
    Icon { anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter; name: "sun"; size: 23; color: Theme.soft }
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
