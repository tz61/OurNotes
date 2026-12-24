import QtQuick
import OurNotesMobile

// What the desktop has under Tools.
ScrollPage {
    id: page
    objectName: "toolsPage"
    function again() { return ["ToolsPage", {}] }
    title: qsTr("Tools")
    Card {
        title: qsTr("Sync")
        CardRow {
            objectName: "toolSync"
            icon_: App.syncFailed ? "cloud-alert" : "sync"
            iconColor: App.syncFailed ? Theme.danger : Theme.accent
            text: !App.signedIn ? qsTr("Sync") : App.syncing ? qsTr("Syncing…") : App.syncFailed ? qsTr("Try Again") : qsTr("Sync Now")
            subtitle: !App.signedIn ? qsTr("This device is not signed in to a server.") : App.syncFailed ? App.syncStatus : window.synced
            leads: !App.signedIn
            enabled: !App.syncing
            onClicked: App.signedIn ? App.sync() : window.openSettings()
        }
        CardRow {
            objectName: "toolHistory"
            line: true
            icon_: "history"
            text: qsTr("Sync History")
            leads: true
            onClicked: window.openTool("HistoryPage")
        }
        CardRow {
            objectName: "toolConflicts"
            line: true
            icon_: "differ"
            text: qsTr("Sync Conflicts")
            value: App.tools.conflictCount > 0 ? App.tools.conflictCount : ""
            leads: true
            onClicked: window.openTool("ConflictsPage")
        }
        CardRow {
            objectName: "toolStorage"
            line: true
            icon_: "data"
            text: qsTr("Storage and Sync Status")
            leads: true
            onClicked: window.openTool("StoragePage")
        }
        CardRow {
            objectName: "toolServers"
            line: true
            icon_: "server"
            text: qsTr("Sync Settings")
            subtitle: App.signedIn ? App.server.replace(/^https?:\/\//, "") : ""
            leads: true
            onClicked: window.openSettings()
        }
    }
    Card {
        title: qsTr("Library")
        CardRow {
            objectName: "toolReading"
            icon_: "clock"
            text: qsTr("Reading Time")
            value: App.readToday === "" ? "" : qsTr("%1 today").arg(App.readToday)
            leads: true
            onClicked: window.openTool("ReadingPage")
        }
        CardRow {
            objectName: "toolDuplicates"
            line: true
            icon_: "copy"
            text: qsTr("Duplicate Items")
            leads: true
            onClicked: window.openTool("DuplicatesPage")
        }
        CardRow {
            objectName: "toolIndex"
            line: true
            icon_: "search"
            text: qsTr("Rebuild Full-Text Index")
            subtitle: App.indexStatus
            onClicked: { App.rebuildIndex(); window.say(qsTr("The PDFs on this device are read again, to find words in them")) }
        }
    }
}
