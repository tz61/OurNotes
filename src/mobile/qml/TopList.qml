import QtQuick

// A list that stays at its top while what is at its head or in it grows, shrinks or comes
// anew, until a finger moves it.
ListView {
    id: list
    // how far it is from its top; below 0: pulled down
    readonly property real gone: contentY - originY + topMargin
    property bool atTop: true
    function toTop() { if (atTop && !dragging && !flicking) contentY = originY - topMargin }
    function again() { atTop = true; toTop() }
    currentIndex: -1  // (one would take the focus from a field at the head, as the items change)
    maximumFlickVelocity: 8000  // (iOS: 2500 without it)
    onGoneChanged: if (dragging || flicking) atTop = gone < 2
    onTopMarginChanged: { toTop(); Qt.callLater(toTop) }
    onOriginYChanged: { toTop(); Qt.callLater(toTop) }
    onContentHeightChanged: { toTop(); Qt.callLater(toTop) }
    onFlickEnded: atTop = gone < 2
    onDragEnded: atTop = gone < 2
    Connections {
        target: list.headerItem
        function onHeightChanged() { list.toTop(); Qt.callLater(list.toTop) }
    }
}
