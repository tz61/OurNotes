import QtQuick
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Effects
import OurNotesMobile

ApplicationWindow {
    id: window
    objectName: "window"
    visible: true
    width: 420
    height: 860
    title: "OurNotes"
    flags: Qt.Window | Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint
    color: Theme.ground
    Material.theme: Theme.dark ? Material.Dark : Material.Light
    Material.accent: Theme.accent
    readonly property bool wide: width >= 800

    readonly property bool dark: Theme.dark
    readonly property int theme: Theme.which
    onThemeChanged: App.useTheme(theme)
    Component.onCompleted: {
        App.useTheme(theme)
        const where = App.arrival()
        if (where !== "")
            say(qsTr("The library of %1").arg(where))
        comeBack()
        openLinkThatCame()
    }

    // (each page keeps clear of the system's bars itself, so that its colours go under them)
    topPadding: 0; bottomPadding: 0; leftPadding: 0; rightPadding: 0
    // what may be under the system's bars and a camera's hole
    readonly property real safeTop: SafeArea.margins.top
    readonly property real safeBottom: Math.max(SafeArea.margins.bottom, keyboard)
    // The keyboard over the window's end (Android tells of it in the screen's pixels)
    property real keyboard: {
        if (Keyboard.told)
            return Keyboard.height
        const r = Qt.inputMethod.keyboardRectangle
        return Qt.inputMethod.visible && r.height > 0 ? Math.max(0, height - r.y / (Qt.platform.os === "android" ? Screen.devicePixelRatio : 1)) : 0
    }
    Behavior on keyboard {
        enabled: !Keyboard.told  // (iOS: the page is laid out at once, see keyboard.h)
        NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
    }
    readonly property real safeLeft: SafeArea.margins.left
    readonly property real safeRight: SafeArea.margins.right

    function openItem(key) {
        const pdf = App.pdfOf(key)
        if (pdf !== "")
            openPdf(pdf)
        else if (App.item(key).kind === "note")
            openNote(key)
        else if (App.webOf(key) !== "")
            Qt.openUrlExternally(App.webOf(key))
        else
            openDetails(key)
    }
    function openDetails(key) { stack.push("ItemPage.qml", { key: key }) }
    function editDetails(key) { stack.push("EditPage.qml", { key: key }) }
    function showTag(tag) {  // what has it, in the whole library
        stack.get(0).clearSearch()
        App.collection = ""
        App.tagged = [tag]
        stack.pop(null)
    }
    function showCollection(key) {
        stack.get(0).clearSearch()
        App.tagged = []
        App.collection = key
        stack.pop(null)
    }
    function openPdf(key) { stack.push("ReaderPage.qml", { key: key }) }
    function openMark(key, mark) { stack.push("ReaderPage.qml", { key: key, mark: mark }) }  // at an annotation of it
    function openWords(key, words, page) { stack.push("ReaderPage.qml", { key: key, words: words, wordsPage: page }) }  // found in it
    // --- links into the library (ournotes://item/...), of notes, PDFs and other apps ------------
    property string awaited: ""  // one to what is not here yet: it may come with the sync
    function openLinkThatCame() {
        const link = App.linkThatCame()
        if (link === "")
            return
        for (const p of popups)
            if (p && p.visible)
                p.close()
        openLink(link)
    }
    function openAddress(url) {
        if (/^ournotes:/i.test(url))
            openLink(url)
        else if (/^(https?|mailto):/i.test(url))
            Qt.openUrlExternally(url)
    }
    // One that signs this device in to a server: nothing is done with it before it is agreed to
    function askToSignIn(link) {
        const asked = App.signInLink(link)
        if (asked.error !== undefined) {
            say(asked.error)
            return false
        }
        if (asked.title === undefined)
            return false
        signInQuestion.link = link
        signInQuestion.title = asked.title
        signInQuestion.words = asked.words
        signInQuestion.open()
        return true
    }
    AskDialog {
        id: signInQuestion
        objectName: "askSignIn"
        property string link: ""
        yes: qsTr("Sign In")
        onAccepted: { App.signInWith(link); link = "" }
        onRejected: link = ""
    }
    Connections {
        target: CodeScanner
        function onFailed(why) { window.say(why) }
    }
    function openLink(url, synced) {
        if (/^ournotes:\/\/login\b/i.test(url)) {
            askToSignIn(url)
            return
        }
        const to = App.whereTo(url)
        awaited = ""
        if (to.key === undefined) {
            if (App.signedIn && !synced && /^ournotes:\/\/item\//i.test(url)) {
                awaited = url
                say(qsTr("Not on this device yet: syncing…"))
                App.sync()
            } else {
                say(qsTr("What this link leads to is not in your library"))
            }
            return
        }
        if (App.libraryId !== to.library)
            App.libraryId = to.library
        if (to.kind === "note") {
            const front = stack.currentItem
            if (!front || front.objectName !== "notePage" || !front.follow(url))
                stack.push("NotePage.qml", { key: to.key, place: url })
        } else if (to.kind === "annotation")
            openPlace(to.parent, { mark: to.key })
        else if (to.kind === "attachment" && App.pdfOf(to.key) === to.key)
            openPlace(to.key, to.mark !== "" ? { mark: to.mark } : to.page > 0 ? { place: { page: to.page - 1, y: to.y } } : {})
        else if (to.kind === "attachment")
            openItem(to.key)
        else
            openDetails(to.key)
    }
    function openPlace(key, where) {  // of a PDF; one that is in front goes there
        const front = stack.currentItem
        if (front && front.objectName === "readerPage" && front.key === key)
            front.turnTo(where)
        else
            stack.push("ReaderPage.qml", Object.assign({ key: key }, where))
    }
    Connections {
        target: App
        function onLinkCame() { window.openLinkThatCame() }
        function onSyncChanged() {
            if (window.awaited !== "" && !App.syncing)
                window.openLink(window.awaited, true)
        }
    }
    function openNote(key) { stack.push("NotePage.qml", { key: key }) }
    function newNote(about) {  // of an item, or in the collection shown
        stack.push("NotePage.qml", { parentKey: about, collection: about === "" ? App.collection : "" })
    }
    function trash(key) {
        App.trash(key)
        say(qsTr("Moved to the trash"), qsTr("Undo"), () => App.trash(key, false))
    }
    function restore(key) {
        App.trash(key, false)
        say(qsTr("Restored"), qsTr("Undo"), () => App.trash(key))
    }
    function moveTo(key, collection) {  // another collection
        const moved = App.move(key, collection)
        if (moved.to !== undefined)
            say((moved.from === "" ? qsTr("Added to %1") : qsTr("Moved to %1")).arg(moved.name), qsTr("Undo"), () => App.moveBack(key, moved))
    }
    // --- what is put into the library --------------------------------------------------------
    Adder {
        id: adder
        objectName: "adder"
        library: App.libraryId
        collection: App.collection
        onLibraryChanged: Qt.callLater(takeIn)
        onBegan: what => window.say(qsTr("Looking up %1…").arg(what))
        onAdded: (key, title) => window.say(qsTr("Added: %1").arg(title), qsTr("Open"), () => window.openItem(key))
        onFailed: message => window.say(message)
    }
    function addPdf() { pdfs.open() }
    function addByIdentifier() {
        identifiers.ask(qsTr("Add by DOI, arXiv ID, ISBN or PMID"), "", "10.1038/…, 1706.03762", text => {
            if (!adder.addByIdentifier(text))
                window.say(qsTr("There is no DOI, arXiv ID, ISBN or PMID in it"))
        })
    }
    FileDialog {
        id: pdfs
        title: qsTr("PDF")
        nameFilters: [qsTr("PDF files (*.pdf)")]
        onAccepted: adder.addPdf(selectedFile)
    }
    TextDialog { id: identifiers; objectName: "identifiers"; yes: qsTr("Add") }

    function openSettings() { stack.push("SettingsPage.qml") }
    function openTools() { stack.push("ToolsPage.qml") }
    function openTool(page, what) { stack.push(page + ".qml", what ?? {}) }
    function leave() { if (!stack.busy && stack.depth > 1) stack.pop() }
    // What a page shows is no more: it goes, and what is over it
    function gone(page) {
        const i = page.StackView.index
        if (i > 0)
            stack.pop(stack.get(i - 1))
    }
    // The system may end the app while it is away: what is open then is open again when it is
    // next started. (iOS shows the last picture of the app meanwhile: one is not to be thrown out
    // of the page one sees.)
    function pagesOpen() {
        const pages = []
        for (let i = 1; i < stack.depth; ++i) {
            const again = stack.get(i, StackView.ForceLoad).again()
            if (!again)
                break  // (and what was opened from it)
            pages.push(again)
        }
        return pages
    }
    function comeBack() {
        const kept = App.placeKept()
        const pages = []
        for (const [page, what] of kept === "" ? [] : JSON.parse(kept)) {
            const it = what.key !== undefined ? App.item(what.key) : undefined
            if (it && (it.key === undefined || it.trashed))
                break  // (gone meanwhile)
            pages.push(page + ".qml", page === "NotePage" ? { key: what.key } : what)  // (0.3.11 kept more of it)
        }
        if (pages.length > 0)
            stack.push(pages, StackView.Immediate)
    }
    Connections {
        target: App
        function onLeft() { App.keepPlace(JSON.stringify(window.pagesOpen())) }
    }
    // How long ago something was, as one says it
    property date now: new Date()
    Timer { interval: 20000; repeat: true; running: Application.state === Qt.ApplicationActive; onTriggered: window.now = new Date() }
    onActiveChanged: now = new Date()
    function ago(then) {
        const minutes = Math.floor((Math.max(now.getTime(), then.getTime()) - then.getTime()) / 60000)
        return minutes < 1 ? qsTr("just now") : minutes < 60 ? qsTr("%1 min ago").arg(minutes)
            : then.toDateString() === now.toDateString() ? qsTr("at %1").arg(then.toLocaleTimeString(Qt.locale(), Locale.ShortFormat))
            : qsTr("on %1").arg(then.toLocaleDateString(Qt.locale(), Locale.ShortFormat))
    }
    readonly property string synced: isNaN(App.lastSync) ? "" : qsTr("Synced %1").arg(ago(App.lastSync))
    Connections {
        target: App
        function onSyncChanged() { window.now = new Date() }
    }
    function say(message, action, run) {
        toast.text = message
        toast.action = action ?? ""
        toast.run = run ?? null
        toast.open()
    }

    // Back (Android's, Escape): what is open over the page is closed, then the page. Qt's
    // popups do not take the back key; each tells here that it opens. True: something closed.
    property var popups: []
    readonly property var popup: {  // the one in front
        for (let i = popups.length - 1; i >= 0; --i)
            if (popups[i] && popups[i].visible)
                return popups[i]
        return null
    }
    function opens(what) { popups = popups.filter(p => p && p !== what && p.visible).concat([what]) }
    function back() {
        if (popup && popup.visible) {
            popup.reject ? popup.reject() : popup.close()
            return true
        }
        if (stack.currentItem && stack.currentItem.goBack && stack.currentItem.goBack())
            return true
        if (stack.depth === 1)
            return false
        if (!stack.busy)
            stack.pop()
        return true
    }

    // --- the pages, one over the other -----------------------------------------------------
    // A page comes from the right over the one it was called from, which gives way a little; a
    // finger from the left side takes it back.
    readonly property real yields: 0.28  // of its width
    SwipeBack {
        id: swipe
        objectName: "swipe"
        anchors.fill: parent
        property Item over: null
        property Item under: null
        property real way: 0
        active: stack.depth > 1 && !stack.busy && !settling.running && !(window.popup && window.popup.visible)
        reach: stack.currentItem ? stack.currentItem.reach : 0
        inset: systemHasGesture() ? 28 : 0
        onSwipingChanged: {
            if (!swiping)
                return
            Qt.inputMethod.hide()
            over = stack.currentItem
            under = stack.get(stack.depth - 2, StackView.ForceLoad)
            way = 0
            place()
            under.visible = true
        }
        function place() {
            if (!over || !under)
                return
            const part = Math.min(1, way / width)
            over.x = way
            under.x = -width * window.yields * (1 - part)
            under.dim = 1 - part
        }
        onWayChanged: place()
        onMoved: dx => way = dx
        onEnded: (back, velocity) => {
            settling.back = back
            settling.to = back ? width : 0
            // as fast as the finger went, and no slower than a page moves by itself
            const left = Math.abs(settling.to - way)
            settling.duration = Math.max(90, Math.min(300, velocity > 0 && back ? 1.6 * 1000 * left / velocity : 300))
            settling.restart()
        }
        NumberAnimation {
            id: settling
            property bool back: false
            target: swipe
            property: "way"
            easing.type: Easing.OutCubic
            onFinished: {
                const over = swipe.over, under = swipe.under
                swipe.over = null
                swipe.under = null
                if (back && stack.currentItem === over) {
                    stack.popCurrentItem(StackView.Immediate)
                    under.x = 0
                    under.dim = 0
                } else if (stack.currentItem === over) {
                    over.x = 0
                    under.visible = false
                }
            }
        }

        StackView {
            id: stack
            objectName: "stack"
            anchors.fill: parent
            initialItem: LibraryPage {}
            focus: true
            Keys.onBackPressed: event => event.accepted = window.back() || App.stepBack()
            Keys.onEscapePressed: window.back()
            // a keyboard beside a tablet: what the page in front does with a key
            Keys.onPressed: event => {
                const page = stack.currentItem
                event.accepted = !!page && page.keyed !== undefined && !(window.popup && window.popup.visible) && page.keyed(event)
            }

            component Move: NumberAnimation {
                duration: Theme.move
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.ease
            }
            pushEnter: Transition { Move { property: "x"; from: stack.width; to: 0 } }
            pushExit: Transition {
                Move { property: "x"; from: 0; to: -stack.width * window.yields }
                Move { property: "dim"; from: 0; to: 1 }
            }
            popEnter: Transition {
                Move { property: "x"; from: -stack.width * window.yields; to: 0 }
                Move { property: "dim"; from: 1; to: 0 }
            }
            popExit: Transition { Move { property: "x"; from: 0; to: stack.width } }
        }
    }

    // (also where Android's back goes when nothing took the key, as with a popup open)
    onClosing: close => { if (back() || App.stepBack()) close.accepted = false }

    Popup {
        id: toast
        objectName: "toast"
        property alias text: message.text
        property string action: ""  // what can be done about it
        property var run: null
        parent: Overlay.overlay
        x: (parent.width - width) / 2
        y: parent.height - height - 84 - window.safeBottom
        width: Math.min(parent.width - 32, 460, message.implicitWidth + 36 + (action === "" ? 0 : act.width + 8))
        topPadding: 12; bottomPadding: 12; leftPadding: 18; rightPadding: 18
        closePolicy: Popup.CloseOnPressOutside
        onOpened: timer.restart()
        onTextChanged: timer.restart()
        Timer { id: timer; interval: Math.max(toast.action === "" ? 2200 : 5000, message.text.length * 60); onTriggered: toast.close() }
        background: Item {
            RectangularShadow { anchors.fill: parent; offset.y: 6; radius: 16; blur: 24; color: "#40000000" }
            Rectangle { anchors.fill: parent; radius: 16; color: Theme.dark ? "#e9ebf0" : "#24272e" }
        }
        contentItem: Item {
            implicitHeight: message.implicitHeight
            Text {
                id: message
                width: parent.width - (act.visible ? act.width : 0)
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.dark ? "#15171c" : "#ffffff"
                font.pixelSize: 15
                horizontalAlignment: lineCount > 1 || act.visible ? Text.AlignLeft : Text.AlignHCenter
            }
            AbstractButton {
                id: act
                objectName: "toastAction"
                visible: toast.action !== ""
                anchors.right: parent.right
                anchors.rightMargin: -10
                anchors.verticalCenter: parent.verticalCenter
                implicitWidth: actWords.implicitWidth + 24
                implicitHeight: 44
                Accessible.name: toast.action
                onClicked: { toast.close(); if (toast.run) toast.run() }
                contentItem: Item {
                    Text {
                        id: actWords
                        anchors.centerIn: parent
                        text: toast.action
                        color: Theme.dark ? "#2b5fdd" : "#9dbaff"
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }
                }
            }
        }
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160 }
            NumberAnimation { property: "scale"; from: 0.94; to: 1; duration: 200; easing.type: Easing.OutCubic }
        }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 180 } }
    }

    Connections {
        target: App
        function onSignInFailed(message) {
            let text = qsTr("Could not sign in: %1").arg(message)
            if (/verification failed/i.test(message))
                text += "\n" + qsTr("If the server's certificate is one of its own making, turn off \"Verify the certificate\".")
            window.say(text)
        }
        function onSignedInTo(server) { window.say(qsTr("Signed in to %1").arg(server)) }
    }
}
