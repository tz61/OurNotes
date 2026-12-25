import QtQuick
import OurNotesMobile

// Where a link leads, small, beside it: from the place on, and it can be moved about in. A touch
// goes there; one elsewhere closes this. Of a link to the web, its address.
Item {
    id: card
    required property Reader reader
    required property rect room  // of the view, clear of its bars
    property var link: ({})
    property rect from  // the link, in the view
    property bool shown: false
    signal followed(var link)
    function show(to, at) {
        link = to
        from = at
        if (!web) {
            reader.showGlance(to.page, each * Screen.devicePixelRatio)
            pages.contentX = Math.max(0, Math.min((to.left - place.x) * each, pages.contentWidth - pages.width))
            pages.contentY = Math.max(0, Math.min((to.y - place.y) * each - 6, pages.contentHeight - pages.height))
        }
        shown = true
    }
    function close() { shown = false }

    readonly property bool web: link.page === undefined
    readonly property rect place: { reader.ready; return web ? Qt.rect(0, 0, 0, 0) : reader.pagePlace(link.page) }
    readonly property rect next: { reader.ready; return web ? Qt.rect(0, 0, 0, 0) : reader.pagePlace(link.page + 1) }
    readonly property real most: Math.min(room.width - 16, 520)
    // pixels a point: the text there as wide as the card, no larger than reads well
    readonly property real each: web ? 1 : Math.min(1.7, (most - 12) / Math.max(1, link.width))
    readonly property bool below: from.y + from.height + 10 + height <= room.y + room.height

    objectName: "linkCard"
    width: web ? Math.min(most, Math.max(200, address.implicitWidth + 32)) : Math.max(200, Math.min(most, link.width * each + 12))
    height: foot.height + (web ? address.height + 26 : Math.max(120, Math.min(300, room.height * 0.38)))
    x: Math.max(room.x + 8, Math.min(from.x + from.width / 2 - width / 2, room.x + room.width - width - 8))
    y: below ? from.y + from.height + 10 : Math.max(room.y + 6, from.y - 10 - height)
    visible: opacity > 0
    enabled: shown
    opacity: shown ? 1 : 0
    scale: shown ? 1 : 0.95
    transformOrigin: below ? Item.Top : Item.Bottom
    Behavior on opacity { NumberAnimation { duration: Theme.quick } }
    Behavior on scale { NumberAnimation { duration: Theme.quick } }
    onVisibleChanged: if (!visible) reader.showGlance(-1, 0)

    Float { anchors.fill: parent; radius: 18 }
    Flickable {
        id: pages
        objectName: "glance"
        visible: !card.web
        x: 6
        y: 8
        width: parent.width - 12
        height: parent.height - y - foot.height
        clip: true
        maximumFlickVelocity: 8000
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: Math.max(width, card.place.width * card.each)
        contentHeight: Math.max(height, (card.next.width > 0 ? card.next.y + card.next.height - card.place.y : card.place.height) * card.each)
        PageItem {
            glance: true
            reader: card.reader
            page: card.web ? -1 : card.link.page
            width: card.place.width * card.each
            height: card.place.height * card.each
        }
        PageItem {
            visible: card.next.width > 0
            glance: true
            reader: card.reader
            page: visible ? card.link.page + 1 : -1
            x: (card.next.x - card.place.x) * card.each
            y: (card.next.y - card.place.y) * card.each
            width: card.next.width * card.each
            height: card.next.height * card.each
        }
        TapHandler { onTapped: card.followed(card.link) }
    }
    Text {
        id: address
        visible: card.web
        x: 16
        y: 14
        width: parent.width - 32
        text: card.link.url ?? ""
        textFormat: Text.PlainText
        wrapMode: Text.WrapAnywhere
        maximumLineCount: 5
        elide: Text.ElideRight
        color: Theme.ink
        font.pixelSize: Theme.small
    }
    Item {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        height: 38
        Rectangle { x: 12; width: parent.width - 24; height: 1; color: Theme.line }
        Text {
            objectName: "linkCardWords"
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            text: card.web ? /^ournotes:/i.test(card.link.url ?? "") ? qsTr("Open") : qsTr("Open in the Browser")
                           : qsTr("Go to page %1").arg(card.reader.pageLabel(card.link.page))
            textFormat: Text.PlainText
            color: Theme.accent
            font.pixelSize: Theme.small
            font.weight: Font.DemiBold
        }
        Icon {
            anchors.right: parent.right
            anchors.rightMargin: 13
            anchors.verticalCenter: parent.verticalCenter
            name: card.web ? "external" : "next"
            size: 17
            color: Theme.accent
        }
    }
    MouseArea {  // all of it, but for the pages, which are moved
        anchors.fill: parent
        anchors.topMargin: card.web ? 0 : pages.y + pages.height
        Accessible.role: Accessible.Button
        Accessible.name: card.web ? card.link.url ?? "" : qsTr("Go to page %1").arg(card.reader.pageLabel(card.link.page))
        Accessible.onPressAction: card.followed(card.link)
        onClicked: card.followed(card.link)
    }
}
