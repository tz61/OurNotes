import QtQuick
import QtQuick.Dialogs
import QtQuick.Templates as T
import OurNotesMobile

// A note: to read, and with the pen to write in.
AppPage {
    id: page
    objectName: "notePage"
    property string key: ""         // empty: a new one, with its first words
    property string parentKey: ""   // of a new one: what it is about
    property string collection: ""  // or where it is put
    ground: Theme.paper
    title: { App.revision; return note.key === "" ? qsTr("New Note") : App.noteTitle(note.key) }

    NoteEditing {
        id: note
        objectName: "noteEditing"
        library: App.libraryId
        parentKey: page.parentKey
        collection: page.collection
        ground: Theme.paper
        linkColor: Theme.accent
        lineColor: Theme.dark ? "#3b3f49" : "#d3d7de"
        headColor: Theme.dark ? "#1e2026" : "#f3f4f7"
        ink: Theme.ink
        target: text
        onFailed: message => window.say(message)
        onGone: window.gone(page)
    }
    Component.onCompleted: note.key = page.key
    T.StackView.onActivated: if (page.key === "" && note.key === "" && !note.active) edit(0)
    function edit(at) {
        note.active = true
        text.forceActiveFocus()
        if (at >= 0)
            text.cursorPosition = at
        Qt.inputMethod.show()
    }
    function finish() {
        note.active = false
        text.deselect()
        page.forceActiveFocus()
        Qt.inputMethod.hide()
    }
    function goBack() {
        if (!note.active)
            return false
        finish()
        return note.key !== ""  // (a new one left empty: gone with its page)
    }

    Flickable {
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        id: flick
        anchors.fill: parent
        anchors.bottomMargin: note.active ? tools.height : 0
        topMargin: bar.height
        property real above: topMargin  // (it changes as the device is turned: the top stays in sight)
        onTopMarginChanged: { if (contentY <= 2 - above) contentY = -topMargin; above = topMargin }
        contentWidth: width
        contentHeight: Math.max(text.height + 48 + (note.active ? 0 : window.safeBottom), height - topMargin)
        readonly property real gone: contentY + topMargin
        onHeightChanged: if (note.active) follow()  // (the keyboard came)
        function follow() {
            const r = text.cursorRectangle, y = text.y + r.y
            if (y < contentY + bar.height + 12)
                contentY = Math.max(-topMargin, y - bar.height - 12)
            else if (y + r.height > contentY + height - 16)
                contentY = y + r.height + 16 - height
        }
        MouseArea {  // under the text: its end
            width: parent.width
            height: parent.height
            enabled: note.active
            onClicked: { text.forceActiveFocus(); text.cursorPosition = text.length; Qt.inputMethod.show() }
        }
        TextEdit {
            id: text
            Component.onCompleted: App.letScroll(this)
            objectName: "noteText"
            x: Math.max(20 + window.safeLeft, (flick.width - width) / 2)
            y: 8
            width: Math.min(flick.width - 40 - window.safeLeft - window.safeRight, 700)
            readOnly: !note.active
            textFormat: TextEdit.RichText
            wrapMode: TextEdit.Wrap
            color: Theme.ink
            selectionColor: Theme.accent
            selectedTextColor: Theme.overAccent
            font.pixelSize: Theme.body
            onLinkActivated: link => { if (!note.active && /^(https?|mailto):/.test(link)) Qt.openUrlExternally(link) }
            onCursorRectangleChanged: if (note.active) flick.follow()
            TapHandler {
                acceptedButtons: Qt.LeftButton
                gesturePolicy: TapHandler.DragThreshold
                onSingleTapped: point => {
                    const f = note.active ? note.formulaAt(point.position.x, point.position.y) : ({})
                    if (f.latex !== undefined)
                        formula.ask(f.latex, f.display, true, (latex, display) => note.putFormula(latex, display, f.at))
                }
                onDoubleTapped: point => {
                    if (!note.active && note.editable)
                        page.edit(text.positionAt(point.position.x, point.position.y))
                }
            }
            Text {
                visible: note.active && text.length === 0 && text.preeditText === ""
                text: qsTr("Write something…")
                color: Theme.faint
                font.pixelSize: Theme.body
            }
        }
        T.ScrollIndicator.vertical: Slim {}
    }
    TopBar {
        id: bar
        ground: Theme.paper
        title: page.title
        titleShown: note.active ? 0 : Math.max(0, Math.min(1, (flick.gone - 40) / 24))
        raised: flick.gone > 4
        onBack: { if (note.active) page.finish(); window.leave() }
        IconButton { visible: note.active; enabled: note.canUndo; name: "undo"; label: qsTr("Undo"); focusPolicy: Qt.NoFocus; onClicked: note.undo() }
        IconButton { visible: note.active; enabled: note.canRedo; name: "redo"; label: qsTr("Redo"); focusPolicy: Qt.NoFocus; onClicked: note.redo() }
        Item {  // (it ends where the page's lines do)
            visible: note.active
            width: done.width + 16
            height: Theme.touch
            PillButton {
                id: done
                objectName: "noteDone"
                x: 6
                anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 34
                implicitWidth: 74
                text: qsTr("Done")
                onClicked: page.finish()
            }
        }
        IconButton { objectName: "noteEdit"; visible: !note.active && note.editable; name: "pen"; label: qsTr("Edit"); onClicked: page.edit(-1) }
        IconButton {
            objectName: "noteMore"
            visible: !note.active
            name: "more"
            label: qsTr("More")
            onClicked: more.open()
            PopMenu {
                id: more
                x: parent.width - width - 4
                y: parent.height + 2
                MenuRow { menu: more; icon_: "copy"; text: qsTr("Copy Text"); onClicked: { App.copy(text.getText(0, text.length)); window.say(qsTr("Copied")) } }
                MenuRow {
                    objectName: "noteTrash"
                    visible: note.editable && note.key !== ""
                    menu: more
                    icon_: "trash"
                    danger: true
                    text: qsTr("Move to Trash")
                    onClicked: window.trash(note.key)
                }
            }
        }
    }

    // --- the bar over the keyboard -------------------------------------------------------------
    component Tool: IconButton { focusPolicy: Qt.NoFocus; anchors.verticalCenter: parent.verticalCenter; iconSize: 22; round: 12; width: row.each }
    component Gap: Item {
        width: 11; height: 50
        Rectangle { anchors.centerIn: parent; width: 1; height: 22; color: Theme.line }
    }
    Rectangle {
        id: tools
        objectName: "noteTools"
        visible: note.active
        anchors.bottom: parent.bottom
        width: parent.width
        height: 50 + window.safeBottom
        color: Theme.raised
        Rectangle { width: parent.width; height: 1; color: Theme.line }
        MouseArea { anchors.fill: parent }
        // (iOS: comes up with the keyboard, over the page laid out already)
        transform: Translate { id: below }
        NumberAnimation { id: rise; target: below; property: "y"; to: 0; duration: 260; easing.type: Easing.OutCubic }
        Connections {
            target: Keyboard
            property real was: 0
            Component.onCompleted: was = Keyboard.height
            function onHeightChanged() {
                if (Keyboard.height > was && note.active) {
                    below.y = Keyboard.height - was
                    rise.restart()
                }
                was = Keyboard.height
            }
        }
        Flickable {
            id: row
            readonly property real room: parent.width - window.safeLeft - window.safeRight - 12 - always.width
            // (where they have no room, one is cut in half: there is more)
            readonly property real each: room >= 10 * 42 + 11 ? 42 : (room - 11) / 8.5
            x: window.safeLeft + 6 + Math.max(0, (room - contentWidth) / 2)
            width: Math.min(contentWidth, room)
            clip: contentWidth > width
            height: 50
            contentWidth: buttons.width
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.DragOverBounds
            Row {
                id: buttons
                height: 50
                Tool {
                    objectName: "noteHeading"
                    name: "heading"; label: qsTr("Heading"); on: note.heading > 0
                    onClicked: styles.open()
                    PopMenu {
                        id: styles
                        y: -height - 8
                        transformOrigin: T.Popup.BottomLeft
                        focus: false
                        Repeater {
                            model: [qsTr("Text"), qsTr("Heading 1"), qsTr("Heading 2"), qsTr("Heading 3")]
                            MenuRow {
                                required property string modelData
                                required property int index
                                menu: styles
                                text: modelData
                                chosen: Math.min(3, note.heading) === index
                                onClicked: note.setHeading(index)
                            }
                        }
                    }
                }
                Tool { objectName: "noteBold"; name: "bold"; label: qsTr("Bold"); on: note.bold; onClicked: note.toggle("bold") }
                Tool { name: "italic"; label: qsTr("Italic"); on: note.italic; onClicked: note.toggle("italic") }
                Tool { name: "underline"; label: qsTr("Underline"); on: note.underline; onClicked: note.toggle("underline") }
                Tool { name: "strike"; label: qsTr("Strike Out"); on: note.strike; onClicked: note.toggle("strike") }
                Gap {}
                Tool { objectName: "noteBullets"; name: "contents"; label: qsTr("Bullets"); on: note.list === 1; onClicked: note.toggleList(1) }
                Tool { name: "numbers"; label: qsTr("Numbers"); on: note.list === 2; onClicked: note.toggleList(2) }
                Tool { name: "quote"; label: qsTr("Quote"); on: note.quote; onClicked: note.toggleQuote() }
                Tool { name: "picture"; label: qsTr("Picture"); onClicked: note.hasPhotoLibrary() ? pictureMenu.open() : pictures.open() }
                Tool {
                    name: "link"; label: qsTr("Link"); on: note.link() !== ""
                    onClicked: line.ask(qsTr("Link"), note.link(), "https://", address => note.setLink(address))
                }
            }
        }
        Row {  // whatever the rest is scrolled to
            id: always
            x: row.x + row.width
            height: 50
            Gap {}
            Tool {
                width: 42
                objectName: "noteFormula"
                name: "formula"; label: qsTr("Formula")
                onClicked: formula.ask(text.selectedText, false, false, (latex, display) => note.putFormula(latex, display))
            }
        }
    }
    FormulaDialog { id: formula; objectName: "formulaDialog"; onClosed: if (note.active) text.forceActiveFocus() }
    TextDialog { id: line; onClosed: if (note.active) text.forceActiveFocus() }
    AskDialog {
        id: pictureMenu
        title: qsTr("Picture in the Note")
        only: true
        Column {
            width: parent.width
            spacing: 8
            PillButton { width: parent.width; kind: "quiet"; icon_: "picture"; text: qsTr("Photo Library…"); onClicked: { pictureMenu.close(); note.choosePhoto() } }
            PillButton { width: parent.width; kind: "quiet"; icon_: "folder"; text: qsTr("Files…"); onClicked: { pictureMenu.close(); pictures.open() } }
        }
    }
    FileDialog {
        id: pictures
        title: qsTr("Picture")
        nameFilters: [qsTr("Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.gif *.heic)")]
        onAccepted: note.addPicture(selectedFile)
    }
}
