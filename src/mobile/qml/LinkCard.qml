import QtQuick
import OurNotesMobile

// Where a link leads, small, beside it: from the place on. A finger moves about in it, also into the
// pages before and after, two make it larger. A touch goes there; one elsewhere closes this. Of a
// link to the web, its address.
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
        glide.stop()
        by = 1
        if (!web)
            moveTo(to.left * each, to.y * each - 6)
        shown = true
        look(true)
    }
    function close() { shown = false }

    readonly property bool web: link.page === undefined
    readonly property real most: Math.min(room.width - 16, 520)
    // Pixels a point: the text there as wide as the card, no larger than reads well; then as two fingers
    // make it
    readonly property real fitting: web ? 1 : Math.min(1.7, (most - 12) / Math.max(1, link.width))
    property real by: 1
    readonly property real each: fitting * by
    readonly property bool below: from.y + from.height + 10 + height <= room.y + room.height
    readonly property alias touched: touch.busy

    function moveTo(x, y) {
        const was = Qt.point(pages.contentX, pages.contentY)
        pages.contentX = Math.max(0, Math.min(x, pages.contentWidth - pages.width))
        pages.contentY = Math.max(0, Math.min(y, pages.contentHeight - pages.height))
        return pages.contentX !== was.x || pages.contentY !== was.y
    }
    function zoomAt(x, y, to) {
        const px = (pages.contentX + x) / each, py = (pages.contentY + y) / each
        // (out as far as the page is as wide as the card)
        const least = Math.min(fitting, pages.width / Math.max(1, reader.contentWidth))
        by = Math.max(least, Math.min(to, 7)) / fitting
        moveTo(px * each - x, py * each - y)
        look(false)
    }
    function look(settled) {
        if (web || !shown)
            return
        reader.showGlance(Qt.rect(pages.contentX / each, pages.contentY / each, pages.width / each, pages.height / each),
                          each * Screen.devicePixelRatio, settled)
        if (!settled)
            settle.restart()
    }
    Timer {
        id: settle
        interval: 140
        onTriggered: touch.busy || glide.running ? restart() : card.look(true)
    }
    FrameAnimation {  // goes on after the finger has let go, as the page itself does
        id: glide
        property real vx: 0  // pixels a second
        property real vy: 0
        onTriggered: {
            const t = Math.min(frameTime, 0.05), slowing = 2.6
            if (t <= 0)
                return
            const left = Math.exp(-slowing * t)
            const moved = card.moveTo(pages.contentX - vx * (1 - left) / slowing, pages.contentY - vy * (1 - left) / slowing)
            vx *= left
            vy *= left
            if (!moved || Math.max(Math.abs(vx), Math.abs(vy)) < 15)
                stop()
        }
    }

    objectName: "linkCard"
    width: web ? Math.min(most, Math.max(200, address.implicitWidth + 32)) : Math.max(200, Math.min(most, link.width * fitting + 12))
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
    onVisibleChanged: if (!visible) { glide.stop(); reader.hideGlance() }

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
        interactive: false  // TouchArea moves it
        contentWidth: Math.max(width, card.reader.contentWidth * card.each)
        contentHeight: Math.max(height, card.reader.contentHeight * card.each)
        onContentXChanged: card.look(false)
        onContentYChanged: card.look(false)
        Repeater {
            model: card.reader.glancePages
            PageItem {
                required property real pageX
                required property real pageY
                required property real pageWidth
                required property real pageHeight
                required page
                glance: true
                reader: card.reader
                x: pageX * card.each
                y: pageY * card.each
                width: pageWidth * card.each
                height: pageHeight * card.each
            }
        }
    }
    TouchArea {
        id: touch
        anchors.fill: pages
        visible: !card.web
        onBusyChanged: if (busy) glide.stop()
        onPanned: (dx, dy) => card.moveTo(pages.contentX - dx, pages.contentY - dy)
        onPinched: (x, y, factor) => card.zoomAt(x, y, card.each * factor)
        onFlung: (vx, vy) => {
            glide.vx = Math.max(-6000, Math.min(Math.abs(vx) * 2 < Math.abs(vy) ? 0 : vx, 6000))
            glide.vy = Math.max(-6000, Math.min(vy, 6000))
            glide.restart()
        }
        onTapped: card.followed(card.link)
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
