import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// Comes up from the bottom and goes down again with a finger; in a wide window, at the side.
T.Drawer {
    id: sheet
    property string title
    default property alias inside: body.data
    readonly property bool side: window.wide
    property real share: 0.72  // of the window's height
    property Flickable list: null  // what scrolls in it: pulled down at its top, the sheet goes
    property bool pulled: false
    // By its head only: a drawer takes any quick move across it, a flick of the list in it too
    interactive: side || head.active
    parent: T.Overlay.overlay
    edge: side ? Qt.RightEdge : Qt.BottomEdge
    width: side ? Math.min(400, window.width * 0.45) : window.width
    height: side ? window.height : Math.min(window.height - window.safeTop - 24, window.height * share)
    dragMargin: 0  // (opened by a button only)
    closePolicy: T.Popup.NoAutoClose  // (Qt would swallow Back and Escape, and close an interactive one only)
    padding: 0
    onAboutToShow: window.opens(sheet)
    T.Overlay.modal: Rectangle {
        color: Theme.shade
        Behavior on opacity { NumberAnimation { duration: 180 } }
    }
    enter: Transition { NumberAnimation { duration: 320; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.ease } }
    exit: Transition { NumberAnimation { duration: 230; easing.type: Easing.OutCubic } }
    background: Item {
        clip: true
        Rectangle {
            width: parent.width + (sheet.side ? 24 : 0)
            height: parent.height + (sheet.side ? 0 : 24)
            radius: 22
            color: Theme.sheet
            border.color: sheet.side ? Theme.line : "transparent"
        }
    }
    Connections {
        target: sheet.side ? null : sheet.list
        function onContentYChanged() {
            if (sheet.list.dragging)
                sheet.pulled = sheet.list.contentY - sheet.list.originY + sheet.list.topMargin < -56
        }
        function onDraggingChanged() {
            if (!sheet.list.dragging && sheet.pulled)
                sheet.close()
            sheet.pulled = false
        }
    }
    Beside {
        item: sheet.contentItem
        enabled: sheet.opened && (window.popup === sheet || !window.popup.visible)
        onTouched: sheet.close()
    }
    contentItem: Item {
        focus: true
        Keys.onBackPressed: sheet.close()
        Keys.onEscapePressed: sheet.close()
        Item {
            z: 1
            width: parent.width
            height: body.anchors.topMargin + 44
            PointHandler { id: head }
        }
        Rectangle {  // to take hold of
            visible: !sheet.side
            anchors.horizontalCenter: parent.horizontalCenter
            y: 8
            width: 38
            height: 5
            radius: 3
            color: Theme.off
        }
        Text {
            id: heading
            visible: text !== ""
            x: 20 + body.anchors.leftMargin
            y: (sheet.side ? window.safeTop + 14 : 24)
            width: parent.width - 40 - body.anchors.leftMargin - body.anchors.rightMargin
            text: sheet.title
            textFormat: Text.PlainText
            color: Theme.ink
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            elide: Text.ElideRight
        }
        Item {
            id: body
            anchors.fill: parent
            anchors.topMargin: heading.visible ? heading.y + heading.height + 12 : sheet.side ? window.safeTop + 12 : 24
            anchors.leftMargin: sheet.side ? 0 : window.safeLeft
            anchors.rightMargin: window.safeRight
        }
    }
}
