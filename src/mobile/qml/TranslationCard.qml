import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// Words of the page and their translation, at the bottom; the page stays in use over it.
Item {
    id: card
    property bool shown: false
    readonly property real most: window.height * 0.5
    signal closed()
    function show(text) {
        shown = true
        flick.contentY = 0
        translator.translate(text)
    }
    function close() {
        if (!shown)
            return
        shown = false
        translator.clear()
        closed()
    }
    Translator { id: translator; objectName: "translator" }

    visible: y < parent.height
    anchors.horizontalCenter: parent.horizontalCenter
    width: Math.min(parent.width - 20, 520)
    height: head.height + Math.min(most, body.height + 6) + 12
    y: shown ? parent.height - height - Math.max(window.safeBottom, 8) - 10 : parent.height + 12
    Behavior on y { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
    Behavior on height { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
    Float { anchors.fill: parent; radius: 24 }
    Item {
        id: head
        x: 8
        width: parent.width - 16
        height: 50
        Row {
            id: languagesRow
            readonly property real room: head.width - buttons.width - 18
            anchors.verticalCenter: parent.verticalCenter
            x: 10
            spacing: 8
            Text {
                id: from
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, languagesRow.room * 0.4)
                elide: Text.ElideRight
                visible: text !== "" && languagesRow.room > 190  // (narrower: what it is put into, alone)
                text: translator.from
                textFormat: Text.PlainText
                color: Theme.soft
                font.pixelSize: Theme.small
            }
            Icon { anchors.verticalCenter: parent.verticalCenter; visible: from.visible; name: "next"; size: 14; color: Theme.faint }
            T.AbstractButton {
                id: into
                objectName: "translateInto"
                anchors.verticalCenter: parent.verticalCenter
                implicitWidth: Math.min(language.implicitWidth + 42, languagesRow.room - (from.visible ? from.width + 30 : 0))
                implicitHeight: 34
                Accessible.name: qsTr("Translate into")
                onClicked: languages.open()
                background: Rectangle { radius: 17; color: Theme.tint; opacity: into.down ? 0.6 : 1 }
                contentItem: Item {
                    Text {
                        id: language
                        x: 13
                        width: parent.width - 42
                        elide: Text.ElideRight
                        anchors.verticalCenter: parent.verticalCenter
                        text: translator.targetName
                        textFormat: Text.PlainText
                        color: Theme.accent
                        font.pixelSize: Theme.small
                        font.weight: Font.DemiBold
                    }
                    Icon { anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter; name: "down"; size: 15; color: Theme.accent }
                }
            }
        }
        Row {
            id: buttons
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            IconButton {
                objectName: "translationCopy"
                name: "copy"; label: qsTr("Copy the Translation"); iconSize: 21
                enabled: translator.answer !== ""
                onClicked: { App.copy(translator.answer); window.say(qsTr("Copied")) }
            }
            IconButton { name: "external"; label: qsTr("Open in Google Translate"); iconSize: 21; onClicked: Qt.openUrlExternally(translator.page()) }
            IconButton { name: "close"; label: qsTr("Close"); iconSize: 21; onClicked: card.close() }
        }
    }
    Flickable {
        id: flick
        y: head.height
        x: 18
        width: parent.width - 36
        height: parent.height - y - 12
        clip: true
        contentHeight: body.height
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: body
            width: parent.width
            spacing: 8
            Text {
                width: parent.width
                text: translator.text
                textFormat: Text.PlainText
                visible: translator.text.length <= 60
                color: Theme.soft
                font.pixelSize: 15
                wrapMode: Text.Wrap
            }
            Text {
                visible: text !== ""
                text: translator.phonetic === "" ? "" : "/" + translator.phonetic + "/"
                textFormat: Text.PlainText
                color: Theme.soft
                font.pixelSize: Theme.small
            }
            Text {
                objectName: "translation"
                width: parent.width
                text: translator.busy ? qsTr("Translating…") : translator.error !== "" ? translator.error : translator.answer
                textFormat: Text.PlainText
                color: translator.busy || translator.error !== "" ? Theme.soft : Theme.ink
                font.pixelSize: translator.answer.length <= 40 && translator.answer !== "" ? 21 : 17
                font.weight: translator.answer.length <= 40 && translator.answer !== "" ? Font.DemiBold : Font.Normal
                lineHeight: 1.15
                wrapMode: Text.Wrap
            }
            Repeater {
                model: translator.meanings
                Row {
                    required property var modelData
                    width: body.width
                    spacing: 10
                    Text {
                        width: 64
                        text: modelData.kind
                        textFormat: Text.PlainText
                        color: Theme.accent
                        font.pixelSize: Theme.small
                        elide: Text.ElideRight
                    }
                    Text {
                        width: parent.width - 74
                        text: modelData.terms
                        textFormat: Text.PlainText
                        color: Theme.ink
                        font.pixelSize: 15
                        wrapMode: Text.Wrap
                    }
                }
            }
            Text {
                width: parent.width
                visible: text !== ""
                text: translator.remark
                textFormat: Text.PlainText
                color: Theme.soft
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
        }
    }
    Sheet {
        id: languages
        objectName: "languages"
        title: qsTr("Translate Into")
        list: names
        ListView {
            id: names
            anchors.fill: parent
            clip: true
            maximumFlickVelocity: 8000
            bottomMargin: window.safeBottom + 12
            model: translator.languages
            delegate: MenuRow {
                required property var modelData
                width: names.width
                menu: languages
                text: modelData.name
                chosen: modelData.code === translator.target
                onClicked: translator.target = modelData.code
            }
            T.ScrollIndicator.vertical: Slim {}
        }
    }
}
