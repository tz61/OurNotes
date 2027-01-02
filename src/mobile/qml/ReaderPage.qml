import QtQuick
import QtQuick.Dialogs
import QtQuick.Templates as T
import QtCore
import OurNotesMobile

AppPage {
    id: view
    objectName: "readerPage"
    required property string key
    property string mark: ""  // the annotation to open it at
    property string words: ""  // or words found in it, and the page they are on
    property int wordsPage: 0
    property var place: null  // or a place in it: {page, y: points from the page's top}
    property var back: null  // or as it was when the app was left
    function again() {
        return ["ReaderPage", placed ? { key: key, back: { x: docX(0), y: topY, fits: fits, zoom: zoom / fitZoom, bars: bars } } : { key: key, back: back }]
    }
    // from the side only: the rest of the page is for the document
    reach: 32

    // The view: `zoom` in pixels per point; the document's first point is at `leftEdge`,
    // `topEdge`. The document goes under the bars, which can be away.
    property real zoom: 1
    property bool fits: true  // as wide as the screen, also after it is turned
    // (the whole page, or its text with a little room at its sides)
    property rect span: Qt.rect(0, 0, 0, 0)
    readonly property bool byText: App.fitsText && span.width > 0
    // (between what is cut out of a turned phone's screen: words under a camera cannot be read. A
    // page larger than that goes on under it, and can be moved out from there)
    readonly property real clearLeft: window.safeLeft
    readonly property real clear: Math.max(1, flick.width - window.safeLeft - window.safeRight)
    onClearChanged: Qt.callLater(refit)
    onClearLeftChanged: Qt.callLater(refit)
    readonly property real pageZoom: pdf.contentWidth > 0 ? clear / pdf.contentWidth : 1
    readonly property real fitZoom: byText ? Math.max(pageZoom, Math.min(clear / (span.width + 2 * beside), pageZoom * 3)) : pageZoom
    readonly property real fitX: byText ? Math.max(0, (span.x + span.width / 2) * fitZoom - clear / 2) : 0
    readonly property real beside: 9  // points
    function fitText(on) {
        App.fitsText = on
        lookForText()
        const y = topY
        fits = true
        zoom = fitZoom
        scrollTo(fitX, 6 + y * zoom)
        look()
    }
    function lookForText() { span = App.fitsText && pdf.ready ? pdf.textSpan() : Qt.rect(0, 0, 0, 0) }
    readonly property real leftEdge: clearLeft + Math.max(0, (clear - pdf.contentWidth * zoom) / 2)
    readonly property real topEdge: bar.height + 6
    readonly property real bottomEdge: window.safeBottom + 92
    property bool placed: false
    property real topY: 0  // what is at the top, under the bar, in the document
    readonly property int page: pdf.pageAt(topY + flick.height * 0.3 / zoom)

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
        const was = flick.contentY
        flick.contentX = Math.max(0, Math.min(x, flick.contentWidth - flick.width))
        flick.contentY = Math.max(0, Math.min(y, flick.contentHeight - flick.height))
        return flick.contentY - was
    }
    function goTo(y) { scrollTo(flick.contentX, 6 + y * zoom - 24) }
    function goToPage(n) { goTo(pdf.pageTop(n) + 24 / zoom - 6 / zoom) }
    function zoomAt(x, y, to) {
        const dx = docX(x), dy = docY(y)
        zoom = Math.max(pageZoom * 0.5, Math.min(to, pageZoom * 10))
        fits = Math.abs(zoom - fitZoom) < fitZoom * 0.02
        if (fits)
            zoom = fitZoom
        scrollTo(fits ? fitX : dx * zoom + leftEdge - x, dy * zoom + topEdge - y)
    }
    // Two taps: the column under them as wide as the screen; again: the page
    function zoomInto(x, y) {
        const column = zoom < fitZoom * 1.15 || zoom < pageZoom * 1.15 ? pdf.columnAt(docX(x), docY(y)) : Qt.rect(0, 0, 0, 0)
        const to = column.width > 60 ? Math.min(clear / (column.width + 2 * beside), pageZoom * 4) : 0
        if (to > zoom * 1.12) {
            // (the point that stays in its place while the column comes to have the screen's width)
            const at = (clearLeft + to * ((flick.contentX - leftEdge) / zoom - (column.x - beside))) / (1 - to / zoom)
            zoomTo(at, y, to)
        } else {
            zoomTo(x, y, zoom < fitZoom * 1.15 ? pageZoom * 2 : fitZoom)
        }
    }
    // --- back to where a link was followed from, and forward again ---------------------------
    property var behind: []
    property var ahead: []
    property bool offered: false  // the way back, also with the bars away: until one reads on
    function here() { return { x: docX(0), y: topY, fits: fits, zoom: zoom / fitZoom, page: page } }
    function leavePlace() {  // for another in it
        Qt.callLater(wandered)
        behind = behind.slice(-99).concat([here()])
        ahead = []
        travel = 0
        offered = true
    }
    function step(back) {
        const from = back ? behind : ahead
        if (from.length === 0)
            return
        const to = from[from.length - 1], now = here()
        behind = back ? behind.slice(0, -1) : behind.concat([now])
        ahead = back ? ahead.concat([now]) : ahead.slice(0, -1)
        glide.stop()
        zooming.stop()
        takeUp(to)
        travel = 0
        offered = true
    }
    function takeUp(was) {
        fits = was.fits
        zoom = fits ? fitZoom : fitZoom * was.zoom
        scrollTo(fits ? fitX : was.x * zoom + leftEdge, 6 + was.y * zoom)
    }
    function follow(link) {
        card.close()
        if (link.page === undefined) {
            window.openAddress(link.url)
            return
        }
        leavePlace()
        // (zoomed in, the column may be beside what is seen)
        const text = viewRect(Qt.rect(link.left, link.y, link.width, 0))
        const seen = text.x >= clearLeft - 1 && text.x + text.width <= clearLeft + clear + 1
        scrollTo(seen ? flick.contentX : flick.contentX + text.x - clearLeft, 6 + link.y * zoom - 24)
    }

    // To an annotation or a place, as given with the page, once it is open
    function turnTo(where) {
        mark = where.mark ?? ""
        place = where.place ?? null
        if (placed && (mark !== "" || place)) {
            leavePlace()
            arrive()
        }
    }
    function arrive() {
        const at = mark !== "" ? pdf.annotations.find(a => a.key === mark) : undefined
        const to = place
        mark = ""
        place = null
        if (at) {
            scrollTo(fitX, 6 + at.y * zoom - flick.height * 0.25)
            pdf.select(at.key)
        } else if (to && to.page < pdf.pageCount) {
            // (a place on the page is not right under the bar)
            scrollTo(fits ? fitX : flick.contentX, 6 + (pdf.pageTop(to.page) + to.y) * zoom - (to.y > 0 ? flick.height * 0.2 : 0))
        } else {
            return false
        }
        return true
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
            const found = words
            words = ""
            const was = back
            back = null
            if (was) {
                bars = was.bars
                takeUp(was)
                look()
                return
            }
            const y = found !== "" ? pdf.pagePlace(wordsPage).y : last.y
            if (!arrive())
                scrollTo(fitX, y > 0 ? 6 + y * zoom : 0)
            if (found !== "") {
                finding = true
                findText.text = found
                pdf.find(found, false, wordsPage)
            }
        } else {
            scrollTo(fits ? fitX : flick.contentX, 6 + y * zoom)
        }
        look()
    }
    function look() {
        if (!placed)
            return
        topY = docY(bar.height)
        card.close()
        show(false)
        settle.restart()
    }
    function show(settled) {
        pdf.show(Qt.rect(docX(0), docY(0), flick.width / zoom, flick.height / zoom),
                    zoom * Screen.devicePixelRatio, settled)
    }

    // --- reading aloud ------------------------------------------------------------------------
    // The page goes along with the word that is said, until it is scrolled away from it; a tap on
    // a word, or a button of the bar at the bottom, and it does again.
    readonly property bool aloud: pdf.voice !== Reader.Silent
    property bool along: true
    function followVoice() {
        along = true
        looksAround.stop()
    }
    function readFromHere() {
        followVoice()
        pdf.readAloud(Qt.rect(docX(0), docY(bars ? bar.height : window.safeTop), flick.width / zoom, (reading.y - (bars ? bar.height : window.safeTop)) / zoom))
    }
    function wordPlace() { return viewRect(pdf.spokenWord[0]) }
    function wandered() {  // the page was moved by hand
        if (!aloud || pdf.spokenWord.length === 0)
            return
        const word = wordPlace()
        along = word.y + word.height > (bars ? bar.height : window.safeTop) && word.y < reading.y
        middle.stop()
        looksAround.restart()
    }
    // Where the column of text the word is in is higher or wider than there is room for, the word stays in
    // the middle that way, and the page glides under it; a column that fits is only brought into sight.
    // (Half a page in a paper of two columns, else the whole page's text.)
    function goAlong() {
        if (!aloud || !along || pdf.spokenWord.length === 0 || Application.state !== Qt.ApplicationActive || !inFront || area.busy || raise.running || zooming.running)
            return
        const word = wordPlace(), top = (bars ? bar.height : window.safeTop) + 14, bottom = reading.y - 14
        const inSight = word.y >= top && word.y + word.height <= bottom && word.x >= clearLeft + 2 && word.x + word.width <= clearLeft + clear - 2
        if (looksAround.running && inSight)
            return
        const column = pdf.spokenColumn.width > 0 ? viewRect(pdf.spokenColumn) : word
        let x = middle.running ? middle.toX : flick.contentX, y = middle.running ? middle.toY : flick.contentY
        if (column.width > clear)
            x = flick.contentX + word.x + word.width / 2 - clearLeft - clear / 2
        else if (word.x < clearLeft + 2 || word.x + word.width > clearLeft + clear - 2)
            x = flick.contentX + column.x + column.width / 2 - clearLeft - clear / 2
        if (column.height > bottom - top)
            y = flick.contentY + word.y + word.height / 2 - (top + bottom) / 2
        else if (word.y < top || word.y + word.height > bottom)
            y = flick.contentY + column.y + column.height / 2 - (top + bottom) / 2
        glide.stop()
        middle.go(x, y)
    }
    Timer { id: looksAround; interval: 2500; onTriggered: view.goAlong() }  // the page was moved by hand: a while for that
    // As if a spring drew the page there: the next word may come while it is still on its way
    FrameAnimation {
        id: middle
        property real toX
        property real toY
        property real vx: 0  // pixels a second
        property real vy: 0
        function go(x, y) {
            toX = Math.max(0, Math.min(x, flick.contentWidth - flick.width))
            toY = Math.max(0, Math.min(y, flick.contentHeight - flick.height))
            if (!running && Math.abs(toX - flick.contentX) + Math.abs(toY - flick.contentY) >= 0.4) {
                vx = vy = 0
                start()
            }
        }
        onTriggered: {
            if (area.busy || !view.aloud || !view.along) {
                stop()
                return
            }
            const t = Math.min(frameTime, 0.05), pull = 10, left = Math.exp(-pull * t)
            const x = flick.contentX - toX, y = flick.contentY - toY, dx = (vx + pull * x) * t, dy = (vy + pull * y) * t
            vx = (vx - pull * dx) * left
            vy = (vy - pull * dy) * left
            flick.contentX = toX + (x + dx) * left
            flick.contentY = toY + (y + dy) * left
            if (Math.abs(x) + Math.abs(y) < 0.4 && Math.abs(vx) + Math.abs(vy) < 4)
                stop()
        }
    }
    // Listened to with the page in front, it is being read
    readonly property bool listenedTo: inFront && pdf.voice === Reader.Speaking
    onListenedToChanged: App.listening = listenedTo

    // --- the bars ----------------------------------------------------------------------------
    // Away while one reads: a scroll, up or down, takes them away and never brings them back. A
    // tap on the page does both. They stay while there is something to do with them.
    property bool bars: true
    readonly property bool needed: !pdf.ready || pdf.tool !== Reader.Select || pdf.hasSelection || pdf.selectedKey !== "" || finding
    property bool finding: false
    // the bar on a small phone with something to undo: first Find, then the lists go into the menu,
    // so that the title keeps some room
    readonly property bool scarce: width < 390 && pdf.editable && pdf.canUndo
    property real travel: 0
    onNeededChanged: {
        travel = 0
        if (needed)
            bars = true
    }
    function travelled(dy) {
        wandered()
        if (dy === 0)
            return
        travel += Math.abs(dy)
        if (travel > 80)
            offered = false
        if (travel > 80 && !needed)
            bars = false
    }
    // The first of two taps is a tap as well: what it does waits for the second a little. (One
    // that comes later than that still finds the bars as they were before.)
    Timer {
        id: toggling
        property bool were: true
        interval: 180
        onTriggered: if (!view.needed) view.bars = !were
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
            view.travelled(view.moveTo(x - vx * (1 - left) / slowing, y - vy * (1 - left) / slowing))
            vx *= left
            vy *= left
            if (Math.max(Math.abs(vx), Math.abs(vy)) < 15 || (flick.contentX === x && flick.contentY === y))
                stop()
        }
    }
    // One finger selects also what is not in sight: held at the edge, it brings the page along, the
    // faster the nearer to the edge, as far as the selection can go.
    FrameAnimation {
        id: edge
        property point finger
        property point from  // where it began: a word near the edge does not run away
        property var reach: null  // selects up to where the finger is
        property rect limits
        property real vx: 0  // pixels a second
        property real vy: 0
        function begin(x, y) {
            from = Qt.point(x, y)
            limits = pdf.selectable()
        }
        // How fast, for a finger `way` pixels into the `room` before the edge
        function speed(way, room) {
            const part = Math.max(0, Math.min(1, way / Math.max(24, room)))
            return part > 0 ? 50 + 950 * part * part : 0
        }
        function follow(x, y, reach_) {
            finger = Qt.point(x, y)
            reach = reach_
            const top = bar.height + 36, bottom = view.height - view.bottomEdge - 28
            const left = view.clearLeft + 26, right = view.clearLeft + view.clear - 26
            vy = speed(y - Math.max(bottom, from.y + 8), view.height - window.safeBottom - 24 - bottom)
                - speed(Math.min(top, from.y - 8) - y, top - window.safeTop - 16)
            vx = (speed(x - Math.max(right, from.x + 8), 26) - speed(Math.min(left, from.x - 8) - x, 26)) / 3
            running = vx !== 0 || vy !== 0
        }
        function end() {
            stop()
            reach = null
        }
        onTriggered: {
            const t = Math.min(frameTime, 0.05), all = view.viewRect(limits)
            // (what is left of it beyond the edge, and a little room)
            const down = all.y + all.height + 12 - (view.height - view.bottomEdge), up = bar.height + 12 - all.y
            // (to the end of a line, the finger is near the edge as well: only at the very edge does it go
            // on to the next column)
            const other = finger.x < view.clearLeft + 10 || finger.x > view.clearLeft + view.clear - 10
            const page = pdf.pagePlace(pdf.pageAt(limits.y)), text = view.span.width > 0 ? view.span : page
            const wide = other ? view.viewRect(Qt.rect(Math.min(text.x, limits.x), limits.y, Math.max(text.x + text.width, limits.x + limits.width) - Math.min(text.x, limits.x), 0)) : all
            const right = wide.x + wide.width + view.beside - (view.clearLeft + view.clear), left = view.clearLeft + view.beside - wide.x
            const dx = vx > 0 ? Math.min(vx * t, Math.max(0, right)) : Math.max(vx * t, -Math.max(0, left))
            const dy = vy > 0 ? Math.min(vy * t, Math.max(0, down)) : Math.max(vy * t, -Math.max(0, up))
            if (dx === 0 && dy === 0)
                return
            view.moveTo(flick.contentX + dx, flick.contentY + dy)
            if (reach)
                reach(finger.x, finger.y)
        }
    }
    // To another zoom, in steps the eye can follow
    NumberAnimation {
        id: zooming
        property real x
        property real y
        target: view
        property: "zoomStep"
        duration: 260
        easing.type: Easing.OutCubic
    }
    property real zoomStep: 0
    onZoomStepChanged: if (zooming.running) zoomAt(zooming.x, zooming.y, zoomStep)
    function zoomTo(x, y, to) {
        zooming.stop()
        zoomStep = zoom
        zooming.x = x
        zooming.y = y
        zooming.from = zoom
        zooming.to = to
        zooming.start()
    }

    Timer {
        id: settle
        interval: 140
        onTriggered: {
            if (area.busy || glide.running || zooming.running || scroller.held) {
                restart()
                return
            }
            view.show(true)
            pdf.savePlace(view.topY, view.page)
            // (scrolled away from what was tapped: it is done with)
            if (pdf.selectedKey !== "" && !dialog.visible && (frame.y > view.height || frame.y + frame.height < 0))
                pdf.select("")
        }
    }

    Reader {
        id: pdf
        objectName: "reader"
        inSight: view.visible
        onOpened: { view.behind = []; view.ahead = []; view.placed = false; view.fits = true; view.lookForText(); Qt.callLater(view.refit) }
        onGoTo: y => view.goTo(y)
        onFailed: message => window.say(message)
        onLinkTapped: link => card.show(link, view.viewRect(link.box))
        onTextWanted: (x, y) => dialog.ask(qsTr("Text on the Page"), "", qsTr("Text; formulas as $…$"),
            t => pdf.addText(x, y, t))
        onNoteWanted: (x, y) => dialog.ask(qsTr("Note"), "", qsTr("Comment"), t => pdf.addNote(x, y, t))
        onPictureWanted: (x, y) => {
            view.pictureX = x
            view.pictureY = y
            view.pastes = pdf.clipboardHasPicture()
            if (view.pastes || pdf.hasPhotoLibrary())
                pictureMenu.open()
            else
                pictures.open()
        }
        onToolChanged: { inkwell.shown = false; translation.close() }
        onSelectionChanged: if (translation.shown && pdf.hasSelection) another.restart()
        onSelectedChanged: if (pdf.selectedKey !== "") translation.close()
        onSpokenChanged: view.goAlong()
        onVoiceChanged: if (pdf.voice !== Reader.Silent && pdf.tool !== Reader.Select) pdf.tool = Reader.Select  // (the tools are away)
    }
    property bool pastes: false
    property real pictureX: 0
    property real pictureY: 0

    property bool fetching: false
    property string problem: ""
    function begin() {
        if (App.fileHere(key)) {
            pdf.open(App.libraryId, key)
        } else {
            fetching = true
            App.fetchFile(key)
        }
    }
    Component.onCompleted: begin()
    Connections {
        target: App
        function onFileReady(key) {
            if (key !== view.key || !view.fetching)
                return
            view.fetching = false
            pdf.open(App.libraryId, key)
        }
        function onFileFailed(key, message) {
            if (key !== view.key || !view.fetching)
                return
            view.fetching = false
            view.problem = message
        }
    }
    // where it is read, for the library's "Continue Reading"
    function remember() { if (pdf.ready) App.reading(key, page, pdf.pageCount) }
    Component.onDestruction: { remember(); if (listenedTo) App.listening = false; if (inFront) App.readNow("", "") }
    // and the time of it
    readonly property bool inFront: pdf.ready && T.StackView.status === T.StackView.Active
    onInFrontChanged: {
        App.readNow(inFront ? key : "", pdf.title)
        Qt.callLater(goAlong)
    }
    Connections {
        target: Application
        function onStateChanged() { if (Application.state !== Qt.ApplicationActive) view.remember() }
    }
    // A keyboard's keys. True: it was one of them
    function keyed(event) {
        const screen = (flick.height - bar.height) * 0.9, back = event.modifiers & Qt.ShiftModifier
        if (!pdf.ready)
            return false
        if (finding && [Qt.Key_Space, Qt.Key_Home, Qt.Key_End, Qt.Key_Left, Qt.Key_Right].includes(event.key))
            return false  // (of the words to find)
        if (event.matches(StandardKey.Find))
            find()
        else if (event.matches(StandardKey.Undo) && pdf.canUndo)
            pdf.undo()
        else if (event.matches(StandardKey.Redo) && pdf.canRedo)
            pdf.redo()
        else if (event.matches(StandardKey.Copy) && pdf.hasSelection)
            pdf.copySelection()
        else if (event.matches(StandardKey.ZoomIn))
            zoomTo(flick.width / 2, flick.height / 2, zoom * 1.25)
        else if (event.matches(StandardKey.ZoomOut))
            zoomTo(flick.width / 2, flick.height / 2, zoom / 1.25)
        else if (event.key === Qt.Key_0 && event.modifiers & Qt.ControlModifier)
            zoomTo(flick.width / 2, flick.height / 2, fitZoom)
        else if (event.key === Qt.Key_Space && aloud && !back) {
            followVoice()
            pdf.pauseReading()
        } else if (event.key === Qt.Key_Escape && aloud)
            pdf.endReading()
        else if (event.key === Qt.Key_Space || event.key === Qt.Key_PageDown || event.key === Qt.Key_PageUp)
            scrollBy(event.key === Qt.Key_PageUp || back ? -screen : screen)
        else if (event.key === Qt.Key_Down || event.key === Qt.Key_Up)
            scrollBy(event.key === Qt.Key_Up ? -120 : 120)
        else if (event.key === Qt.Key_Home || event.key === Qt.Key_End)
            scrollTo(flick.contentX, event.key === Qt.Key_Home ? 0 : flick.contentHeight)
        else if ((event.key === Qt.Key_Left || event.key === Qt.Key_Right) && event.modifiers & Qt.ControlModifier)
            step(event.key === Qt.Key_Left)
        else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right)
            goToPage(Math.max(0, Math.min(pdf.pageCount - 1, page + (event.key === Qt.Key_Left ? -1 : 1))))
        else
            return false
        return true
    }
    function find() { finding = true; findText.forceActiveFocus() }
    function seek(backwards) {  // the words in the field, also those the keyboard still holds (pinyin)
        const seen = findText.typed
        Qt.inputMethod.commit()
        pdf.find(findText.text !== "" ? findText.text : seen, backwards)
    }
    function scrollBy(dy) {
        glide.stop()
        const from = raise.running ? raise.to : flick.contentY  // (a key held: on from where it goes)
        raise.stop()
        raise.from = flick.contentY
        raise.to = Math.max(0, Math.min(from + dy, flick.contentHeight - flick.height))
        raise.restart()
        travelled(dy)
    }
    // Back (the system's): what is open in the page first. True: something was
    function goBack() {
        if (card.shown)
            card.close()
        else if (inkwell.shown && tools.shown)
            inkwell.shown = false
        else if (finding)
            finding = false
        else if (translation.shown)
            translation.close()
        else if (pdf.hasSelection)
            pdf.clearSelection()
        else if (pdf.selectedKey !== "")
            pdf.select("")
        else if (aloud)
            pdf.endReading()
        else
            return false
        return true
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.desk
    }

    Flickable {
        id: flick
        objectName: "flick"
        anchors.fill: parent
        interactive: false  // TouchArea scrolls it
        contentWidth: Math.max(width, pdf.contentWidth * view.zoom + window.safeLeft + window.safeRight)
        contentHeight: Math.max(height, pdf.contentHeight * view.zoom + view.topEdge + view.bottomEdge)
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
    }

    Item {  // over the pages, in the view's coordinates
        id: overlay
        anchors.fill: parent
        clip: true

        TouchArea {
            id: area
            objectName: "touchArea"
            anchors.fill: parent
            enabled: !card.touched  // (its second finger may come down beside it)
            property bool penSeen: false
            // A finger that goes down the page goes straight down, not a little to the side as well
            property int rail: 0  // 0: not known yet, 1: down or up, 2: anywhere
            property real across: 0
            property real along: 0
            begin: (x, y, pen) => {
                rail = across = along = 0
                glide.stop()
                raise.stop()
                zooming.stop()
                away = card.shown
                card.close()
                if (pen)
                    penSeen = true
                else if (pdf.tool !== Reader.Select && App.penOnly)
                    return false
                return pdf.begin(view.docX(x), view.docY(y), 22 / view.zoom)
            }
            onDrawn: (x, y) => pdf.move(view.docX(x), view.docY(y))
            onDrawEnded: pdf.end()
            onDrawCancelled: pdf.cancel()
            property bool toggles: false  // the bars, by the last tap
            property bool away: false     // from the card of a link, which this touch has closed
            onTapped: (x, y) => {
                toggles = false
                if (away && pdf.linkAt(view.docX(x), view.docY(y), 10 / view.zoom).box === undefined)
                    return
                if (inkwell.shown || paceBox.shown || volumeBox.shown) {
                    inkwell.shown = paceBox.shown = volumeBox.shown = false
                    return
                }
                // read aloud: on from the word that is touched, be it marked or a link
                if (view.aloud && pdf.tool === Reader.Select && !pdf.hasSelection && pdf.selectedKey === "" && !translation.shown
                    && pdf.readAloudAt(view.docX(x), view.docY(y))) {
                    view.followVoice()
                    view.travel = 0
                    return
                }
                if (!pdf.tap(view.docX(x), view.docY(y), 10 / view.zoom)) {
                    if (translation.shown)
                        translation.close()
                    else if (!view.needed) {
                        toggling.were = view.bars
                        toggling.restart()
                        toggles = true
                    }
                }
                view.travel = 0
            }
            onDoubleTapped: (x, y) => {
                if (toggles) {
                    toggling.stop()
                    view.bars = toggling.were
                }
                if (pdf.tool === Reader.Select)
                    view.zoomInto(x, y)
            }
            // A word, and on from there without lifting the finger; afterwards its ends have handles
            onHeld: (x, y) => {
                if (pdf.tool !== Reader.Select)
                    return
                pdf.clearSelection()
                pdf.selectWord(view.docX(x), view.docY(y))
                edge.begin(x, y)
            }
            function select(x, y) { pdf.extendSelection(view.docX(x), view.docY(y)) }
            onHeldMoved: (x, y) => {
                if (pdf.tool !== Reader.Select)
                    return
                select(x, y)
                edge.follow(x, y, select)
            }
            onBusyChanged: if (!busy) edge.end()
            onPanned: (dx, dy) => {
                glide.stop()
                if (rail === 0) {
                    across += dx
                    along += dy
                    if (Math.abs(across) + Math.abs(along) > 14)
                        rail = Math.abs(along) > 1.6 * Math.abs(across) ? 1 : 2
                    if (rail === 2)
                        dx = across  // (what was kept back)
                }
                view.travelled(view.moveTo(flick.contentX - (rail === 2 ? dx : 0), flick.contentY - dy))
            }
            onFlung: (vx, vy) => {
                // (mostly down the page: not sideways at all)
                if (rail === 1 || Math.abs(vy) > 2 * Math.abs(vx) || flick.contentWidth <= flick.width)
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
        Repeater {  // the sentence that is read aloud, and the word in it
            model: pdf.spokenSentence
            Rectangle {
                required property rect modelData
                readonly property rect place: { view.zoom; view.leftEdge; flick.contentX; flick.contentY; return view.viewRect(modelData) }
                x: place.x - 2; y: place.y; width: place.width + 4; height: place.height
                radius: 4
                color: pdf.dark ? "#2e4696ff" : "#1c1478ff"
            }
        }
        Repeater {
            model: pdf.spokenWord
            Rectangle {
                required property rect modelData
                readonly property rect place: { view.zoom; view.leftEdge; flick.contentX; flick.contentY; return view.viewRect(modelData) }
                objectName: "spokenWord"
                x: place.x - 2; y: place.y - 1; width: place.width + 4; height: place.height + 2
                radius: 4
                color: pdf.dark ? "#6946a0ff" : "#501478ff"
                border.color: pdf.dark ? "#7dbeff" : "#1469e6"
                border.width: 1.5
            }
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
            x: place.x - 3; y: place.y - 3; width: place.width + 6; height: place.height + 6
            radius: 4
            color: "#4dff9800"
            border.color: "#ff9800"
            border.width: 2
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
            x: place.x - 4; y: place.y - 4; width: place.width + 8; height: place.height + 8
            color: "transparent"
            border.color: "#2f7fe0"
            border.width: 2
            radius: 5
            Rectangle {
                visible: frame.chosen.resizable === true
                anchors.horizontalCenter: parent.right
                anchors.verticalCenter: parent.bottom
                width: 16; height: 16; radius: 8
                color: "#2f7fe0"
                border.color: "white"
                border.width: 2.5
            }
        }
        component Handle: Item {
            id: handle
            property bool first
            property rect mark
            property bool held: hand.pressed
            readonly property rect place: { view.zoom; view.leftEdge; flick.contentX; flick.contentY; return view.viewRect(mark) }
            visible: pdf.hasSelection && pdf.tool === Reader.Select
            width: 44; height: 44 + place.height
            x: (first ? place.x : place.x + place.width) - 22
            y: place.y - (first ? 22 : 0)
            Rectangle {  // the line at the text's end, and a ball to hold
                x: 21
                y: handle.first ? 22 : 0
                width: 2
                height: handle.place.height
                color: "#2f7fe0"
            }
            Rectangle {
                x: 15
                y: handle.first ? 11 : handle.place.height - 1
                width: 14; height: 14; radius: 7
                color: "#2f7fe0"
                scale: handle.held ? 1.3 : 1
                Behavior on scale { NumberAnimation { duration: Theme.quick } }
            }
            MouseArea {
                id: hand
                anchors.fill: parent
                preventStealing: true
                property real above: 0  // from the finger to the text's middle
                onPressed: event => {
                    const middle = handle.first ? 22 + handle.place.height / 2 : handle.place.height / 2
                    above = middle - event.y
                    const p = mapToItem(overlay, event.x, event.y)
                    edge.begin(p.x, p.y)
                }
                function select(x, y) { pdf.moveSelectionEnd(handle.first, view.docX(x), view.docY(y + above)) }
                onPositionChanged: event => {
                    const p = mapToItem(overlay, event.x, event.y)
                    select(p.x, p.y)
                    edge.follow(p.x, p.y, select)
                }
                onReleased: edge.end()
                onCanceled: edge.end()
            }
        }
        Handle { id: firstHandle; objectName: "firstHandle"; first: true; mark: pdf.marks.length ? pdf.marks[0] : Qt.rect(0, 0, 0, 0) }
        Handle { id: lastHandle; objectName: "lastHandle"; mark: pdf.marks.length ? pdf.marks[pdf.marks.length - 1] : Qt.rect(0, 0, 0, 0) }

        // what to do with the selected text, over it
        Item {
            id: bubble
            objectName: "bubble"
            readonly property rect from: firstHandle.place
            readonly property rect to: lastHandle.place
            readonly property real over: from.y - height - 26
            visible: opacity > 0
            opacity: pdf.hasSelection && pdf.tool === Reader.Select && !firstHandle.held && !lastHandle.held && !area.busy ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
            width: choices.width + 16
            height: 52
            x: Math.max(8 + window.safeLeft, Math.min(parent.width - width - 8 - window.safeRight, (from.x + to.x + to.width) / 2 - width / 2))
            y: over > (view.bars ? bar.height : window.safeTop) + 4 ? over
                : Math.min(to.y + to.height + 30, parent.height - height - window.safeBottom - 16)
            Float { anchors.fill: parent; radius: 18 }
            Row {
                id: choices
                x: 8
                anchors.verticalCenter: parent.verticalCenter
                Dots {
                    visible: pdf.editable
                    colors: pdf.colors.slice(0, view.width < 372 ? 4 : 5)
                    each: Math.min(42, (view.width - 228) / colors.length)
                    size: 26
                    onChosen: color => pdf.markSelection(false, color)
                }
                IconButton { objectName: "underlineSelection"; visible: pdf.editable; name: "underline"; label: qsTr("Underline"); iconSize: 22; onClicked: pdf.markSelection(true, pdf.colorOf(Reader.Underline)) }
                IconButton { objectName: "translateSelection"; name: "translate"; label: qsTr("Translate"); iconSize: 22; onClicked: translation.show(pdf.selectedText) }
                IconButton { objectName: "readSelection"; name: "read-aloud"; label: qsTr("Read Aloud from Here"); iconSize: 22; onClicked: { view.followVoice(); pdf.readSelectionAloud() } }
                IconButton { name: "copy"; label: qsTr("Copy"); iconSize: 22; onClicked: { pdf.copySelection(); window.say(qsTr("Copied")) } }
            }
        }
    }

    LinkCard {
        id: card
        reader: pdf
        room: Qt.rect(view.clearLeft, bar.height, view.clear, view.height - bar.height - Math.max(window.safeBottom, 8))
        onFollowed: link => view.follow(link)
        Connections { target: window; function onPopupChanged() { if (window.popup) card.close() } }
    }

    // a quick way through a long document: a grip at the side while it moves
    Item {
        id: scroller
        objectName: "scroller"
        readonly property bool held: grip.pressed
        readonly property real from: bar.height + 8
        readonly property real way: view.height - from - view.bottomEdge - height
        readonly property real range: Math.max(1, flick.contentHeight - flick.height)
        visible: opacity > 0
        opacity: pdf.ready && pdf.pageCount > 3 && (settle.running || held) ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: scroller.opacity > 0 ? 260 : 90 } }
        anchors.right: parent.right
        anchors.rightMargin: window.safeRight
        width: 34
        height: 54
        y: from + way * Math.max(0, Math.min(1, flick.contentY / range))
        z: 5
        Rectangle {
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            width: scroller.held ? 8 : 5
            height: parent.height - 8
            radius: width / 2
            color: scroller.held ? Theme.accent : pdf.dark ? "#a0ffffff" : "#80202430"
            Behavior on width { NumberAnimation { duration: Theme.quick } }
        }
        Rectangle {
            visible: scroller.held
            anchors.right: parent.left
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            width: number.implicitWidth + 28
            height: 40
            radius: 20
            color: Theme.accent
            Text {
                id: number
                anchors.centerIn: parent
                text: pdf.pageLabel(view.page)
                textFormat: Text.PlainText
                color: Theme.overAccent
                font.pixelSize: 17
                font.weight: Font.DemiBold
            }
        }
        MouseArea {
            id: grip
            anchors.fill: parent
            anchors.leftMargin: -6
            preventStealing: true
            property real at: 0
            onPressed: event => { glide.stop(); at = event.y }
            onPositionChanged: event => {
                const y = mapToItem(view.contentItem, 0, event.y - at).y
                view.moveTo(flick.contentX, scroller.range * (y - scroller.from) / Math.max(1, scroller.way))
                view.wandered()
            }
        }
    }

    // --- not there yet, or not at all --------------------------------------------------------
    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width - 64, 340)
        visible: !pdf.ready && (view.fetching || view.problem !== "" || pdf.error !== "")
        spacing: 14
        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            name: view.fetching ? "sync" : "cloud-alert"
            size: 40
            color: view.fetching ? Theme.accent : Theme.soft
            property real turn: 0
            rotation: view.fetching ? turn : 0  // (upright once it ends, wherever it was)
            NumberAnimation on turn {
                running: view.fetching
                from: 0; to: 360; duration: 1200
                loops: Animation.Infinite
            }
        }
        Text {
            objectName: "readerProblem"
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: Theme.soft
            font.pixelSize: 15
            lineHeight: 1.15
            text: view.fetching ? qsTr("Downloading…") : view.problem !== "" ? view.problem : pdf.error
        }
        PillButton {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !view.fetching && view.problem !== ""
            text: App.signedIn ? qsTr("Try Again") : qsTr("Sign In…")
            onClicked: {
                if (App.signedIn) {
                    view.problem = ""
                    view.begin()
                } else {
                    window.openSettings()
                }
            }
        }
    }

    // --- at the top -----------------------------------------------------------------------------
    // The bar away: under the system's clock no words of the page, in what it can be read on
    Rectangle {
        objectName: "underClock"
        z: 9
        width: parent.width
        height: window.safeTop
        color: Theme.paper
    }
    TopBar {
        id: bar
        objectName: "readerBar"
        y: view.bars ? 0 : -height - 2
        Behavior on y { NumberAnimation { duration: 240; easing.type: Easing.OutCubic } }
        raised: true
        ground: Theme.paper
        title: pdf.ready ? pdf.title : App.pdfTitle(view.key)
        subtitle: pdf.ready ? qsTr("%1 of %2").arg(pdf.pageLabel(view.page)).arg(pdf.pageCount) : ""
        titleShown: view.finding ? 0 : 1
        middle: window.wide
        leads: !view.finding
        onBack: window.leave()
        IconButton {
            objectName: "undo"
            name: "undo"; label: qsTr("Undo")
            visible: !view.finding && pdf.editable && (pdf.canUndo || pdf.canRedo)
            enabled: pdf.canUndo
            onClicked: pdf.undo()
        }
        IconButton {
            objectName: "redo"
            name: "redo"; label: qsTr("Redo")
            visible: !view.finding && pdf.editable && pdf.canRedo
            onClicked: pdf.redo()
        }
        IconButton {
            id: findButton
            objectName: "findButton"
            visible: pdf.ready && !view.finding && (window.wide || !pdf.canRedo && !view.scarce)
            name: "search"; label: qsTr("Find")
            onClicked: view.find()
        }
        IconButton {
            id: listsButton
            objectName: "listsButton"
            visible: pdf.ready && !view.finding && !(view.width < 390 && pdf.editable && pdf.canRedo)
            name: "contents"; label: qsTr("Contents and Annotations")
            onClicked: lists.open()
        }
        IconButton {
            objectName: "readerMenu"
            visible: !view.finding
            name: "more"; label: qsTr("More")
            onClicked: menu.open()
            PopMenu {
                id: menu
                x: parent.width - width + (pdf.item !== "" ? 40 : -4)  // (at the window's side, as the button there is another)
                y: parent.height + 4
                MenuRow { menu: menu; objectName: "findRow"; visible: pdf.ready && !findButton.visible; icon_: "search"; text: qsTr("Find"); onClicked: view.find() }
                MenuRow { menu: menu; objectName: "listsRow"; visible: pdf.ready && !listsButton.visible; icon_: "contents"; text: qsTr("Contents and Annotations"); onClicked: lists.open() }
                MenuRow { menu: menu; objectName: "readAloudRow"; visible: pdf.ready; icon_: "read-aloud"; text: view.aloud ? qsTr("Stop Reading Aloud") : qsTr("Read Aloud"); onClicked: view.aloud ? pdf.endReading() : view.readFromHere() }
                MenuRow { menu: menu; icon_: "moon"; text: qsTr("Dark Pages"); chosen: pdf.dark; onClicked: pdf.dark = !pdf.dark }
                Brightness { objectName: "brightness"; width: parent.width; dark: pdf.dark }
                MenuRow { menu: menu; objectName: "goToRow"; icon_: "goto"; text: qsTr("Go to Page…"); onClicked: { pageNumber.text = ""; pageAsk.open(); pageNumber.forceActiveFocus() } }
                MenuRow { menu: menu; objectName: "fitText"; visible: pdf.ready; icon_: "fit"; text: qsTr("Fit to Text"); chosen: App.fitsText; onClicked: view.fitText(!App.fitsText) }
                MenuRow { menu: menu; visible: !view.fits; icon_: "contents"; text: qsTr("Fit the Width"); onClicked: view.zoomTo(view.width / 2, view.height / 2, view.fitZoom) }
                MenuRow { menu: menu; objectName: "sharePdf"; visible: pdf.ready; icon_: "share"; text: qsTr("Share…"); onClicked: pdf.share() }
            }
        }
        IconButton {
            objectName: "detailsButton"
            visible: pdf.item !== "" && !view.finding
            name: "info"; label: qsTr("Details")
            onClicked: window.openDetails(pdf.item)
        }
    }
    Item {  // to find words, in its place
        id: finder
        visible: view.finding
        parent: bar
        anchors.fill: parent
        anchors.topMargin: window.safeTop
        anchors.leftMargin: window.safeLeft + 12
        anchors.rightMargin: window.safeRight + 4
        onVisibleChanged: {
            if (!visible) {
                pdf.clearFind()
                Qt.inputMethod.hide()
            }
        }
        SearchField {
            id: findText
            objectName: "findText"
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 132
            hint: qsTr("Find in this PDF")
            rightPadding: 42 + (foundWords.text === "" ? 0 : foundWords.width + 10)
            onTypedChanged: if (typed === "") pdf.clearFind()
            onAccepted: view.seek(false)
        }
        Text {
            id: foundWords
            objectName: "foundWords"
            visible: text !== ""
            anchors.right: findText.right
            anchors.rightMargin: 42
            anchors.verticalCenter: parent.verticalCenter
            text: pdf.findStatus
            textFormat: Text.PlainText
            color: Theme.soft
            font.pixelSize: 13
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            IconButton { objectName: "findPrevious"; name: "up"; label: qsTr("Previous"); onClicked: view.seek(true) }
            IconButton { objectName: "findNext"; name: "down"; label: qsTr("Next"); onClicked: view.seek(false) }
            IconButton { objectName: "findDone"; name: "check"; label: qsTr("Done"); color: Theme.accent; onClicked: view.finding = false }
        }
    }

    // --- at the bottom --------------------------------------------------------------------------
    readonly property bool choosing: pdf.selectedKey !== "" && !pdf.hasSelection
    Item {  // the tools
        id: tools
        objectName: "tools"
        readonly property bool shown: view.bars && pdf.ready && pdf.editable && !view.choosing && !view.finding && !pdf.hasSelection && !translation.shown && !view.aloud
        visible: y < view.height
        anchors.horizontalCenter: parent.horizontalCenter
        width: toolRow.width + 16
        height: 54
        y: shown ? view.height - height - Math.max(window.safeBottom, 8) - 10 : view.height + 12
        Behavior on y { NumberAnimation { duration: 240; easing.type: Easing.OutCubic } }
        Float { anchors.fill: parent; radius: 27 }
        Row {
            id: toolRow
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            readonly property real each: Math.min(50, (view.width - 36) / 8)
            component Tool: IconButton {
                id: tool
                property int kind
                property bool colored: true
                implicitWidth: toolRow.each
                on: pdf.tool === kind
                iconSize: 24
                // touched again: its colours
                onClicked: {
                    if (on && colored)
                        inkwell.shown = !inkwell.shown
                    else
                        pdf.tool = kind
                }
                Rectangle {
                    visible: tool.colored
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: parent.height - 7
                    width: 16
                    height: 3
                    radius: 1.5
                    color: { pdf.color; return pdf.colorOf(tool.kind) }
                }
            }
            Tool { objectName: "tool-select"; kind: Reader.Select; colored: false; name: "hand"; label: qsTr("Read and Select") }
            Tool { objectName: "tool-highlight"; kind: Reader.Highlight; name: "highlight"; label: qsTr("Highlight") }
            Tool { objectName: "tool-underline"; kind: Reader.Underline; name: "underline"; label: qsTr("Underline") }
            Tool { objectName: "tool-ink"; kind: Reader.Ink; name: pdf.inkMode === "line" ? "line" : pdf.inkMode === "arrow" ? "arrow" : "pen"; label: qsTr("Draw") }
            Tool { objectName: "tool-eraser"; kind: Reader.Eraser; colored: false; name: "eraser"; label: qsTr("Erase") }
            Tool { objectName: "tool-text"; kind: Reader.Text; name: "text"; label: qsTr("Text") }
            Tool { objectName: "tool-note"; kind: Reader.Note; name: "note"; label: qsTr("Note") }
            Tool { objectName: "tool-picture"; kind: Reader.Picture; colored: false; name: "picture"; label: qsTr("Picture") }
        }
    }
    Item {  // while it is read aloud: in the place of the tools, also when the bars are away
        id: reading
        objectName: "readAloudBar"
        readonly property bool shown: view.aloud && pdf.ready && !view.choosing && !view.finding && !pdf.hasSelection && !translation.shown && !card.shown
        visible: y < view.height
        anchors.horizontalCenter: parent.horizontalCenter
        width: readRow.width + 16
        height: 54
        y: shown ? view.height - height - Math.max(window.safeBottom, 8) - 10 : view.height + 12
        Behavior on y { NumberAnimation { duration: 240; easing.type: Easing.OutCubic } }
        Float { anchors.fill: parent; radius: 27 }
        Row {
            id: readRow
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            readonly property real each: Math.min(54, (view.width - 36) / 6)
            component Act: IconButton { implicitWidth: readRow.each; focusPolicy: Qt.NoFocus }
            Act { objectName: "readAloudBack"; name: "sentence-back"; label: qsTr("This Sentence Again, or the One Before"); onClicked: { view.followVoice(); pdf.stepReading(-1) } }
            Act {
                objectName: "readAloudPlay"
                name: pdf.voice === Reader.Paused ? "play" : "pause"
                label: pdf.voice === Reader.Paused ? qsTr("Go On") : qsTr("Pause")
                iconSize: 28
                color: Theme.accent
                onClicked: { view.followVoice(); pdf.pauseReading() }
                SequentialAnimation on opacity {  // the voice is getting ready
                    running: pdf.voice === Reader.GettingReady
                    alwaysRunToEnd: true
                    loops: Animation.Infinite
                    NumberAnimation { to: 0.3; duration: 500 }
                    NumberAnimation { to: 1; duration: 500 }
                }
            }
            Act { objectName: "readAloudOn"; name: "sentence-on"; label: qsTr("Next Sentence"); onClicked: { view.followVoice(); pdf.stepReading(1) } }
            T.AbstractButton {
                id: pace
                objectName: "readAloudSpeed"
                implicitWidth: readRow.each
                implicitHeight: 44
                focusPolicy: Qt.NoFocus
                Accessible.name: qsTr("Speed: %1").arg(paces.name(pdf.speed))
                onClicked: { volumeBox.shown = false; paceBox.shown = !paceBox.shown }
                contentItem: Text {
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: paces.name(pdf.speed)
                    textFormat: Text.PlainText
                    color: paceBox.shown ? Theme.accent : Theme.ink
                    opacity: pace.down ? 0.5 : 1
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }
            }
            Act {
                objectName: "readAloudVolume"
                name: "read-aloud"
                label: qsTr("Volume: %1%").arg(Math.round(App.readAloudVolume * 100))
                color: volumeBox.shown ? Theme.accent : Theme.ink
                onClicked: { paceBox.shown = false; volumeBox.shown = !volumeBox.shown }
            }
            Act { objectName: "readAloudEnd"; name: "close"; label: qsTr("Stop Reading Aloud"); iconSize: 21; onClicked: pdf.endReading() }
        }
    }
    component Above: Item {  // over the bar of what is read aloud, asked for by one of its buttons
        id: above
        property bool shown: false
        readonly property bool there: shown && reading.shown
        Connections { target: reading; function onShownChanged() { if (!reading.shown) above.shown = false } }
        visible: opacity > 0
        enabled: there
        opacity: there ? 1 : 0
        scale: there ? 1 : 0.94
        transformOrigin: Item.Bottom
        Behavior on opacity { NumberAnimation { duration: 140 } }
        Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(view.width - 20, 360)
        y: reading.y - height - 10
        Float { anchors.fill: parent; radius: 24 }
    }
    Above {  // how loud: every PDF
        id: volumeBox
        objectName: "volumeBox"
        height: 56
        Volume { objectName: "volume"; width: parent.width; anchors.verticalCenter: parent.verticalCenter }
    }
    Above {  // how fast
        id: paceBox
        objectName: "paceBox"
        height: paceColumn.height + 24
        Column {
            id: paceColumn
            x: 14
            y: 14
            width: parent.width - 28
            spacing: 6
            Paces {
                id: paces
                width: parent.width
                current: pdf.speed
                onChosen: speed => pdf.speed = speed
            }
            T.AbstractButton {
                objectName: "readAloudOwnSpeed"
                width: parent.width
                height: 44
                focusPolicy: Qt.NoFocus
                Accessible.name: qsTr("For this PDF only")
                onClicked: pdf.ownSpeed = !pdf.ownSpeed
                contentItem: Item {
                    Text {
                        x: 4
                        width: parent.width - 66
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("For this PDF only")
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Theme.ink
                        font.pixelSize: 15
                    }
                    Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; checked: pdf.ownSpeed; onToggled: pdf.ownSpeed = checked; Accessible.name: qsTr("For this PDF only") }
                }
            }
        }
    }
    Item {  // the way back to where a link was followed from, and forward again
        id: ways
        objectName: "ways"
        readonly property bool shown: pdf.ready && view.behind.length + view.ahead.length > 0 && (view.bars || view.offered) && pdf.tool === Reader.Select
            && !view.finding && !pdf.hasSelection && !view.choosing && !translation.shown && !card.shown
        x: 12 + window.safeLeft
        y: (tools.shown ? tools.y : reading.shown ? reading.y : view.height - Math.max(window.safeBottom, 8)) - height - 12
        Behavior on y { NumberAnimation { duration: 240; easing.type: Easing.OutCubic } }
        width: wayRow.width
        height: 44
        visible: opacity > 0
        enabled: shown
        opacity: shown ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        Float { anchors.fill: parent; radius: 22 }
        component Way: T.AbstractButton {
            id: way
            property bool back
            property var to: undefined
            visible: to !== undefined
            implicitWidth: words.width + 46
            implicitHeight: 44
            focusPolicy: Qt.NoFocus
            Accessible.name: (back ? qsTr("Back to page %1") : qsTr("Forward to page %1")).arg(to ? pdf.pageLabel(to.page) : "")
            onClicked: view.step(back)
            contentItem: Item {
                opacity: way.down ? 0.5 : 1
                Icon { x: way.back ? 12 : parent.width - 28; anchors.verticalCenter: parent.verticalCenter; name: way.back ? "back" : "next"; size: 16; color: Theme.accent }
                Text {
                    id: words
                    x: way.back ? 32 : 14
                    anchors.verticalCenter: parent.verticalCenter
                    text: way.to ? qsTr("p. %1").arg(pdf.pageLabel(way.to.page)) : ""
                    textFormat: Text.PlainText
                    color: Theme.accent
                    font.pixelSize: Theme.small
                    font.weight: Font.DemiBold
                }
            }
        }
        Row {
            id: wayRow
            Way { objectName: "wayBack"; back: true; to: view.behind[view.behind.length - 1] }
            Rectangle { visible: view.behind.length > 0 && view.ahead.length > 0; width: 1; height: 20; anchors.verticalCenter: parent.verticalCenter; color: Theme.line }
            Way { objectName: "wayForward"; back: false; to: view.ahead[view.ahead.length - 1] }
        }
    }
    Item {  // the tool's colours, and how thick its lines are
        id: inkwell
        objectName: "colors"
        property bool shown: false
        readonly property bool lines: pdf.tool === Reader.Ink || pdf.tool === Reader.Underline
        readonly property bool drawing: pdf.tool === Reader.Ink
        visible: opacity > 0
        opacity: shown && tools.shown ? 1 : 0
        scale: shown ? 1 : 0.94
        transformOrigin: Item.Bottom
        Behavior on opacity { NumberAnimation { duration: 140 } }
        Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        anchors.horizontalCenter: parent.horizontalCenter
        y: tools.y - height - 10
        width: inks.width + 24
        height: inks.height + 12
        Float { anchors.fill: parent; radius: 24 }
        Column {
            id: inks
            x: 12
            y: 6
            Row {
                visible: inkwell.drawing
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 4
                Repeater {
                    model: [
                        { mode: "freehand", glyph: "pen", label: qsTr("Freehand") },
                        { mode: "line", glyph: "line", label: qsTr("Line") },
                        { mode: "arrow", glyph: "arrow", label: qsTr("Arrow") }
                    ]
                    IconButton {
                        required property var modelData
                        objectName: "ink-" + modelData.mode
                        implicitWidth: 48
                        implicitHeight: 40
                        on: pdf.inkMode === modelData.mode
                        name: modelData.glyph
                        label: modelData.label
                        onClicked: pdf.inkMode = modelData.mode
                    }
                }
            }
            Dots {
                colors: pdf.colors
                current: pdf.color
                onChosen: color => { pdf.color = color; inkwell.shown = inkwell.lines }
            }
            Widths {
                objectName: "strokeWidths"
                visible: inkwell.lines
                anchors.horizontalCenter: parent.horizontalCenter
                current: pdf.strokeWidth
                ink: pdf.color
                onChosen: width => { pdf.strokeWidth = width; inkwell.shown = false }
            }
        }
    }
    Item {  // the annotation tapped
        id: chosen
        objectName: "chosen"
        readonly property var it: pdf.selected
        readonly property bool shown: view.choosing
        visible: y < view.height
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(view.width - 20, 420)
        height: about.height + 16
        y: shown ? view.height - height - Math.max(window.safeBottom, 8) - 10 : view.height + 12
        Behavior on y { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
        Float { anchors.fill: parent; radius: 24 }
        Column {
            id: about
            x: 10
            y: 8
            width: parent.width - 20
            Item {
                width: parent.width
                height: visible ? remark.height + 16 : 0
                visible: remark.text !== "" && chosen.it.type !== "text"
                Flickable {  // (a long one is scrolled)
                    id: remark
                    objectName: "chosenComment"
                    readonly property string text: chosen.it.comment ?? ""
                    readonly property bool formulas: text.includes("$")
                    x: 10
                    y: 6
                    width: parent.width - 20
                    height: Math.min(contentHeight, Math.max(120, view.height * 0.35))
                    contentHeight: formulas ? drawn.height : plain.height
                    interactive: contentHeight > height
                    clip: interactive
                    boundsBehavior: Flickable.StopAtBounds
                    onTextChanged: contentY = 0
                    Text {
                        id: plain
                        visible: !remark.formulas
                        width: remark.width
                        text: remark.formulas ? "" : remark.text
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: Theme.ink
                        font.pixelSize: 15
                        lineHeight: 1.15
                    }
                    FormulaText {
                        id: drawn
                        objectName: "chosenFormulas"
                        visible: remark.formulas
                        width: remark.width
                        text: remark.formulas ? remark.text : ""
                        color: Theme.ink
                        pixelSize: 15
                    }
                    T.ScrollIndicator.vertical: Slim {}
                }
            }
            Dots {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: chosen.it.editable === true && !chosen.it.picture
                each: Math.min(44, (chosen.width - 24) / 8)
                colors: pdf.colors
                current: chosen.it.color ?? ""
                onChosen: color => pdf.setSelectedColor(color)
            }
            Widths {
                objectName: "chosenWidths"
                anchors.horizontalCenter: parent.horizontalCenter
                visible: chosen.it.editable === true && (chosen.it.lineWidth ?? 0) > 0
                current: chosen.it.lineWidth ?? 0
                ink: chosen.it.color ?? Theme.ink
                onChosen: width => pdf.setSelectedLineWidth(width)
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 14
                IconButton {
                    objectName: "editComment"
                    visible: chosen.it.editable === true
                    name: chosen.it.type === "text" ? "text" : "comment"
                    label: chosen.it.type === "text" ? qsTr("Edit Text") : qsTr("Comment")
                    onClicked: {
                        const key = chosen.it.key
                        dialog.ask(label, chosen.it.comment, chosen.it.type === "text" ? "" : qsTr("What you think of it"), t => pdf.setComment(key, t))
                    }
                }
                IconButton {
                    objectName: "smallerText"
                    visible: chosen.it.type === "text" && chosen.it.editable === true
                    enabled: (chosen.it.textSize ?? 0) > 6
                    name: "text-smaller"; label: qsTr("Smaller Text")
                    onClicked: pdf.resizeText(false)
                }
                IconButton {
                    objectName: "largerText"
                    visible: chosen.it.type === "text" && chosen.it.editable === true
                    enabled: (chosen.it.textSize ?? 0) < 72
                    name: "text-larger"; label: qsTr("Larger Text")
                    onClicked: pdf.resizeText(true)
                }
                IconButton {
                    visible: (chosen.it.text ?? "") !== ""
                    name: "copy"; label: qsTr("Copy")
                    onClicked: { pdf.copySelection(); window.say(qsTr("Copied")) }
                }
                IconButton {
                    visible: (chosen.it.text ?? "") !== ""
                    name: "translate"; label: qsTr("Translate")
                    onClicked: { translation.show(chosen.it.text); pdf.select("") }
                }
                IconButton {
                    objectName: "removeAnnotation"
                    visible: chosen.it.editable === true
                    name: "trash"; label: qsTr("Delete")
                    color: Theme.danger
                    onClicked: pdf.removeAnnotation(chosen.it.key)
                }
                IconButton { name: "close"; label: qsTr("Close"); onClicked: pdf.select("") }
            }
        }
    }

    TranslationCard { id: translation; objectName: "translationCard"; parent: view.contentItem }
    // What a card at the bottom is about stays in sight over it
    readonly property real cardTop: translation.shown ? height - translation.height - Math.max(window.safeBottom, 8) - 10
        : choosing ? height - chosen.height - Math.max(window.safeBottom, 8) - 10 : height
    onCardTopChanged: if (cardTop < height) uncover.restart()
    Timer {
        id: uncover
        interval: 60
        onTriggered: {
            if (area.busy || glide.running || view.cardTop >= view.height)
                return
            const low = pdf.hasSelection ? lastHandle.place.y + lastHandle.place.height + 14 : pdf.selectedKey !== "" ? frame.y + frame.height + 6 : 0
            const by = Math.min(low - view.cardTop + 12, (pdf.hasSelection ? firstHandle.place.y : frame.y) - bar.height - 70)
            if (low > 0 && low < view.height + 40 && by > 0) {
                raise.from = flick.contentY
                raise.to = Math.min(flick.contentY + by, flick.contentHeight - flick.height)
                raise.restart()
            }
        }
    }
    NumberAnimation { id: raise; target: flick; property: "contentY"; duration: 220; easing.type: Easing.OutCubic }
    Timer {  // (while it is there, the next words chosen are translated as well)
        id: another
        interval: 250
        onTriggered: {
            if (area.busy || firstHandle.held || lastHandle.held)
                restart()
            else if (translation.shown && pdf.hasSelection)
                translation.show(pdf.selectedText)
        }
    }
    TextDialog { id: dialog; objectName: "dialog" }
    AskDialog {
        id: pageAsk
        objectName: "pageAsk"
        title: qsTr("Go to Page")
        words: qsTr("1 to %1").arg(pdf.pageCount)
        yes: qsTr("Go")
        readonly property int wanted: pdf.pageOf(pageNumber.text.trim())
        ready: wanted >= 0
        writes: pageNumber
        onAccepted: { view.leavePlace(); view.goToPage(wanted) }
        Field {
            id: pageNumber
            objectName: "pageNumber"
            placeholderText: qsTr("Page")
            inputMethodHints: Qt.ImhPreferNumbers | Qt.ImhNoPredictiveText
            EnterKey.type: Qt.EnterKeyGo
            onAccepted: if (pageAsk.ready) pageAsk.accept()
        }
    }
    AskDialog {
        id: pictureMenu
        objectName: "pictureMenu"
        title: qsTr("Picture on the Page")
        only: true
        no: qsTr("Cancel")
        Column {
            width: parent.width
            spacing: 8
            PillButton {
                visible: view.pastes
                width: parent.width
                kind: "quiet"
                icon_: "paste"
                text: qsTr("Paste from the Clipboard")
                onClicked: { pictureMenu.close(); pdf.pastePicture(view.pictureX, view.pictureY) }
            }
            PillButton {
                visible: pdf.hasPhotoLibrary()
                width: parent.width
                kind: "quiet"
                icon_: "picture"
                text: qsTr("Photo Library…")
                onClicked: { pictureMenu.close(); pdf.choosePhoto(view.pictureX, view.pictureY) }
            }
            PillButton {
                width: parent.width
                kind: "quiet"
                icon_: "folder"
                text: pdf.hasPhotoLibrary() ? qsTr("Files…") : qsTr("Choose a Picture…")
                onClicked: { pictureMenu.close(); pictures.open() }
            }
        }
    }
    FileDialog {
        id: pictures
        title: qsTr("Picture")
        nameFilters: [qsTr("Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.gif *.heic)")]
        onAccepted: pdf.addPicture(view.pictureX, view.pictureY, selectedFile)
    }
    ReaderLists {
        id: lists
        pdf: pdf
        page: view.page
        place: view.topY + flick.height * 0.3 / view.zoom
        onGoTo: y => { view.leavePlace(); view.goTo(y) }
        onChoose: (key, y) => {
            view.leavePlace()
            pdf.tool = Reader.Select
            view.goTo(y)
            pdf.select(key)
        }
    }
}
