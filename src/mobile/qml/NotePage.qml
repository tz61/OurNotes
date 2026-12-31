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
    property string place: ""  // the link to a formula or heading it is opened at; else it is where it was left
    function again() { return note.key === "" ? null : ["NotePage", { key: note.key }] }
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
        lineColor: Theme.colors.border
        ink: Theme.ink
        target: text
        seenHeight: flick.height
        seenFrom: flick.contentY - text.y
        onFailed: message => window.say(message)
        onGone: window.gone(page)
    }
    Component.onCompleted: {
        note.key = page.key
        Qt.callLater(() => {
            comeBack()
            coming = false
            const y = note.placeOf(place)
            if (y >= 0)
                lead(y)
        })
    }
    T.StackView.onActivated: if (page.key === "" && note.key === "" && !note.active) edit(0)
    // the time it is read, or written
    readonly property bool inFront: note.key !== "" && T.StackView.status === T.StackView.Active
    onInFrontChanged: App.readNow(inFront ? note.key : "", inFront ? App.noteTitle(note.key) : "")
    // Where it was left: gone to, and again as what is above gets its size (its tables, pictures that
    // come), until one moves. From then on where one is is kept.
    property bool asLeft: true
    property bool turned: false  // (the same once the device was turned: its tables are fitted again)
    property bool coming: true  // (moved by this, not by who reads)
    function comeBack() {
        const at = note.active ? 0 : asLeft ? note.lastPlace() : turned ? flick.topAt : 0
        if (at > 0)
            stay(at)
    }
    function stay(at) {  // that letter at the page's top
        const before = coming
        coming = true
        to(text.positionToRectangle(Math.min(at, text.length)).y)
        coming = before
        flick.topAt = at  // (also where the end of the note does not let it be at the top)
    }
    function moved() {
        asLeft = turned = false
        if (text.width === flick.topWidth)
            flick.topAt = flick.atTop()
        keeping.restart()
    }
    Timer { id: keeping; interval: 1500; onTriggered: note.keepPlace(flick.topAt) }  // (as a PDF's page)
    // and that it is read, for the library's "Continue Reading"
    function remember() {
        if (keeping.running) {
            keeping.stop()
            note.keepPlace(flick.topAt)
        }
        if (note.key !== "")
            App.readingNote(note.key)
    }
    Component.onDestruction: { remember(); if (inFront) App.readNow("", "") }
    Connections {
        target: Application
        function onStateChanged() { if (Application.state !== Qt.ApplicationActive) page.remember() }
    }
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
    // A keyboard's keys. True: it was one of them
    function keyed(event) {
        const word = event.modifiers & Qt.ControlModifier ? ({ [Qt.Key_B]: "bold", [Qt.Key_I]: "italic", [Qt.Key_U]: "underline" })[event.key] : undefined
        if (!note.active)
            return false
        if (event.matches(StandardKey.Undo))
            note.undo()
        else if (event.matches(StandardKey.Redo))
            note.redo()
        else if (word !== undefined)
            note.toggle(word)
        else
            return false
        return true
    }
    // The pen: where one reads, not at the note's end (one that is all in sight, or read to its end: there)
    function write() {
        const top = flick.contentY + bar.height
        if (text.height + 48 <= flick.height - bar.height || flick.contentY + flick.height >= flick.contentHeight - 60)
            edit(text.length)
        else
            edit(text.positionAt(0, top - text.y + 24))
    }
    function goTo(y) {  // of the text: at the page's top
        to(y)
        moved()
    }
    function to(y) {
        flick.contentY = Math.max(-flick.topMargin, Math.min(text.y + y - bar.height - 6, flick.contentHeight - flick.height))
    }
    // --- words in it ---
    property bool finding: false
    property var found: []
    property int here: -1
    function seek(words) {
        found = note.find(words)
        here = -1
        text.deselect()
        if (found.length > 0)
            step(1, Math.max(0, found.findIndex(f => f.y + text.y >= flick.contentY + bar.height)))
    }
    function step(by, first) {
        if (found.length === 0)
            return
        here = first ?? (here + by + found.length) % found.length
        const f = found[here]
        text.select(f.from, f.to)
        moved()
        const y = text.y + f.y
        if (y < flick.contentY + bar.height + 20 || y > flick.contentY + flick.height - Keyboard.height - 80)
            flick.contentY = Math.max(-flick.topMargin, Math.min(y - bar.height - 90, flick.contentHeight - flick.height))
    }
    onFindingChanged: if (!finding) { found = []; here = -1; text.deselect() }
    // A link to a formula or a heading of this note: gone to, and Back leads to where one was
    property var places: []
    function follow(link) {
        const y = note.placeOf(link)
        if (y === -2)
            return false
        if (y < 0) {
            window.say(qsTr("That is not in the note any more"))
            return true
        }
        places = places.concat([flick.contentY])
        lead(y)
        return true
    }
    function lead(y) {
        goTo(Math.max(0, y - 60))
        glow.y = text.y + y - 4
        glowing.restart()
    }
    function goBack() {
        if (finding) {
            finding = false
            return true
        }
        if (!note.active && places.length > 0) {
            flick.contentY = Math.max(-flick.topMargin, Math.min(places[places.length - 1], flick.contentHeight - flick.height))
            places = places.slice(0, -1)
            return true
        }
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
        // (written in, the page itself goes along to where a wide table's cell is; read, only the table)
        contentWidth: note.active ? Math.max(width, text.x + note.widest + 20) : width
        readonly property bool movesSideways: contentX > 1  // (SwipeBack leaves it alone)
        onContentWidthChanged: if (contentWidth === width) contentX = 0
        contentHeight: Math.max(text.height + 48 + (note.active ? 0 : window.safeBottom), height - topMargin)
        readonly property real gone: contentY + topMargin
        // The screen turned, its lines are longer or shorter: what was at the top stays there
        property int topAt: 0
        property real topWidth: -1  // (the width it was that with)
        function atTop() { return contentY + topMargin > 1 ? text.positionAt(0, contentY + bar.height + 8 - text.y) : 0 }
        // (at its end without a finger: the text became shorter, or the page higher)
        onContentYChanged: if (!page.coming && (moving || contentY < contentHeight - height - 1)) page.moved()
        onContentHeightChanged: Qt.callLater(page.comeBack)
        function turned() {
            const before = topWidth
            topWidth = text.width
            if (before <= 0)
                topAt = topAt || atTop()
            else if (topWidth !== before && topWidth > 0 && topAt > 0) {
                page.turned = true
                page.stay(topAt)
            }
        }
        onHeightChanged: if (note.active) follow()  // (the keyboard came)
        function come(at, along) {  // written in at a place of a table that was moved so far
            page.edit(at)
            contentX = Math.min(along, contentWidth - width)
        }
        function follow() {
            const r = text.cursorRectangle, y = text.y + r.y
            if (y < contentY + bar.height + 12)
                contentY = Math.max(-topMargin, y - bar.height - 12)
            else if (y + r.height > contentY + height - 16)
                contentY = y + r.height + 16 - height
            const left = text.x + r.x
            if (left < contentX + 16)
                contentX = Math.max(0, left - 16)
            else if (left > contentX + width - 24)
                contentX = Math.max(0, Math.min(left + 24, contentWidth) - width)
        }
        MouseArea {  // under the text: its end
            width: parent.width
            height: parent.height
            enabled: note.active
            onClicked: { text.forceActiveFocus(); text.cursorPosition = text.length; Qt.inputMethod.show() }
        }
        Rectangle {  // where a link has led, for a moment
            id: glow
            x: text.x - 8
            width: text.width + 16
            height: 44
            radius: 10
            color: Theme.tint
            opacity: 0
            SequentialAnimation {
                id: glowing
                NumberAnimation { target: glow; property: "opacity"; to: 1; duration: 120 }
                PauseAnimation { duration: 900 }
                NumberAnimation { target: glow; property: "opacity"; to: 0; duration: 500 }
            }
        }
        // What the words stand on, or beside: a quote's line, the ground of code and of a table's head
        Repeater {
            model: note.marks
            Rectangle {
                required property var modelData
                visible: modelData.y + modelData.height + text.y > flick.contentY - 50 && modelData.y + text.y < flick.contentY + flick.height + 50
                x: text.x + modelData.x
                y: text.y + modelData.y
                width: modelData.kind === 1 ? Math.min(modelData.width, text.width + 20) : modelData.width
                height: modelData.height
                radius: [1.5, 9, 5, 0][modelData.kind]
                color: [Qt.alpha(Theme.accent, 0.6), Theme.fill, Theme.fill, Qt.alpha(Theme.fill, 0.6)][modelData.kind]
            }
        }
        TextEdit {
            id: text
            Component.onCompleted: App.letScroll(this)
            persistentSelection: page.finding
            objectName: "noteText"
            x: Math.max(20 + window.safeLeft, (flick.width - width) / 2)
            y: 8
            width: Math.min(flick.width - 40 - window.safeLeft - window.safeRight, 700)
            readOnly: !note.active
            onWidthChanged: Qt.callLater(flick.turned)
            textFormat: TextEdit.RichText
            wrapMode: TextEdit.Wrap
            color: Theme.ink
            selectionColor: Theme.accent
            selectedTextColor: Theme.overAccent
            font.pixelSize: Theme.body
            onLinkActivated: link => { if (!note.active && !page.follow(link)) window.openAddress(link) }
            onCursorRectangleChanged: if (note.active) flick.follow()
            Keys.priority: Keys.BeforeItem
            Keys.onPressed: event => event.accepted = page.keyed(event)
            TapHandler {
                acceptedButtons: Qt.LeftButton
                gesturePolicy: TapHandler.DragThreshold
                onSingleTapped: point => {
                    const f = note.active ? note.formulaAt(point.position.x, point.position.y) : ({})
                    if (f.latex !== undefined)
                        formula.ask(f.latex, f.display, true, (latex, display, numbered) => note.putFormulaAs(latex, display, numbered, f.at))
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
        // A table wider than the screen is moved by a finger, and the text around it stays
        Repeater {
            model: note.active ? [] : note.wideTables
            SwipeBack {
                id: wide
                objectName: "wideTable"
                required property var modelData
                property real along: 0  // how far
                property real from: 0
                readonly property real most: Math.max(0, text.x + modelData.right + 20 - (box.x + box.width))
                readonly property bool movesSideways: along > 1 || glide.running
                readonly property real dpr: Screen.devicePixelRatio
                function to(x) { return Math.max(0, Math.min(most, x)) }
                y: text.y + modelData.y
                width: flick.width
                height: modelData.height
                active: true
                reach: width
                ways: along > 1 ? SwipeBack.Either : SwipeBack.Leftwards  // (to the right from its start: the page goes back)
                onSwipingChanged: if (swiping) { glide.stop(); from = along }
                onMoved: dx => along = to(from - dx)
                onEnded: (back, velocity) => {
                    glide.to = to(along - velocity * 0.25)
                    glide.duration = Math.min(650, 220 + Math.abs(velocity) * 0.2)
                    glide.restart()
                }
                NumberAnimation { id: glide; target: wide; property: "along"; easing.type: Easing.OutCubic }
                // (code always so: its lines end where its ground does)
                readonly property bool shows: along > 0 || modelData.code
                Rectangle { anchors.fill: parent; visible: wide.shows; color: Theme.paper }
                Item {
                    id: box
                    x: wide.modelData.code ? text.x - 10 : 0
                    width: wide.modelData.code ? text.width + 20 : wide.width
                    height: wide.height
                    clip: wide.modelData.code
                    visible: wide.shows
                    Rectangle { anchors.fill: parent; visible: wide.modelData.code; color: Theme.fill; radius: 9 }
                    Rectangle {  // a table's head
                        visible: !wide.modelData.code && height > 0
                        x: text.x + wide.modelData.left - wide.along
                        width: wide.modelData.right - wide.modelData.left
                        height: wide.modelData.header
                        color: Qt.alpha(Theme.fill, 0.6)
                    }
                    ShaderEffectSource {  // the text as it is, further along; as much of it as is seen
                        readonly property real hidden: Math.max(0, flick.contentY - wide.y)
                        readonly property real place: wide.y + hidden - flick.contentY
                        visible: wide.shows && height > 0
                        y: hidden + Math.round(place * wide.dpr) / wide.dpr - place  // (on whole pixels: as sharp)
                        width: box.width
                        height: Math.min(wide.height, flick.contentY + flick.height - wide.y) - hidden
                        sourceItem: visible ? text : null
                        sourceRect: Qt.rect(Math.round(wide.along * wide.dpr) / wide.dpr - text.x + box.x, wide.modelData.y + hidden, width, height)
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    function there(mouse) { return Qt.point(wide.along + mouse.x - text.x, wide.modelData.y + mouse.y) }
                    onClicked: mouse => {
                        glide.stop()
                        const p = there(mouse), link = text.linkAt(p.x, p.y)
                        if (link !== "")
                            window.openAddress(link)
                    }
                    onDoubleClicked: mouse => {
                        if (!note.editable)
                            return
                        const p = there(mouse)
                        flick.come(text.positionAt(p.x, p.y), wide.along)  // (and this is gone)
                    }
                }
            }
        }
        T.ScrollIndicator.vertical: Slim {}
    }
    TopBar {
        id: bar
        ground: Theme.paper
        title: page.title
        titleShown: note.active || page.finding ? 0 : Math.max(0, Math.min(1, (flick.gone - 40) / 24))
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
        IconButton { objectName: "noteContents"; visible: !note.active && !page.finding && note.headings.length > 2; name: "outline"; label: qsTr("Contents"); onClicked: contents.open() }
        IconButton { objectName: "noteEdit"; visible: !note.active && !page.finding && note.editable; name: "pen"; label: qsTr("Edit"); onClicked: page.write() }
        IconButton {
            objectName: "noteMore"
            visible: !note.active && !page.finding
            name: "more"
            label: qsTr("More")
            onClicked: more.open()
            PopMenu {
                id: more
                x: parent.width - width - 4
                y: parent.height + 2
                MenuRow { objectName: "noteFind"; menu: more; icon_: "search"; text: qsTr("Find in Note"); onClicked: { page.finding = true; findText.forceActiveFocus() } }
                property var numbers: ({ without: 0, counted: 0 })
                onAboutToShow: numbers = note.formulaNumbers()
                MenuRow { objectName: "noteNumberAll"; visible: note.editable && more.numbers.without > 0; menu: more; icon_: "formula"; text: qsTr("Number the Formulas"); onClicked: note.numberFormulas(true) }
                MenuRow { objectName: "noteNumberNone"; visible: note.editable && more.numbers.counted > 0; menu: more; icon_: "formula"; text: qsTr("Remove the Formulas' Numbers"); onClicked: note.numberFormulas(false) }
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

    Item {  // to find words, in the bar's place
        visible: page.finding
        parent: bar
        anchors.fill: parent
        anchors.topMargin: window.safeTop
        anchors.leftMargin: window.safeLeft + 12
        anchors.rightMargin: window.safeRight + 4
        onVisibleChanged: if (!visible) { findText.text = ""; Qt.inputMethod.hide() }
        SearchField {
            id: findText
            objectName: "noteFindText"
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 132
            hint: qsTr("Find in this note")
            rightPadding: 42 + (howMany.text === "" ? 0 : howMany.width + 10)
            onTypedChanged: if (page.finding) page.seek(typed)
            onAccepted: page.step(1)
        }
        Text {
            id: howMany
            objectName: "noteFound"
            anchors.right: findText.right
            anchors.rightMargin: 42
            anchors.verticalCenter: parent.verticalCenter
            text: findText.typed === "" ? "" : page.found.length === 0 ? qsTr("None") : qsTr("%1 of %2").arg(page.here + 1).arg(page.found.length)
            textFormat: Text.PlainText
            color: Theme.soft
            font.pixelSize: 13
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            IconButton { objectName: "noteFindPrevious"; name: "up"; label: qsTr("Previous"); enabled: page.found.length > 0; onClicked: page.step(-1) }
            IconButton { objectName: "noteFindNext"; name: "down"; label: qsTr("Next"); enabled: page.found.length > 0; onClicked: page.step(1) }
            IconButton { objectName: "noteFindDone"; name: "check"; label: qsTr("Done"); color: Theme.accent; onClicked: page.finding = false }
        }
    }
    Sheet {  // its headings, to go to
        id: contents
        objectName: "noteContentsSheet"
        title: qsTr("Contents")
        list: headings
        onAboutToShow: headings.look()
        ListView {
            id: headings
            objectName: "noteHeadings"
            maximumFlickVelocity: 8000  // (iOS: 2500 without it)
            anchors.fill: parent
            bottomMargin: window.safeBottom + 12
            clip: true
            model: note.headings
            property int now: -1  // the part that is read
            readonly property int least: note.headings.reduce((l, h) => Math.min(l, h.level), 6)
            function look() {
                let at = -1
                for (let i = 0; i < note.headings.length; ++i)
                    if (note.headings[i].y + text.y <= flick.contentY + bar.height + 60)
                        at = i
                now = at
                if (at >= 0)
                    Qt.callLater(() => positionViewAtIndex(at, ListView.Center))
            }
            delegate: T.AbstractButton {
                id: entry
                objectName: "noteHeadingRow"
                required property var modelData
                required property int index
                readonly property bool here: index === headings.now
                readonly property int depth: modelData.level - headings.least
                width: headings.width
                implicitHeight: Math.max(46, (drawn.visible ? drawn : words).implicitHeight + 22)
                Accessible.name: modelData.text
                onClicked: {
                    contents.close()
                    page.goTo(modelData.y)
                }
                background: Rectangle {
                    x: 8
                    width: parent.width - 16
                    height: parent.height
                    radius: 12
                    color: entry.here ? Theme.tint : Theme.ink
                    opacity: entry.here ? 1 : entry.down ? 0.06 : 0
                }
                contentItem: Item {
                    Text {
                        id: words
                        x: 20 + entry.depth * 18
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - 20
                        visible: !drawn.visible
                        text: entry.modelData.text
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: entry.here ? Theme.accent : entry.depth > 1 ? Theme.soft : Theme.ink
                        font.pixelSize: entry.depth === 0 ? Theme.body : 15
                        font.weight: entry.depth === 0 ? Font.Medium : Font.Normal
                    }
                    FormulaText {  // with its formulas
                        id: drawn
                        objectName: "headingFormulas"
                        x: words.x
                        anchors.verticalCenter: parent.verticalCenter
                        width: words.width
                        height: implicitHeight
                        visible: entry.modelData.drawn !== ""
                        text: entry.modelData.drawn
                        color: words.color
                        pixelSize: words.font.pixelSize
                        weight: words.font.weight
                    }
                }
            }
            T.ScrollIndicator.vertical: Slim {}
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
        Row {  // all of it in sight, however narrow: with little room the rarer ones are in the first's menu
            id: row
            readonly property real room: parent.width - window.safeLeft - window.safeRight - 12
            readonly property bool roomy: room >= 11 * 40 + 2 * 11
            readonly property real each: Math.min(46, (room - 2 * 11) / (roomy ? 11 : 9))
            x: window.safeLeft + 6 + (room - width) / 2
            height: 50
            Tool {
                objectName: "noteHeading"
                name: "heading"; label: qsTr("Style"); on: note.heading > 0 || !row.roomy && (note.quote || note.strike)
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
                    MenuRow { menu: styles; visible: !row.roomy; text: qsTr("Quote"); icon_: "quote"; chosen: note.quote; onClicked: note.toggleQuote() }
                    MenuRow { menu: styles; visible: !row.roomy; text: qsTr("Strike Out"); icon_: "strike"; chosen: note.strike; onClicked: note.toggle("strike") }
                }
            }
            Tool { objectName: "noteBold"; name: "bold"; label: qsTr("Bold"); on: note.bold; onClicked: note.toggle("bold") }
            Tool { name: "italic"; label: qsTr("Italic"); on: note.italic; onClicked: note.toggle("italic") }
            Tool { name: "underline"; label: qsTr("Underline"); on: note.underline; onClicked: note.toggle("underline") }
            Tool { visible: row.roomy; name: "strike"; label: qsTr("Strike Out"); on: note.strike; onClicked: note.toggle("strike") }
            Gap {}
            Tool { objectName: "noteBullets"; name: "contents"; label: qsTr("Bullets"); on: note.list === 1; onClicked: note.toggleList(1) }
            Tool { name: "numbers"; label: qsTr("Numbers"); on: note.list === 2; onClicked: note.toggleList(2) }
            Tool { visible: row.roomy; name: "quote"; label: qsTr("Quote"); on: note.quote; onClicked: note.toggleQuote() }
            Gap {}
            Tool {
                objectName: "noteLink"
                name: "link"; label: qsTr("Link"); on: note.link !== ""
                onClicked: note.link === "" && (note.formulas().length > 0 || note.headings.length > 0) ? kinds.open() : ask()
                function ask() { line.ask(qsTr("Link"), note.link, "https://", address => note.setLink(address)) }
                PopMenu {
                    id: kinds
                    y: -height - 8
                    x: Math.min(0, row.width - parent.x - width)
                    transformOrigin: T.Popup.Bottom
                    focus: false
                    property int count: 0
                    onAboutToShow: count = note.formulas().length
                    MenuRow { objectName: "linkFormula"; menu: kinds; visible: kinds.count > 0; icon_: "formula"; text: qsTr("Formula in This Note…"); onClicked: { formulas.look(); formulas.open() } }
                    MenuRow { objectName: "linkHeading"; menu: kinds; visible: note.headings.length > 0; icon_: "outline"; text: qsTr("Heading in This Note…"); onClicked: titles.open() }
                    MenuRow { objectName: "linkAddress"; menu: kinds; icon_: "link"; text: qsTr("Address…"); onClicked: kinds.parent.ask() }
                }
            }
            Tool { name: "picture"; label: qsTr("Picture"); onClicked: note.hasPhotoLibrary() ? pictureMenu.open() : pictures.open() }
            Tool {
                objectName: "noteFormula"
                name: "formula"; label: qsTr("Formula")
                onClicked: formula.ask(text.selectedText, false, false, (latex, display, numbered) => note.putFormulaAs(latex, display, numbered))
            }
        }
    }
    FormulaDialog { id: formula; objectName: "formulaDialog"; after: note.active ? text : null; onClosed: if (note.active) text.forceActiveFocus() }
    Sheet {  // the formulas to refer to, as they look
        id: formulas
        objectName: "formulaSheet"
        title: qsTr("Refer to a Formula")
        list: formulaList
        function look() { formulaList.model = note.formulas() }
        onClosed: if (note.active) text.forceActiveFocus()
        ListView {
            id: formulaList
            anchors.fill: parent
            bottomMargin: window.safeBottom + 12
            clip: true
            delegate: T.AbstractButton {
                id: one
                objectName: "formulaRow"
                required property var modelData
                width: formulaList.width
                implicitHeight: Math.max(54, shape.height + 20)
                focusPolicy: Qt.NoFocus
                Accessible.name: modelData.number + " " + modelData.latex
                onClicked: { formulas.close(); note.referToFormula(modelData.at) }
                background: Rectangle { x: 8; width: parent.width - 16; height: parent.height; radius: 12; color: Theme.ink; opacity: one.down ? 0.06 : 0 }
                contentItem: Item {
                    Text {
                        x: 16
                        width: 44
                        anchors.verticalCenter: parent.verticalCenter
                        text: one.modelData.number === "" ? "\u2013" : one.modelData.number
                        textFormat: Text.PlainText
                        color: one.modelData.number === "" ? Theme.faint : Theme.ink
                        font.pixelSize: Theme.body
                    }
                    FormulaText {
                        id: shape
                        x: 64
                        width: parent.width - 80
                        height: implicitHeight
                        anchors.verticalCenter: parent.verticalCenter
                        text: "$$" + one.modelData.latex + "$$"
                        color: Theme.ink
                        pixelSize: 17
                    }
                }
            }
        }
    }
    Sheet {
        id: titles
        objectName: "headingSheet"
        title: qsTr("Link to a Heading")
        list: titleList
        onClosed: if (note.active) text.forceActiveFocus()
        ListView {
            id: titleList
            anchors.fill: parent
            bottomMargin: window.safeBottom + 12
            clip: true
            model: note.headings
            delegate: T.AbstractButton {
                id: title_
                objectName: "titleRow"
                required property var modelData
                width: titleList.width
                implicitHeight: Math.max(48, titleDrawn.visible ? titleDrawn.implicitHeight + 20 : 0)
                focusPolicy: Qt.NoFocus
                Accessible.name: modelData.text
                onClicked: { titles.close(); note.referToHeading(modelData.text) }
                background: Rectangle { x: 8; width: parent.width - 16; height: parent.height; radius: 12; color: Theme.ink; opacity: title_.down ? 0.06 : 0 }
                contentItem: Item {
                    Text {
                        id: titleWords
                        x: 20 + (title_.modelData.level - 1) * 18
                        width: parent.width - x - 20
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !titleDrawn.visible
                        text: title_.modelData.text
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Theme.ink
                        font.pixelSize: Theme.body
                    }
                    FormulaText {
                        id: titleDrawn
                        x: titleWords.x
                        width: titleWords.width
                        height: implicitHeight
                        anchors.verticalCenter: parent.verticalCenter
                        visible: title_.modelData.drawn !== ""
                        text: title_.modelData.drawn
                        color: Theme.ink
                        pixelSize: Theme.body
                    }
                }
            }
        }
    }
    TextDialog { id: line; objectName: "lineDialog"; after: note.active ? text : null; onClosed: if (note.active) text.forceActiveFocus() }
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
