import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import OurNotesMobile

AppPage {
    id: page
    objectName: "libraryPage"
    reach: 0
    ground: Theme.paper

    readonly property string scope: App.collection === "" ? qsTr("All Items") : App.collectionName
    readonly property var orders: [qsTr("Newest First"), qsTr("By Title"), qsTr("By Author"), qsTr("By Year")]
    readonly property string state_: !App.signedIn ? "" : App.syncing ? qsTr("Syncing…") : App.syncFailed ? qsTr("Sync failed")
        : window.synced

    property Item searches: null  // the field at the head of the list
    // Back: out of the search, then of the tags and the collection, then of the app
    function clearSearch() {
        if (!searches || searches.typed === "")
            return
        Qt.inputMethod.reset()
        searches.clear()
        searches.focus = false
    }
    function seek() {
        list.cancelFlick()
        list.contentY = list.originY - list.topMargin
        list.headerItem.search.forceActiveFocus()
    }
    function keyed(event) {  // a keyboard's
        if (event.matches(StandardKey.Find))
            seek()
        else if (event.matches(StandardKey.New) && App.editable)
            window.newNote("")
        else
            return false
        return true
    }
    function goBack() {
        if (searches && searches.typed !== "") {
            clearSearch()
        } else if (App.tagged.length > 0) {
            App.tagged = []
        } else if (App.collection !== "") {
            App.collection = ""
        } else {
            return false
        }
        return true
    }

    T.Drawer {
        id: drawer
        objectName: "drawer"
        parent: T.Overlay.overlay
        onAboutToShow: window.opens(drawer)
        padding: 0
        width: Math.min(330, window.width * 0.84) + window.safeLeft
        height: window.height
        Connections {  // (the tablet turned: they are beside the items now)
            target: window
            function onWideChanged() { if (window.wide) drawer.close() }
        }
        interactive: !window.wide && page.visible && page.x === 0
        dragMargin: interactive ? window.width : 0  // from anywhere on this page
        T.Overlay.modal: Rectangle {
            color: Theme.shade
            Behavior on opacity { NumberAnimation { duration: 180 } }
        }
        enter: Transition { NumberAnimation { duration: 300; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.ease } }
        exit: Transition { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
        background: Item {
            clip: true
            Rectangle { x: -24; width: parent.width + 24; height: parent.height; radius: 24; color: Theme.sheet }
        }
        contentItem: LibraryPanel { onChosen: drawer.close() }
    }

    Row {
        anchors.fill: parent
        Loader {
            id: aside
            active: window.wide
            visible: active
            width: active ? 300 + window.safeLeft : 0
            height: parent.height
            sourceComponent: Rectangle {
                color: Theme.sheet
                LibraryPanel { anchors.fill: parent }
                Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }
            }
        }
        Item {
            width: parent.width - aside.width
            height: parent.height

            TopList {
                id: list
                objectName: "items"
                anchors.fill: parent
                anchors.leftMargin: window.wide ? 0 : window.safeLeft
                anchors.rightMargin: window.safeRight
                model: App.items
                topMargin: bar.height
                bottomMargin: window.safeBottom + 24
                cacheBuffer: 600
                property bool pulls: false
                onDraggingChanged: {
                    if (!dragging && pulls && App.signedIn && !App.syncing)
                        App.sync()
                }
                onGoneChanged: if (dragging) pulls = gone < -84

                header: Column {
                    width: list.width
                    topPadding: 2
                    property alias search: search
                    T.AbstractButton {
                        id: name
                        x: Theme.pad
                        width: parent.width - 2 * Theme.pad
                        implicitHeight: heading.height
                        enabled: !window.wide
                        onClicked: drawer.open()
                        Accessible.name: heading.text
                        contentItem: Item {
                            Text {
                                id: heading
                                objectName: "scopeTitle"
                                width: Math.min(implicitWidth, parent.width - 30)
                                text: page.scope
                                textFormat: Text.PlainText
                                color: Theme.ink
                                font.pixelSize: Theme.large
                                font.weight: Font.Bold
                                elide: Text.ElideRight
                                Icon {
                                    visible: !window.wide
                                    x: parent.width + 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.verticalCenterOffset: 2
                                    name: "down"
                                    size: 20
                                    color: Theme.faint
                                }
                            }
                        }
                    }
                    Item { width: 1; height: 12 }
                    SearchField {
                        id: search
                        objectName: "search"
                        x: Theme.pad
                        property real less: cancel.shown ? cancel.width - Theme.pad : 0
                        Behavior on less { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                        width: parent.width - 2 * Theme.pad - less
                        hint: App.collection === "" ? qsTr("Titles, authors, notes…") : qsTr("Search %1").arg(App.collectionName)
                        onTypedChanged: App.query = typed
                        Component.onCompleted: page.searches = search
                        T.AbstractButton {
                            id: cancel
                            objectName: "searchCancel"
                            readonly property bool shown: search.activeFocus || search.typed !== ""
                            anchors.left: parent.right
                            height: parent.height
                            width: said.width + 2 * Theme.pad
                            visible: opacity > 0
                            opacity: shown ? 1 : 0
                            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
                            Accessible.name: said.text
                            onClicked: {
                                Qt.inputMethod.reset()
                                search.clear()
                                search.focus = false
                                Qt.inputMethod.hide()
                            }
                            contentItem: Item {
                                Text {
                                    id: said
                                    anchors.centerIn: parent
                                    text: qsTr("Cancel")
                                    color: Theme.accent
                                    opacity: cancel.down ? 0.5 : 1
                                    font.pixelSize: Theme.body
                                }
                            }
                        }
                    }
                    Flow {  // only what has these tags
                        x: Theme.pad
                        width: parent.width - 2 * Theme.pad
                        topPadding: 12
                        spacing: 8
                        visible: App.tagged.length > 0
                        Repeater {
                            model: App.tagged
                            Chip {
                                required property string modelData
                                objectName: "tagShown"
                                width: Math.min(implicitWidth, list.width - 2 * Theme.pad)
                                text: modelData
                                hue: (App.tags.find(t => t.name === modelData) || { color: "" }).color
                                on: true
                                closes: true
                                onClicked: App.tagged = App.tagged.filter(t => t !== text)
                            }
                        }
                    }
                    Item { width: 1; height: 4 }

                    // what was read last
                    Column {
                        objectName: "recent"
                        width: parent.width
                        visible: App.collection === "" && App.tagged.length === 0 && search.typed === "" && App.recent.length > 0
                        Text {
                            leftPadding: Theme.pad
                            topPadding: 12
                            bottomPadding: 12
                            text: qsTr("Continue Reading")
                            color: Theme.ink
                            font.pixelSize: 19
                            font.weight: Font.Bold
                            Text {
                                objectName: "readToday"
                                visible: App.readToday !== ""
                                x: list.width - Theme.pad - width
                                anchors.baseline: parent.baseline
                                text: qsTr("%1 today").arg(App.readToday)
                                textFormat: Text.PlainText
                                color: Theme.soft
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                        }
                        ListView {
                            width: parent.width
                            height: 206
                            orientation: ListView.Horizontal
                            leftMargin: Theme.pad
                            rightMargin: Theme.pad
                            spacing: 14
                            model: App.recent
                            delegate: T.AbstractButton {
                                id: card
                                required property var modelData
                                width: 104
                                height: 200
                                Accessible.name: modelData.title
                                onClicked: window.openPdf(modelData.key)
                                contentItem: Item {
                                    scale: card.down ? 0.97 : 1
                                    Behavior on scale { NumberAnimation { duration: Theme.quick } }
                                    RectangularShadow {
                                        anchors.fill: face
                                        offset.y: 4
                                        blur: 14
                                        radius: 3
                                        color: Theme.dark ? "#60000000" : "#2a101828"
                                    }
                                    Cover {
                                        id: face
                                        width: 104
                                        height: 138
                                        source: card.modelData.cover
                                        kind: "pdf"
                                    }
                                    Rectangle {
                                        visible: card.modelData.progress >= 0
                                        y: 146
                                        width: 104
                                        height: 3
                                        radius: 2
                                        color: Theme.fill
                                        Rectangle {
                                            width: Math.max(3, parent.width * card.modelData.progress)
                                            height: 3
                                            radius: 2
                                            color: Theme.accent
                                        }
                                    }
                                    Text {
                                        y: 156
                                        width: 104
                                        text: card.modelData.title
                                        textFormat: Text.PlainText
                                        color: Theme.ink
                                        font.pixelSize: 13
                                        font.weight: Font.Medium
                                        wrapMode: Text.Wrap
                                        maximumLineCount: 2
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }
                    }

                    Item {
                        width: parent.width
                        height: 42
                        visible: list.count > 0
                        Text {
                            x: Theme.pad
                            anchors.verticalCenter: parent.verticalCenter
                            text: search.typed !== "" ? qsTr("%1 found").arg(list.count) : list.count === 1 ? qsTr("1 item") : qsTr("%1 items").arg(list.count)
                            color: Theme.soft
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                        T.AbstractButton {
                            id: order
                            objectName: "sortButton"
                            anchors.right: parent.right
                            anchors.rightMargin: Theme.pad - 12
                            anchors.verticalCenter: parent.verticalCenter
                            implicitWidth: words.width + 40
                            implicitHeight: 40
                            onClicked: orders.open()
                            Accessible.name: qsTr("Order: %1").arg(page.orders[App.sort])
                            contentItem: Item {
                                Icon { x: 6; anchors.verticalCenter: parent.verticalCenter; name: "sort"; size: 17; color: Theme.accent }
                                Text {
                                    id: words
                                    x: 28
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: page.orders[App.sort]
                                    color: Theme.accent
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                            }
                            PopMenu {
                                id: orders
                                x: parent.width - width
                                y: parent.height
                                Repeater {
                                    model: page.orders
                                    MenuRow {
                                        required property string modelData
                                        required property int index
                                        menu: orders
                                        text: modelData
                                        chosen: App.sort === index
                                        onClicked: App.sort = index
                                    }
                                }
                            }
                        }
                    }
                }

                footer: Item {  // nothing in the list
                    objectName: "nothing"
                    visible: list.count === 0
                    width: list.width
                    height: visible ? Math.max(nothing.height + 48, list.height - list.topMargin - list.bottomMargin - (list.headerItem ? list.headerItem.height : 0)) : 0
                    Column {
                        id: nothing
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: Math.max(24, (parent.height - height) / 2 - 40)
                        width: Math.min(parent.width - 64, 340)
                        spacing: 12
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 84
                            height: 84
                            radius: 42
                            color: Theme.tint
                            Icon {
                                anchors.centerIn: parent
                                name: App.query !== "" ? "search" : App.signedIn ? App.syncing ? "sync" : "folder" : "cloud"
                                size: 38
                                color: Theme.accent
                                property real turn: 0
                                rotation: App.syncing && list.count === 0 && App.query === "" ? turn : 0  // (upright once it ends, wherever it was)
                                NumberAnimation on turn {
                                    running: App.syncing && list.count === 0 && App.query === ""
                                    from: 0; to: 360; duration: 1300
                                    loops: Animation.Infinite
                                }
                            }
                        }
                        Text {
                            width: parent.width
                            topPadding: 6
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: App.query !== "" ? qsTr("Nothing Found") : App.syncing ? qsTr("Getting Your Library…")
                                : App.signedIn ? qsTr("Nothing Here Yet") : qsTr("Your Library, Here Too")
                            color: Theme.ink
                            font.pixelSize: Theme.title
                            font.weight: Font.Bold
                        }
                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            lineHeight: 1.2
                            text: App.query !== "" ? qsTr("No title, author, note or comment has these words.") : App.syncing ? App.syncStatus
                                : App.signedIn ? qsTr("What you add on a computer appears here after a sync.")
                                : qsTr("Sign in to the server your computers sync with, and your papers, notes and highlights come here. Or start with a PDF of this device.")
                            textFormat: Text.PlainText
                            color: Theme.soft
                            font.pixelSize: 15
                        }
                        Item { width: 1; height: 4 }
                        PillButton {
                            objectName: "signInButton"
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: !App.signedIn && App.query === ""
                            width: 200
                            text: qsTr("Sign In")
                            onClicked: window.openSettings()
                        }
                        PillButton {
                            objectName: "firstPdf"
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: !App.syncing && App.query === "" && App.editable
                            width: 200
                            kind: "quiet"
                            text: qsTr("Add a PDF")
                            onClicked: window.addPdf()
                        }
                    }
                }

                delegate: ListRow {
                    width: list.width
                    onClicked: window.openItem(key)
                    onPressAndHold: window.openDetails(key)
                    onMore: window.openDetails(key)
                    onPlace: foundAt.note !== undefined ? window.openNote(foundAt.note)
                           : foundAt.words !== undefined ? window.openWords(foundAt.file, foundAt.words, foundAt.page)
                                                         : window.openMark(foundAt.file, foundAt.mark)
                }

                T.ScrollIndicator.vertical: Slim {}
            }

            // pulled down: let go to sync
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                readonly property real part: Math.min(1, Math.max(0, -list.gone - 20) / 64)
                visible: App.signedIn && part > 0 && !App.syncing
                y: bar.height - 8 + part * 22
                width: 36
                height: 36
                radius: 18
                color: Theme.raised
                border.color: Theme.line
                opacity: part
                Icon {
                    anchors.centerIn: parent
                    name: "sync"
                    size: 20
                    color: list.pulls ? Theme.accent : Theme.faint
                    rotation: parent.part * 270
                }
            }

            TopBar {
                id: bar
                leads: false
                ground: Theme.paper
                title: page.scope
                subtitle: page.state_
                titleShown: Math.max(0, Math.min(1, (list.gone - 22) / 20))
                raised: list.gone > 4
                before: IconButton {
                    objectName: "menuButton"
                    visible: !window.wide
                    name: "menu"
                    label: qsTr("Collections")
                    onClicked: drawer.open()
                }
                IconButton {
                    visible: bar.titleShown > 0.5
                    name: "search"
                    label: qsTr("Search")
                    onClicked: page.seek()
                }
                IconButton {
                    objectName: "addButton"
                    visible: App.editable
                    name: "plus"
                    label: qsTr("Add")
                    onClicked: adds.open()
                    PopMenu {
                        id: adds
                        x: parent.width - width
                        y: parent.height + 2
                        width: 262
                        MenuRow { objectName: "addNoteHere"; menu: adds; icon_: "note"; text: qsTr("New Note"); onClicked: window.newNote("") }
                        MenuRow { menu: adds; icon_: "pdf"; text: qsTr("PDF from This Device…"); onClicked: window.addPdf() }
                        MenuRow { objectName: "addById"; menu: adds; icon_: "search"; text: qsTr("By DOI, arXiv, ISBN…"); onClicked: window.addByIdentifier() }
                    }
                }
                IconButton {
                    objectName: "syncButton"
                    visible: App.signedIn
                    name: App.syncFailed ? "cloud-alert" : "sync"
                    color: App.syncFailed ? Theme.danger : Theme.ink
                    label: qsTr("Sync")
                    onClicked: App.syncing ? window.say(App.syncStatus) : App.syncFailed ? window.openSettings() : App.sync()
                    property real turn: 0
                    rotation: App.syncing ? turn : 0  // (upright once it ends, wherever it was)
                    NumberAnimation on turn {
                        running: App.syncing
                        from: 0; to: 360; duration: 1200
                        loops: Animation.Infinite
                    }
                }
            }
            // the state of the sync, at the large title's height
            Text {
                visible: bar.titleShown < 1
                objectName: "syncState"
                anchors.right: parent.right
                anchors.rightMargin: window.safeRight + 10 + bar.buttonsWidth
                y: window.safeTop
                z: 11
                height: Theme.bar
                verticalAlignment: Text.AlignVCenter
                opacity: 1 - bar.titleShown
                text: page.state_
                color: App.syncFailed ? Theme.danger : Theme.soft
                font.pixelSize: 13
            }
        }
    }
}
