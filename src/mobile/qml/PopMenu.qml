import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import OurNotesMobile

// A menu that grows out of the button it belongs to.
T.Popup {
    id: menu
    default property alias rows: column.data
    margins: 10
    padding: 0
    topPadding: 6
    bottomPadding: 6
    width: Math.min(300, Math.max(210, column.implicitWidth))
    implicitHeight: column.implicitHeight + 12
    modal: true
    dim: false
    onAboutToShow: window.popup = menu
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    transformOrigin: T.Popup.TopRight
    contentItem: Column {
        id: column
        property var menu: menu
    }
    background: Item {
        RectangularShadow {
            anchors.fill: parent
            offset.y: 8
            radius: 16
            blur: 34
            color: Theme.dark ? "#90000000" : "#38101828"
        }
        Rectangle {
            anchors.fill: parent
            radius: 16
            color: Theme.raised
            border.color: Theme.line
        }
    }
    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "scale"; from: 0.86; to: 1; duration: 190; easing.type: Easing.OutCubic }
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 120 }
        }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 110 } }
    component Divider: Item {
        width: parent ? parent.width : 0
        implicitHeight: 9
        Rectangle { y: 4; width: parent.width; height: 1; color: Theme.line }
    }
}
