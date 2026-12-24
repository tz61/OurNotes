import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import OurNotesMobile

// A menu that grows out of the button it belongs to.
T.Popup {
    id: menu
    default property alias rows: column.data
    margins: 10
    leftMargin: 10 + window.safeLeft
    rightMargin: 10 + window.safeRight
    padding: 0
    topPadding: 6
    bottomPadding: 6
    property real most: 320
    width: Math.min(most, window.width - 20, Math.max(210, widest))
    readonly property real widest: {
        let most = 0
        for (const row of column.children)
            most = Math.max(most, row.implicitWidth)
        return Math.ceil(most)
    }
    // (in a low window it scrolls)
    height: Math.min(column.height + 12, window.height - window.safeTop - window.safeBottom - 20)
    modal: true
    dim: false
    onAboutToShow: window.opens(menu)
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    transformOrigin: T.Popup.TopRight
    contentItem: Flickable {
        id: flick
        objectName: "menuRows"
        contentHeight: column.height
        interactive: contentHeight > height + 1
        clip: interactive
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: column
            property var menu: menu
            width: flick.width
        }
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
