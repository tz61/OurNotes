import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// The time PDFs were read, on all the user's devices: by day, and by paper.
ScrollPage {
    id: page
    objectName: "readingPage"
    function again() { return ["ReadingPage", {}] }
    title: qsTr("Reading Time")
    property int read: 0
    Connections { target: App; function onReadingChanged() { ++page.read } }
    readonly property var all: { page.read; return App.tools.reading() }
    property string day: all.days[all.days.length - 1].day
    readonly property var chosen: { page.read; return App.tools.readingOn(page.day) }
    function open(what) {
        if (what.library === 0) {
            window.say(qsTr("It is not in the library any more"))
            return
        }
        if (App.libraryId !== what.library)
            App.libraryId = what.library
        window.openPdf(what.key)
    }

    Row {
        width: parent.width
        spacing: 10
        component Sum: Rectangle {
            property string words
            property string time
            width: (parent.width - 20) / 3
            height: 82
            radius: 16
            color: Theme.surface
            Accessible.role: Accessible.StaticText
            Accessible.name: words + ": " + time
            Column {
                anchors.centerIn: parent
                width: parent.width - 16
                spacing: 5
                Text {
                    width: parent.width
                    text: parent.parent.time
                    color: Theme.ink
                    font.pixelSize: 18
                    font.weight: Font.Bold
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 12
                    horizontalAlignment: Text.AlignHCenter
                }
                Text {
                    width: parent.width
                    text: parent.parent.words
                    color: Theme.soft
                    font.pixelSize: 13
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                }
            }
        }
        Sum { objectName: "readToday"; words: qsTr("Today"); time: page.all.today }
        Sum { words: qsTr("7 days"); time: page.all.week }
        Sum { words: qsTr("30 days"); time: page.all.month }
    }

    Card {
        title: qsTr("Last 14 days")
        Item {
            width: parent.width
            height: 176
            Text {  // the scale: so many hours at the line
                anchors.right: parent.right
                anchors.rightMargin: 14
                y: 8
                text: qsTr("%1 h").arg(page.all.most / 3600)
                color: Theme.faint
                font.pixelSize: Theme.tiny
            }
            Rectangle { x: 14; y: 26; width: parent.width - 28; height: 1; color: Theme.line }
            Row {
                id: bars
                x: 8
                y: 27
                width: parent.width - 16
                height: parent.height - 27 - 6
                Repeater {
                    model: page.all.days
                    T.AbstractButton {
                        id: bar
                        required property var modelData
                        objectName: "day"
                        readonly property bool on: page.day === modelData.day
                        width: bars.width / 14
                        height: bars.height
                        Accessible.name: modelData.name + ": " + modelData.text
                        onClicked: page.day = modelData.day
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: number.top
                            anchors.bottomMargin: 4
                            width: Math.min(24, parent.width * 0.62)
                            height: bar.modelData.seconds > 0 ? Math.max(4, (bars.height - 34) * bar.modelData.seconds / page.all.most) : 2
                            radius: Math.min(4, height / 2)
                            color: bar.modelData.seconds > 0 ? bar.on ? Theme.accent : Qt.alpha(Theme.accent, 0.42) : Theme.fill
                        }
                        Rectangle {
                            anchors.centerIn: number
                            width: 24
                            height: 24
                            radius: 12
                            color: bar.on ? Theme.tint : "transparent"
                        }
                        Text {
                            id: number
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            height: 24
                            verticalAlignment: Text.AlignVCenter
                            text: bar.modelData.number
                            color: bar.on ? Theme.accent : bar.modelData.today ? Theme.ink : Theme.soft
                            font.pixelSize: 13
                            font.weight: bar.on || bar.modelData.today ? Font.DemiBold : Font.Normal
                        }
                    }
                }
            }
        }
    }
    Card {
        title: page.chosen.title ?? ""
        CardRow {
            visible: (page.chosen.sessions ?? []).length === 0
            enabled: false
            text: qsTr("Nothing read")
            ink: Theme.soft
        }
        Repeater {
            model: page.chosen.sessions ?? []
            CardRow {
                required property var modelData
                required property int index
                objectName: "session"
                line: index > 0
                text: modelData.title
                subtitle: [modelData.span, modelData.device].filter(s => s !== "").join(" · ")
                value: modelData.text
                onClicked: page.open(modelData)
            }
        }
    }
    Card {
        visible: page.all.papers.length > 0
        title: qsTr("Most read, 30 days")
        remark: qsTr("Counted while a PDF is in front and is touched now and then, on this device and on your others; kept in your own library.")
        Repeater {
            model: page.all.papers
            CardRow {
                required property var modelData
                required property int index
                objectName: "readPaper"
                line: index > 0
                text: modelData.title
                subtitle: modelData.about
                value: modelData.text
                onClicked: page.open(modelData)
            }
        }
    }
    Text {
        visible: !App.countsReading
        width: parent.width
        text: qsTr("This device does not count the time you read: see the settings.")
        color: Theme.soft
        font.pixelSize: 13
        wrapMode: Text.Wrap
    }
}
