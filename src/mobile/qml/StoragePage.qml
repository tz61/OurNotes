import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// The room the library takes on this device and on the server, and how that is doing.
ScrollPage {
    id: page
    objectName: "storagePage"
    function again() { return ["StoragePage", {}] }
    title: qsTr("Storage and Sync Status")
    Component.onCompleted: App.tools.look()
    Connections {
        target: App
        function onAccountChanged() { if (!App.signingIn) App.tools.look() }
    }
    readonly property var here: App.tools.storage
    readonly property var there: App.tools.server
    buttons: IconButton {
        objectName: "lookAgain"
        name: "sync"
        label: qsTr("Refresh")
        enabled: !App.tools.looking
        onClicked: App.tools.look()
    }

    component Room: Item {  // a disk: how full it is
        id: room
        property var disk: ({})
        property bool line: true
        visible: disk !== undefined && disk.of !== undefined
        width: parent.width
        height: visible ? 66 : 0
        Rectangle { visible: room.line; x: 16; width: parent.width - x; height: 1; color: Theme.line }
        Text {
            x: 16
            y: 13
            width: parent.width - 32
            text: room.visible ? qsTr("%1 free of %2").arg(room.disk.free).arg(room.disk.of) : ""
            color: Theme.ink
            font.pixelSize: Theme.body
            elide: Text.ElideRight
        }
        Rectangle {
            x: 16
            y: 43
            width: parent.width - 32
            height: 8
            radius: 4
            color: Theme.fill
            Rectangle {
                readonly property real part: room.visible ? Math.max(0.02, Math.min(1, room.disk.used)) : 0
                width: parent.width * part
                height: parent.height
                radius: 4
                color: part > 0.9 ? Theme.danger : Theme.accent
            }
        }
    }
    component Libraries: Card {
        id: libraries
        property var all: []
        visible: all.length > 0
        Repeater {
            model: libraries.all
            CardRow {
                required property var modelData
                required property int index
                line: index > 0
                enabled: false
                icon_: "library"
                text: modelData.name
                subtitle: modelData.about + (modelData.readOnly ? " · " + qsTr("read only") : "")
                value: modelData.size
            }
        }
    }

    Card {
        title: qsTr("This device")
        CardRow {
            objectName: "localFiles"
            enabled: false
            icon_: "pdf"
            text: qsTr("PDFs and other files")
            subtitle: page.here.files ?? (page.here.error ?? qsTr("Counting…"))
            value: page.here.fileSize ?? ""
        }
        CardRow {
            objectName: "missingFiles"
            visible: (page.here.missing ?? "") !== ""
            line: true
            enabled: false
            icon_: "cloud-down"
            text: qsTr("Not on this device")
            subtitle: App.signedIn ? qsTr("They come from the server when they are opened.") : ""
            value: page.here.missing ?? ""
        }
        CardRow {
            visible: page.here.database !== undefined
            line: true
            enabled: false
            icon_: "data"
            text: qsTr("Library database")
            value: page.here.database ?? ""
        }
        CardRow {
            objectName: "unsent"
            visible: (page.here.unsent ?? "") !== ""
            line: true
            enabled: false
            icon_: "sync"
            text: qsTr("Not sent yet")
            value: page.here.unsent ?? ""
        }
        Room { disk: page.here.disk }
    }
    Libraries { title: qsTr("Libraries on this device"); all: page.here.libraries ?? [] }

    Card {
        title: App.signedIn ? qsTr("Server: %1").arg(App.server.replace(/^https?:\/\//, "")) : qsTr("Server")
        CardRow {
            objectName: "serverState"
            icon_: page.there.error !== undefined ? "cloud-alert" : "server"
            iconColor: page.there.error !== undefined ? Theme.danger : Theme.accent
            enabled: !App.signedIn
            leads: !App.signedIn
            text: !App.signedIn ? qsTr("Not signed in") : page.there.error !== undefined ? qsTr("Could not be reached")
                : page.there.version ?? qsTr("Asking the server…")
            subtitle: !App.signedIn ? qsTr("The library is on this device only.") : page.there.error
                ?? (page.there.running !== undefined ? qsTr("Running for %1").arg(page.there.running) : "")
            onClicked: window.openSettings()
        }
        CardRow {
            objectName: "serverFiles"
            visible: page.there.files !== undefined
            line: true
            enabled: false
            icon_: "pdf"
            text: qsTr("Everyone's files")
            subtitle: page.there.files ?? ""
            value: page.there.fileSize ?? ""
        }
        CardRow {
            visible: page.there.database !== undefined
            line: true
            enabled: false
            icon_: "data"
            text: qsTr("Database")
            value: page.there.database ?? ""
        }
        Room { disk: page.there.disk }
        PartRow {
            readonly property var of_: page.there.translated ?? ({})
            objectName: "serverTranslated"
            visible: of_.said !== undefined
            text: qsTr("Translated")
            value: of_.said ?? ""
            part: of_.part ?? 0
            subtitle: visible ? qsTr("This month; starts anew on %1").arg(of_.again) : ""
        }
        PartRow {
            readonly property var of_: page.there.spoken ?? ({})
            objectName: "serverSpoken"
            visible: of_.said !== undefined
            text: qsTr("Read aloud")
            value: of_.said ?? ""
            part: of_.part ?? 0
            subtitle: visible ? qsTr("This month; starts anew on %1").arg(of_.again) : ""
        }
    }
    Libraries { title: qsTr("Libraries on the server"); all: page.there.libraries ?? [] }
}
