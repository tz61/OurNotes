import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// An item's fields, to write in. Each is kept as it is left, and all of them with the page.
AppPage {
    id: page
    objectName: "editPage"
    required property string key
    function again() { return ["EditPage", { key: key }] }
    property var fields: []
    property bool all: false  // also those that are rarely filled
    readonly property bool more: fields.some(f => !f.main)
    signal keep()
    function finish() {
        Qt.inputMethod.commit()
        keep()
    }
    Component.onCompleted: fields = App.fields(key)  // (what comes by sync meanwhile does not take the words from under the finger)
    T.StackView.onDeactivating: finish()
    Connections {
        target: Qt.application
        function onStateChanged() { if (Qt.application.state !== Qt.ApplicationActive) page.finish() }
    }
    Connections {
        target: App
        function onRevisionChanged() { if (App.item(page.key).key === undefined) window.gone(page) }
    }

    Flickable {
        id: flick
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        anchors.fill: parent
        anchors.bottomMargin: Math.max(0, window.keyboard)
        topMargin: bar.height
        property real above: topMargin  // (it changes as the device is turned: the top stays in sight)
        onTopMarginChanged: { if (contentY <= 2 - above) contentY = -topMargin; above = topMargin }
        contentHeight: column.height + 40 + window.safeBottom
        readonly property real gone: contentY + topMargin
        // The line written in stays in sight
        function follow() {
            const at = window.activeFocusItem
            if (!at || at.cursorRectangle === undefined || !page.visible || (window.popup && window.popup.visible))
                return
            const r = at.cursorRectangle, y = at.mapToItem(contentItem, 0, r.y).y
            if (y < contentY + bar.height + 30)
                contentY = Math.max(-topMargin, y - bar.height - 30)
            else if (y + r.height > contentY + height - 20)
                contentY = y + r.height + 20 - height
        }
        onHeightChanged: follow()
        Connections {
            target: window
            function onActiveFocusItemChanged() { flick.follow() }
        }
        Column {
            id: column
            x: Math.max(Theme.pad + window.safeLeft, (page.width - width) / 2)
            y: 8
            width: Math.min(page.width - 2 * Theme.pad - window.safeLeft - window.safeRight, 680)
            spacing: 18
            Card {
                Repeater {
                    model: page.fields
                    Item {
                        id: entry
                        required property var modelData
                        required property int index
                        readonly property bool shown: modelData.main || page.all
                        readonly property Item area: box.item
                        property string kept: area ? area.asSet : ""  // (what is typed is told apart from it)
                        function keep() {
                            if (!area || area.text === kept)
                                return
                            kept = area.text
                            const wrong = App.setField(page.key, modelData.name, kept)
                            if (wrong !== "")
                                window.say(wrong)
                        }
                        Connections { target: page; function onKeep() { entry.keep() } }
                        visible: shown
                        width: parent ? parent.width : 0
                        height: shown ? box.y + box.height + 6 : 0
                        Rectangle { visible: entry.index > 0; x: 16; width: parent.width - 16; height: 1; color: Theme.line }
                        Text {
                            x: 16
                            y: 11
                            width: parent.width - 32
                            text: entry.modelData.label
                            textFormat: Text.PlainText
                            color: entry.area && entry.area.activeFocus ? Theme.accent : Theme.soft
                            font.pixelSize: 13
                            elide: Text.ElideRight
                        }
                        MouseArea {  // its label too
                            anchors.fill: parent
                            onClicked: { entry.area.forceActiveFocus(); Qt.inputMethod.show() }
                        }
                        Loader {
                            id: box
                            y: 28
                            width: parent.width
                            sourceComponent: entry.modelData.tall ? tall : low
                        }
                        Component {
                            id: tall
                            T.TextArea {
                                property string asSet
                                Component.onCompleted: { App.letScroll(this); text = entry.modelData.value; asSet = text }
                                objectName: "field-" + entry.modelData.name
                                Accessible.name: entry.modelData.label
                                implicitHeight: contentHeight + topPadding + bottomPadding
                                leftPadding: 16
                                rightPadding: 16
                                topPadding: 5
                                bottomPadding: 8
                                textFormat: TextEdit.PlainText
                                wrapMode: TextEdit.Wrap
                                color: Theme.ink
                                selectionColor: Theme.accent
                                selectedTextColor: Theme.overAccent
                                font.pixelSize: Theme.body
                                onActiveFocusChanged: if (!activeFocus) entry.keep()
                                onCursorRectangleChanged: if (activeFocus) flick.follow()
                            }
                        }
                        Component {
                            id: low
                            T.TextField {
                                property string asSet
                                Component.onCompleted: { App.letScroll(this); text = entry.modelData.value; asSet = text; cursorPosition = 0 }
                                objectName: "field-" + entry.modelData.name
                                Accessible.name: entry.modelData.label
                                implicitHeight: 36
                                leftPadding: 16
                                rightPadding: 16
                                verticalAlignment: TextInput.AlignVCenter
                                color: Theme.ink
                                selectionColor: Theme.accent
                                selectedTextColor: Theme.overAccent
                                font.pixelSize: Theme.body
                                inputMethodHints: /^(url|DOI)$/.test(entry.modelData.name) ? Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText : Qt.ImhNone
                                EnterKey.type: Qt.EnterKeyDone
                                onAccepted: { focus = false; Qt.inputMethod.hide() }
                                onActiveFocusChanged: if (!activeFocus) entry.keep()
                            }
                        }
                    }
                }
            }
            PillButton {
                objectName: "moreFields"
                visible: page.more && !page.all
                width: parent.width
                kind: "quiet"
                text: qsTr("More Fields")
                onClicked: page.all = true
            }
        }
        T.ScrollIndicator.vertical: Slim {}
    }

    TopBar {
        id: bar
        title: qsTr("Details")
        raised: flick.gone > 4
        onBack: window.leave()
        Item {
            width: done.width + 16
            height: Theme.touch
            PillButton {
                id: done
                objectName: "editDone"
                x: 6
                anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 34
                implicitWidth: 74
                text: qsTr("Done")
                onClicked: window.leave()
            }
        }
    }
}
