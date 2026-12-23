import QtQuick
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts
import QtCore
import OurNotesMobile

Page {
    id: view
    objectName: "readerPage"
    required property string key

    // The view: `zoom` in pixels per point; the document's first point is at `left`, `above`.
    property real zoom: 1
    property bool fits: true  // as wide as the screen, also after it is turned
    readonly property real fitZoom: pdf.contentWidth > 0 ? flick.width / pdf.contentWidth : 1
    readonly property real leftEdge: Math.max(0, (flick.width - pdf.contentWidth * zoom) / 2)
    readonly property real topEdge: 6
    property bool placed: false
    property real topY: 0  // what is at the top, in the document

    function docX(x) { return (flick.contentX + x - leftEdge) / zoom }
    function docY(y) { return (flick.contentY + y - topEdge) / zoom }
    function viewRect(r) {
        return Qt.rect(r.x * zoom + leftEdge - flick.contentX, r.y * zoom + topEdge - flick.contentY, r.width * zoom, r.height * zoom)
    }
    function scrollTo(x, y) {
        glide.stop()
        moveTo(x, y)
    }
    function moveTo(x, y) {
        flick.contentX = Math.max(0, Math.min(x, flick.contentWidth - flick.width))
        flick.contentY = Math.max(0, Math.min(y, flick.contentHeight - flick.height))
    }
    function goTo(y) { scrollTo(flick.contentX, topEdge + y * zoom - 24) }
    function zoomAt(x, y, to) {
        const dx = docX(x), dy = docY(y)
        zoom = Math.max(fitZoom * 0.5, Math.min(to, fitZoom * 10))
        fits = Math.abs(zoom - fitZoom) < fitZoom * 0.02
        if (fits)
            zoom = fitZoom
        scrollTo(dx * zoom + leftEdge - x, dy * zoom + topEdge - y)
    }
    function refit() {
        if (!pdf.ready || flick.width <= 0 || flick.height <= 0)
            return
        const y = topY
        if (fits)
            zoom = fitZoom
        if (!placed) {
            placed = true
            const last = pdf.lastPlace()
            scrollTo(0, last.y > 0 ? topEdge + last.y * zoom : 0)
        } else {
            scrollTo(flick.contentX, topEdge + y * zoom)
        }
        look()
    }
    function look() {
        if (!placed)
            return
        topY = docY(0)
        show(false)
        settle.restart()
    }
    function show(settled) {
        pdf.show(Qt.rect(docX(0), docY(0), flick.width / zoom, flick.height / zoom),
                    zoom * Screen.devicePixelRatio, settled)
    }

    // Goes on after the finger has let go, slowing down as iOS's own views do. (Flickable's own
    // way stops soon after a light push, and its steps are uneven when the screen's rate is not
    // the one Qt was told.)
    FrameAnimation {
        id: glide
        property real vx: 0  // pixels a second
        property real vy: 0
        function go(x, y) {
            vx = x
            vy = y
            restart()
        }
        onTriggered: {
            const t = Math.min(frameTime, 0.05), slowing = 2
            if (t <= 0)
                return
            const left = Math.exp(-slowing * t), x = flick.contentX, y = flick.contentY
            view.moveTo(x - vx * (1 - left) / slowing, y - vy * (1 - left) / slowing)
            vx *= left
            vy *= left
            if (Math.max(Math.abs(vx), Math.abs(vy)) < 15 || (flick.contentX === x && flick.contentY === y))
                stop()
        }
    }

    Timer {
        id: settle
        interval: 140
        onTriggered: {
            if (area.busy || glide.running) {
                restart()
                return
            }
            view.show(true)
            pdf.savePlace(view.topY)
        }
    }

    Reader {
        id: pdf
        objectName: "reader"
        onOpened: { view.placed = false; view.fits = true; Qt.callLater(view.refit) }
        onGoTo: y => view.goTo(y)
        onFailed: message => window.say(message)
        onLinkTapped: url => { if (/^(https?|mailto):/.test(url)) Qt.openUrlExternally(url) }
        onTextWanted: (x, y) => dialog.ask(qsTr("Text on the Page"), "", qsTr("Text; formulas as $…$"), 
            t => pdf.addText(x, y, t, 17 / view.zoom))  // as large as the app's own text is now
        onNoteWanted: (x, y) => dialog.ask(qsTr("Note"), "", qsTr("Comment"), t => pdf.addNote(x, y, t))
        onPictureWanted: (x, y) => {
            view.pictureX = x
            view.pictureY = y
            view.pastes = pdf.clipboardHasPicture()
            if (view.pastes || pdf.hasPhotoLibrary())
                pictureMenu.popup((view.width - pictureMenu.width) / 2, view.height / 3)
            else
                pictures.open()
        }
    }
    property bool pastes: false
    property real pictureX: 0
    property real pictureY: 0

    property bool fetching: false
    function begin() {
        if (App.fileHere(key)) {
            pdf.open(App.libraryId, key)
        } else {
            fetching = true
            App.fetchFile(key)
        }
    }
    property string problem
    Component.onCompleted: begin()
    StackView.onDeactivating: if (pdf.ready) pdf.savePlace(topY)
    Connections {
        target: App
        function onFileReady(key) {
            if (key === view.key && view.fetching) {
                view.fetching = false
                pdf.open(App.libraryId, key)
            }
        }
        function onFileFailed(key, message) {
            if (key === view.key) {
                view.fetching = false
                view.problem = message
            }
        }
    }
    Connections {
        target: Application
        function onStateChanged() {
            if (Application.state !== Qt.ApplicationActive && pdf.ready)
                pdf.savePlace(view.topY)
        }
    }

    header: ToolBar {
        topPadding: window.safeTop
        leftPadding: window.safeLeft + 2
        rightPadding: window.safeRight + 2
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                spacing: 0
                IconButton { name: "prev"; label: qsTr("Back"); onClicked: view.StackView.view.pop() }
                Label {
                    Layout.fillWidth: true
                    text: pdf.title
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                }
                IconButton {
                    objectName: "undo"
                    name: "undo"; label: qsTr("Undo")
                    visible: pdf.editable
                    enabled: pdf.canUndo
                    onClicked: pdf.undo()
                }
                IconButton {
                    objectName: "redo"
                    name: "redo"; label: qsTr("Redo")
                    visible: pdf.editable && (pdf.canRedo || window.wide)
                    enabled: pdf.canRedo
                    onClicked: pdf.redo()
                }
                IconButton {
                    objectName: "findButton"
                    name: "search"; label: qsTr("Find")
                    on: findBar.visible
                    onClicked: {
                        findBar.visible = !findBar.visible
                        if (findBar.visible)
                            findText.forceActiveFocus()
                        else
                            pdf.clearFind()
                    }
                }
                IconButton {
                    name: "dark-pages"; label: qsTr("Dark Pages")
                    on: pdf.dark
                    onClicked: pdf.dark = !pdf.dark
                }
                IconButton {
                    objectName: "listsButton"
                    name: "outline"; label: qsTr("Outline and Annotations")
                    onClicked: lists.open()
                }
            }
            RowLayout {
                id: findBar
                visible: false
                Layout.fillWidth: true
                Layout.leftMargin: 10
                SearchField {
                    id: findText
                    objectName: "findText"
                    Layout.fillWidth: true
                    hint: qsTr("Find in this PDF")
                    onTypedChanged: if (typed === "") pdf.clearFind()
                    onAccepted: pdf.find(text, false)
                }
                Label { text: pdf.findStatus; font.pixelSize: 12; opacity: 0.7 }
                IconButton { name: "up"; label: qsTr("Previous"); onClicked: pdf.find(findText.text, true) }
                IconButton { name: "down"; label: qsTr("Next"); onClicked: pdf.find(findText.text, false) }
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: view.Material.theme === Material.Dark ? "#101012" : "#d9dbe0"
    }

    Flickable {
        id: flick
        objectName: "flick"
        anchors.fill: parent
        interactive: false  // TouchArea scrolls it
        clip: true
        contentWidth: Math.max(width, pdf.contentWidth * view.zoom)
        contentHeight: Math.max(height, pdf.contentHeight * view.zoom + 2 * view.topEdge)
        onContentXChanged: view.look()
        onContentYChanged: view.look()
        onWidthChanged: Qt.callLater(view.refit)
        onHeightChanged: view.look()
        Repeater {
            model: pdf.pages
            PageItem {
                required property real pageX
                required property real pageY
                required property real pageWidth
                required property real pageHeight
                required page
                reader: pdf
                x: view.leftEdge + pageX * view.zoom
                y: view.topEdge + pageY * view.zoom
                width: pageWidth * view.zoom
                height: pageHeight * view.zoom
            }
        }
        ScrollBar.vertical: ScrollBar { interactive: true; active: settle.running || pressed }
    }

    Item {  // over the pages, in the view's coordinates
        id: overlay
        anchors.fill: parent
        clip: true

        TouchArea {
            id: area
            objectName: "touchArea"
            anchors.fill: parent
            property bool penSeen: false
            begin: (x, y, pen) => {
                glide.stop()
                if (pen)
                    penSeen = true
                else if (pdf.tool !== Reader.Select && App.penOnly)
                    return false
                return pdf.begin(view.docX(x), view.docY(y), 22 / view.zoom)
            }
            onDrawn: (x, y) => pdf.move(view.docX(x), view.docY(y))
            onDrawEnded: pdf.end()
            onDrawCancelled: pdf.cancel()
            onTapped: (x, y) => pdf.tap(view.docX(x), view.docY(y), 10 / view.zoom)
            onDoubleTapped: (x, y) => {
                if (pdf.tool === Reader.Select)
                    view.zoomAt(x, y, view.zoom < view.fitZoom * 1.4 ? view.fitZoom * 2 : view.fitZoom)
            }
            onHeld: (x, y) => { if (pdf.tool === Reader.Select) pdf.selectWord(view.docX(x), view.docY(y)) }
            onPanned: (dx, dy) => view.scrollTo(flick.contentX - dx, flick.contentY - dy)
            onFlung: (vx, vy) => {
                // (mostly down the page: not sideways at all)
                if (Math.abs(vy) > 2 * Math.abs(vx) || flick.contentWidth <= flick.width)
                    vx = 0
                if (Math.max(Math.abs(vx), Math.abs(vy)) > 80)
                    glide.go(Math.max(-9000, Math.min(vx, 9000)), Math.max(-9000, Math.min(vy, 9000)))
            }
            onPinched: (x, y, factor) => view.zoomAt(x, y, view.zoom * factor)
        }

        StrokeItem {
            anchors.fill: parent
            reader: pdf
            zoom: view.zoom
            origin: Qt.point(view.leftEdge - flick.contentX, view.topEdge - flick.contentY)
        }
        Repeater {  // the selected text
            model: pdf.marks
            Rectangle {
                required property rect modelData
                readonly property rect place: { view.zoom; view.leftEdge; flick.contentX; flick.contentY; return view.viewRect(modelData) }
                x: place.x; y: place.y; width: place.width; height: place.height
                color: "#552f7fe0"
            }
        }
        Rectangle {  // what was found
            readonly property rect place: { view.zoom; view.leftEdge; flick.contentX; flick.contentY; return view.viewRect(pdf.foundPlace) }
            visible: pdf.foundPlace.width > 0
            x: place.x - 2; y: place.y - 2; width: place.width + 4; height: place.height + 4
            color: "#55ff9800"
            border.color: "#ff9800"
        }
        Rectangle {  // the selected annotation, or where it is being moved to
            id: frame
            readonly property var chosen: pdf.selected
            readonly property bool dragged: pdf.dragFrame.width > 0
            readonly property rect place: {
                view.zoom; view.leftEdge; flick.contentX; flick.contentY
                return dragged ? view.viewRect(pdf.dragFrame) : view.viewRect(pdf.selectedFrame)
            }
            visible: pdf.selectedKey !== ""
            x: place.x - 3; y: place.y - 3; width: place.width + 6; height: place.height + 6
            color: "transparent"
            border.color: view.Material.accent
            border.width: 2
            radius: 3
            Rectangle {
                visible: frame.chosen.resizable === true
                anchors.horizontalCenter: parent.right
                anchors.verticalCenter: parent.bottom
                width: 14; height: 14; radius: 7
                color: view.Material.accent
                border.color: "white"
                border.width: 2
            }
        }
        component Handle: Item {
            property bool first
            property rect mark
            readonly property rect place: { view.zoom; view.leftEdge; flick.contentX; flick.contentY; return view.viewRect(mark) }
            visible: pdf.hasSelection
            width: 44; height: 44
            x: (first ? place.x : place.x + place.width) - 22
            y: place.y + place.height - 8
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.horizontalCenterOffset: parent.first ? -7 : 7
                y: 8
                width: 18; height: 18; radius: 9
                color: view.Material.accent
            }
            MouseArea {
                anchors.fill: parent
                preventStealing: true
                onPositionChanged: event => {
                    // the text is above the finger
                    const p = mapToItem(overlay, event.x, event.y - 22)
                    pdf.moveSelectionEnd(parent.first, view.docX(p.x), view.docY(p.y))
                }
            }
        }
        Handle { objectName: "firstHandle"; first: true; mark: pdf.marks.length ? pdf.marks[0] : Qt.rect(0, 0, 0, 0) }
        Handle { objectName: "lastHandle"; mark: pdf.marks.length ? pdf.marks[pdf.marks.length - 1] : Qt.rect(0, 0, 0, 0) }

        Label {  // the page's number, while moving
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            padding: 6
            leftPadding: 10
            rightPadding: 10
            visible: pdf.ready
            opacity: settle.running ? 0.9 : 0
            Behavior on opacity { NumberAnimation { duration: 300 } }
            readonly property int page: pdf.pageAt(view.topY + 40)
            text: pdf.pageLabel(page) + " / " + pdf.pageCount
            color: "white"
            font.pixelSize: 13
            background: Rectangle { color: "#b0202024"; radius: 8 }
        }
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 360)
        visible: !pdf.ready
        spacing: 16
        BusyIndicator { Layout.alignment: Qt.AlignHCenter; running: view.fetching; visible: running }
        Label {
            objectName: "readerProblem"
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: view.fetching ? qsTr("Downloading…") : view.problem !== "" ? view.problem : pdf.error
        }
        Button {
            Layout.alignment: Qt.AlignHCenter
            visible: !view.fetching && view.problem !== ""
            text: qsTr("Try Again")
            onClicked: { view.problem = ""; view.begin() }
        }
    }

    component Colors: Row {
        property string current
        signal chosen(string color)
        spacing: 0
        Repeater {
            model: pdf.colors
            AbstractButton {
                required property string modelData
                width: 38; height: 44
                Accessible.name: modelData
                onClicked: parent.chosen(modelData)
                contentItem: Item {
                    Rectangle {
                        anchors.centerIn: parent
                        width: 26; height: 26; radius: 13
                        color: modelData
                        border.width: modelData === parent.parent.parent.current ? 3 : 0
                        border.color: view.Material.foreground
                    }
                }
            }
        }
    }

    footer: ToolBar {
        id: tools
        visible: pdf.ready && (pdf.editable || pdf.hasSelection || pdf.selectedKey !== "")
        bottomPadding: window.safeBottom
        leftPadding: window.safeLeft
        rightPadding: window.safeRight
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            // the text selected with a long press
            RowLayout {
                visible: pdf.hasSelection && pdf.tool === Reader.Select
                Layout.alignment: Qt.AlignHCenter
                IconButton { visible: pdf.editable; name: "tool-highlight"; label: qsTr("Highlight"); onClicked: pdf.markSelection(false) }
                IconButton { visible: pdf.editable; name: "tool-underline"; label: qsTr("Underline"); onClicked: pdf.markSelection(true) }
                IconButton { name: "copy"; label: qsTr("Copy"); onClicked: { pdf.copySelection(); window.say(qsTr("Copied")) } }
                IconButton { name: "close"; label: qsTr("Close"); onClicked: pdf.clearSelection() }
            }
            // the annotation tapped
            ColumnLayout {
                id: chosen
                readonly property var it: pdf.selected
                visible: pdf.selectedKey !== "" && !pdf.hasSelection
                Layout.alignment: Qt.AlignHCenter
                spacing: 0
                Label {
                    objectName: "chosenComment"
                    Layout.preferredWidth: Math.min(view.width - 32, 700)
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.topMargin: 8
                    visible: text !== "" && chosen.it.type !== "text"
                    text: chosen.it.comment ?? ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    maximumLineCount: 8
                    elide: Text.ElideRight
                }
                Colors {
                    Layout.alignment: Qt.AlignHCenter
                    visible: chosen.it.editable === true && !chosen.it.picture
                    current: chosen.it.color ?? ""
                    onChosen: color => pdf.setSelectedColor(color)
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    IconButton {
                        objectName: "editComment"
                        visible: chosen.it.editable === true
                        name: "comment"
                        label: chosen.it.type === "text" ? qsTr("Edit Text") : qsTr("Comment")
                        onClicked: {
                            const key = chosen.it.key
                            dialog.ask(label, chosen.it.comment, "", t => pdf.setComment(key, t))
                        }
                    }
                    IconButton {
                        visible: (chosen.it.text ?? "") !== ""
                        name: "copy"; label: qsTr("Copy")
                        onClicked: { pdf.copySelection(); window.say(qsTr("Copied")) }
                    }
                    IconButton {
                        objectName: "removeAnnotation"
                        visible: chosen.it.editable === true
                        name: "trash"; label: qsTr("Delete")
                        onClicked: pdf.removeAnnotation(chosen.it.key)
                    }
                    IconButton { name: "close"; label: qsTr("Close"); onClicked: pdf.select("") }
                }
            }
            Colors {
                objectName: "colors"
                visible: colorButton.on && toolRow.visible
                Layout.alignment: Qt.AlignHCenter
                current: pdf.color
                onChosen: color => { pdf.color = color; colorButton.on = false }
            }
            RowLayout {
                id: toolRow
                visible: pdf.editable && !pdf.hasSelection && pdf.selectedKey === "" || pdf.tool !== Reader.Select
                Layout.alignment: Qt.AlignHCenter
                spacing: 0
                Repeater {
                    model: [{ tool: Reader.Select, name: "tool-select", label: qsTr("Select") },
                            { tool: Reader.Highlight, name: "tool-highlight", label: qsTr("Highlight") },
                            { tool: Reader.Underline, name: "tool-underline", label: qsTr("Underline") },
                            { tool: Reader.Ink, name: "tool-ink", label: qsTr("Draw") },
                            { tool: Reader.Eraser, name: "tool-eraser", label: qsTr("Erase") },
                            { tool: Reader.Text, name: "tool-text", label: qsTr("Text") },
                            { tool: Reader.Note, name: "tool-note", label: qsTr("Note") },
                            { tool: Reader.Picture, name: "tool-picture", label: qsTr("Picture") }]
                    IconButton {
                        required property var modelData
                        objectName: modelData.name
                        implicitWidth: Math.min(48, (view.width - 8) / 9)
                        name: modelData.name
                        label: modelData.label
                        on: pdf.tool === modelData.tool
                        onClicked: pdf.tool = modelData.tool
                    }
                }
                AbstractButton {
                    id: colorButton
                    property bool on: false
                    objectName: "colorButton"
                    Accessible.name: qsTr("Colour")
                    implicitWidth: Math.min(48, (view.width - 8) / 9)
                    implicitHeight: 48
                    onClicked: on = !on
                    contentItem: Item {
                        Rectangle {
                            anchors.centerIn: parent
                            width: 24; height: 24; radius: 12
                            color: pdf.color
                            border.color: Qt.alpha(view.Material.foreground, 0.4)
                        }
                    }
                }
            }
        }
    }

    TextDialog { id: dialog; objectName: "dialog" }
    Menu {
        id: pictureMenu
        onAboutToShow: window.popup = pictureMenu
        MenuItem {
            text: qsTr("Paste from the Clipboard")
            visible: view.pastes
            height: visible ? implicitHeight : 0
            onTriggered: pdf.pastePicture(view.pictureX, view.pictureY)
        }
        MenuItem {
            text: qsTr("Photo Library…")
            visible: pdf.hasPhotoLibrary()
            height: visible ? implicitHeight : 0
            onTriggered: pdf.choosePhoto(view.pictureX, view.pictureY)
        }
        MenuItem { text: pdf.hasPhotoLibrary() ? qsTr("Files…") : qsTr("Choose a Picture…"); onTriggered: pictures.open() }
    }
    FileDialog {
        id: pictures
        nameFilters: [qsTr("Pictures (*.png *.jpg *.jpeg *.gif *.webp *.bmp *.svg)")]
        // (where that would be iOS's photo library, which has a picker of its own: none)
        currentFolder: pdf.hasPhotoLibrary() ? "" : StandardPaths.standardLocations(StandardPaths.PicturesLocation)[0] ?? ""
        onAccepted: pdf.addPicture(view.pictureX, view.pictureY, selectedFile)
    }

    Drawer {
        id: lists
        objectName: "lists"
        edge: Qt.RightEdge
        // its contents keep clear of the system's bars themselves
        topPadding: 0
        bottomPadding: 0
        leftPadding: 0
        rightPadding: 0
        width: Math.min(360, window.width * 0.88)
        height: window.height
        interactive: opened
        onAboutToShow: { window.popup = lists; outline.model = pdf.outline(); if (outline.count === 0) tabs.currentIndex = 1 }
        ColumnLayout {
            anchors.fill: parent
            anchors.topMargin: window.safeTop
            anchors.bottomMargin: window.safeBottom
            anchors.rightMargin: window.safeRight
            spacing: 0
            TabBar {
                id: tabs
                Layout.fillWidth: true
                TabButton { text: qsTr("Outline") }
                TabButton { text: qsTr("Annotations") }
            }
            StackLayout {
                currentIndex: tabs.currentIndex
                ListView {
                    maximumFlickVelocity: 8000  // (iOS: 2500 without it)
                    id: outline
                    objectName: "outline"
                    clip: true
                    delegate: ItemDelegate {
                        required property var modelData
                        width: outline.width
                        leftPadding: 16 + modelData.depth * 16
                        onClicked: { lists.close(); view.goTo(modelData.y) }
                        contentItem: RowLayout {
                            Label { Layout.fillWidth: true; text: modelData.title; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                            Label { text: modelData.page; textFormat: Text.PlainText; opacity: 0.6 }
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: outline.count === 0
                        text: qsTr("This PDF has no outline.")
                        opacity: 0.6
                    }
                }
                ListView {
                    maximumFlickVelocity: 8000  // (iOS: 2500 without it)
                    id: annotations
                    objectName: "annotations"
                    clip: true
                    model: lists.visible ? pdf.annotations : []
                    delegate: ItemDelegate {
                        required property var modelData
                        width: annotations.width
                        onClicked: {
                            lists.close()
                            pdf.tool = Reader.Select
                            view.goTo(modelData.y)
                            pdf.select(modelData.key)
                        }
                        contentItem: RowLayout {
                            spacing: 10
                            Rectangle { Layout.fillHeight: true; Layout.preferredWidth: 4; radius: 2; color: modelData.color }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    text: modelData.text !== "" ? modelData.text : modelData.comment !== "" ? ""
                                        : modelData.type === "ink" ? qsTr("Drawing") : modelData.picture ? qsTr("Picture")
                                        : modelData.type === "image" ? qsTr("Area") : qsTr("Note")
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 4
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    text: modelData.comment
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    font.italic: true
                                    maximumLineCount: 6
                                    elide: Text.ElideRight
                                }
                            }
                            Label { text: modelData.page; textFormat: Text.PlainText; opacity: 0.6; Layout.alignment: Qt.AlignTop }
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: annotations.count === 0
                        text: qsTr("No annotations yet.")
                        opacity: 0.6
                    }
                }
            }
        }
    }
}
