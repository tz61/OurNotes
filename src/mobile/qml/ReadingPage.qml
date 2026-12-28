import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// The time PDFs and notes were read, on all the user's devices: by day, and what a day's time
// went to.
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
        if (what.noteLast ?? what.note)
            window.openNote(what.key)
        else
            window.openPdf(what.key)
    }
    readonly property var colours: App.tools.readingColours(Theme.which)
    function colourOf(i) { return i < 0 ? Theme.faint : colours[i] }
    property int shown: 0  // what a day's time went to; its sessions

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
        title: (page.chosen.title ?? "") + " · " + ((page.chosen.sessions ?? []).length ? page.chosen.text : qsTr("nothing read"))
        Item {  // a column for each hour, and under them when exactly
            id: hours
            objectName: "hours"
            width: parent.width
            height: 176
            readonly property real edge: 14
            readonly property real wide: width - 28
            readonly property real base: height - 42
            readonly property real high: base - 28
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("The hours of the day")
            Repeater {
                model: [1, 0.5]
                Item {
                    required property real modelData
                    y: hours.base - hours.high * (page.chosen.hour ?? 1) * modelData
                    width: hours.width
                    Rectangle { x: hours.edge; width: hours.wide; height: 1; color: Theme.line }
                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 14
                        anchors.bottom: parent.top
                        anchors.bottomMargin: 2
                        text: qsTr("%1 min").arg(60 * parent.modelData)
                        color: Theme.faint
                        font.pixelSize: Theme.tiny
                    }
                }
            }
            Repeater {
                model: page.chosen.hours ?? []
                Item {
                    id: hour
                    required property var modelData
                    required property int index
                    x: hours.edge + hours.wide * (index + 0.5) / 24 - width / 2
                    y: hours.base - hours.high
                    width: Math.min(24, hours.wide / 24 * 0.68)
                    height: hours.high
                    Repeater {
                        model: hour.modelData
                        Rectangle {
                            required property var modelData
                            required property int index
                            readonly property bool last: index === hour.modelData.length - 1
                            readonly property real tall: Math.max(hour.height * modelData.part, last && index === 0 ? 2 : 0)
                            readonly property real gap: last || tall < 4 ? 0 : 1.5
                            y: hour.height * (1 - modelData.from) - tall + gap
                            width: parent.width
                            height: tall - gap
                            topLeftRadius: last ? Math.min(3, height) : 0
                            topRightRadius: topLeftRadius
                            color: page.colourOf(modelData.colour)
                        }
                    }
                }
            }
            Rectangle {
                id: strip
                x: hours.edge
                y: hours.base + 6
                width: hours.wide
                height: 7
                radius: 3.5
                color: Theme.fill
                Repeater {
                    model: page.chosen.spans ?? []
                    Rectangle {
                        required property var modelData
                        x: strip.width * modelData.from
                        width: Math.max(1.5, strip.width * modelData.part)
                        height: strip.height
                        radius: Math.min(1, width / 2)
                        color: page.colourOf(modelData.colour)
                    }
                }
            }
            Repeater {
                model: [0, 6, 12, 18, 24]
                Text {
                    required property int modelData
                    x: Math.max(hours.edge, Math.min(hours.edge + hours.wide - width, hours.edge + hours.wide * modelData / 24 - width / 2))
                    y: strip.y + 13
                    text: Qt.formatTime(new Date(2000, 0, 1, modelData % 24), Qt.locale().timeFormat(Locale.ShortFormat).toLowerCase().includes("a") ? "h AP" : "HH:mm")
                    color: Theme.soft
                    font.pixelSize: Theme.tiny
                }
            }
        }
    }
    Column {
        width: parent.width
        spacing: 12
        Segments {
            objectName: "readingShown"
            width: parent.width
            model: [qsTr("Papers and Notes"), qsTr("Sessions")]
            current: page.shown
            onChosen: index => page.shown = index
        }
        Card {
            CardRow {
                visible: (page.chosen.sessions ?? []).length === 0
                enabled: false
                text: qsTr("Nothing read")
                ink: Theme.soft
            }
            Repeater {
                model: page.shown === 0 ? page.chosen.items ?? [] : []
                T.AbstractButton {  // its title and time, and its part of the day as a bar in its colour
                    id: item
                    required property var modelData
                    required property int index
                    objectName: "readItem"
                    width: parent ? parent.width : 0
                    height: modelData.notes === "" ? 72 : 92
                    Accessible.name: [modelData.title, modelData.text, modelData.share, modelData.notes].filter(s => s !== "").join(", ")
                    onClicked: page.open(modelData)
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 4
                        radius: 12
                        color: Theme.ink
                        opacity: item.down ? 0.06 : 0
                        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
                    }
                    Rectangle { visible: item.index > 0; x: 50; width: parent.width - x; height: 1; color: Theme.line }
                    Icon {
                        x: 16
                        y: 14
                        name: item.modelData.note ? "note" : "pdf"
                        size: 21
                        color: Theme.kindColor(item.modelData.note ? "note" : "pdf")
                    }
                    Text {
                        id: time
                        anchors.right: parent.right
                        anchors.rightMargin: 16
                        y: 14
                        text: item.modelData.text
                        color: Theme.ink
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }
                    Text {
                        x: 50
                        y: 13
                        width: time.x - x - 12
                        text: item.modelData.title
                        textFormat: Text.PlainText
                        color: Theme.ink
                        font.pixelSize: Theme.body
                        elide: Text.ElideRight
                    }
                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 16
                        y: 43
                        text: item.modelData.share
                        color: Theme.soft
                        font.pixelSize: 13
                    }
                    Text {
                        x: 50
                        y: 63
                        text: item.modelData.notes
                        color: Theme.soft
                        font.pixelSize: 13
                    }
                    Rectangle {
                        id: track
                        x: 50
                        y: 48
                        width: item.width - x - 72
                        height: 6
                        radius: 3
                        color: Theme.fill
                        Rectangle {
                            width: Math.max(6, track.width * item.modelData.part)
                            height: 6
                            radius: 3
                            color: page.colourOf(item.modelData.colour)
                        }
                    }
                }
            }
            Repeater {
                model: page.shown === 1 ? page.chosen.sessions ?? [] : []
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
    }
    Card {
        visible: page.all.papers.length > 0
        title: qsTr("Most read, 30 days")
        remark: qsTr("Counted while a PDF or a note is in front and is touched now and then, on this device and on your others; kept in your own library.")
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
