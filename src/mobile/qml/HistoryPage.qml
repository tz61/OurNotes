import QtQuick
import OurNotesMobile

// The last syncs, the newest first; a touch shows what one brought in and sent out.
ScrollPage {
    id: page
    objectName: "historyPage"
    function again() { return ["HistoryPage", {}] }
    title: qsTr("Sync History")
    readonly property var runs: { App.tools.syncs; return App.tools.runs() }
    Nothing {
        visible: page.runs.length === 0
        icon_: "history"
        text: qsTr("No syncs yet.")
    }
    Card {
        visible: page.runs.length > 0
        remark: qsTr("What the last syncs brought in (↓) and sent out (↑). Something changed in several syncs is listed once, under the last.")
        Repeater {
            model: page.runs
            CardRow {
                required property var modelData
                required property int index
                objectName: "run"
                line: index > 0
                icon_: modelData.ok ? modelData.changes > 0 ? "cloud-check" : "cloud" : "cloud-alert"
                iconColor: modelData.ok ? Theme.accent : Theme.danger
                text: modelData.what
                subtitle: [modelData.when, modelData.server, modelData.by].filter(s => s !== "").join(" · ")
                leads: modelData.changes > 0 || modelData.error !== ""
                enabled: leads
                onClicked: window.openTool("RunPage", { run: modelData, rows: App.tools.changes(index) })
            }
        }
    }
}
