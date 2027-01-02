import QtQuick
import OurNotesMobile

// How bright the paper of a PDF's pages is, of light ones or of dark ones: moved, and the pages
// follow at once. The same for every PDF, kept.
Slide {
    property bool dark: false
    from: 0
    to: 100
    stepSize: 1
    value: dark ? App.darkBrightness : App.lightBrightness
    onMoved: dark ? App.darkBrightness = value : App.lightBrightness = value
    onPressedChanged: if (!pressed) App.keepBrightness()
    Accessible.name: dark ? qsTr("Brightness of dark pages") : qsTr("Brightness of light pages")
    Icon { x: 16; anchors.verticalCenter: parent.verticalCenter; name: "sun"; size: 16; color: Theme.faint }
    Icon { anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter; name: "sun"; size: 23; color: Theme.soft }
}
