import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import OurNotesMobile

Page {
    id: page
    objectName: "libraryPage"

    header: ToolBar {
        topPadding: window.safeTop
        leftPadding: window.safeLeft + 4
        rightPadding: window.safeRight + 4
        RowLayout {
            anchors.fill: parent
            spacing: 0
            IconButton {
                name: "sidebar"
                label: qsTr("Collections")
                visible: !window.wide
                onClicked: drawer.open()
            }
            TextField {
                id: search
                objectName: "search"
                Layout.fillWidth: true
                Layout.leftMargin: 6
                Layout.preferredHeight: 42
                topPadding: 0
                bottomPadding: 0
                Material.containerStyle: Material.Filled
                placeholderText: App.collection === "" ? qsTr("Search all items")
                                                        : qsTr("Search %1").arg(App.collectionName)
                inputMethodHints: Qt.ImhNoPredictiveText
                onTextChanged: App.query = text
            }
            IconButton {
                name: "close"
                label: qsTr("Clear")
                visible: search.text !== ""
                onClicked: search.clear()
            }
            IconButton {
                name: App.syncFailed ? "sync-error" : "sync"
                label: qsTr("Sync")
                visible: App.signedIn
                onClicked: App.syncing ? window.say(App.syncStatus) : App.sync()
                RotationAnimation on rotation {
                    running: App.syncing
                    from: 0; to: 360; duration: 1200
                    loops: Animation.Infinite
                    onStopped: parent.rotation = 0
                }
            }
            IconButton {
                name: "menu"
                label: qsTr("Menu")
                onClicked: sortMenu.open()
                Menu {
                    id: sortMenu
                    y: parent.height
                    Repeater {
                        model: [qsTr("Newest First"), qsTr("By Title"), qsTr("By Author"), qsTr("By Year")]
                        MenuItem {
                            required property string modelData
                            required property int index
                            text: modelData
                            checkable: true
                            checked: App.sort === index
                            onTriggered: App.sort = index
                        }
                    }
                    MenuSeparator {}
                    MenuItem {
                        objectName: "settingsItem"
                        text: qsTr("Settings and Sync…")
                        onTriggered: window.openSettings()
                    }
                }
            }
        }
    }

    Drawer {
        id: drawer
        width: Math.min(320, window.width * 0.85)
        height: window.height
        interactive: !window.wide && page.StackView.status === StackView.Active
        LibraryPanel {
            anchors.fill: parent
            onChosen: drawer.close()
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        Loader {
            active: window.wide
            visible: active
            Layout.preferredWidth: 280
            Layout.fillHeight: true
            sourceComponent: LibraryPanel {}
        }
        Rectangle {
            visible: window.wide
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            color: Qt.alpha(page.Material.foreground, 0.12)
        }
        ListView {
            id: list
            objectName: "items"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: App.items
            bottomMargin: window.safeBottom
            rightMargin: window.safeRight
            delegate: ItemDelegate {
                id: row
                required property string key
                required property string title
                required property string subtitle
                required property string kind
                required property bool hasPdf
                width: list.width
                rightPadding: 0
                onClicked: window.openItem(key)
                onPressAndHold: stackPush()
                function stackPush() { page.StackView.view.push("ItemPage.qml", { key: key }) }
                contentItem: RowLayout {
                    spacing: 12
                    Image {
                        source: "image://icon/" + (row.kind === "attachment" ? "type-pdf" : row.kind === "note" ? "type-note"
                                                                                       : "type:" + row.kind)
                        sourceSize: Qt.size(72, 72)
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 4
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            text: row.title
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            font.pixelSize: 15
                        }
                        Label {
                            Layout.fillWidth: true
                            text: row.subtitle
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            opacity: 0.65
                            font.pixelSize: 13
                        }
                    }
                    IconButton {  // (its notes, other files, fields)
                        name: "next"
                        label: qsTr("Details")
                        iconSize: 18
                        visible: row.hasPdf && row.kind !== "attachment"
                        onClicked: row.stackPush()
                    }
                }
            }
            ScrollBar.vertical: ScrollBar {}

            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 360)
                visible: list.count === 0
                spacing: 12
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: App.query !== "" ? qsTr("Nothing found.")
                        : App.syncing ? App.syncStatus
                        : App.signedIn ? qsTr("No items here.")
                        : qsTr("Sign in to your ournotesd server to bring your library here.")
                    textFormat: Text.PlainText
                }
                Button {
                    objectName: "signInButton"
                    Layout.alignment: Qt.AlignHCenter
                    visible: !App.signedIn && App.query === ""
                    text: qsTr("Sign In…")
                    highlighted: true
                    onClicked: window.openSettings()
                }
            }
        }
    }
}
