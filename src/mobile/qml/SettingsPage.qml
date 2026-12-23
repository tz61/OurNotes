import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import OurNotesMobile

Page {
    id: page
    objectName: "settingsPage"
    header: ToolBar {
        topPadding: window.safeTop
        leftPadding: window.safeLeft + 4
        rightPadding: window.safeRight + 4
        RowLayout {
            anchors.fill: parent
            IconButton { name: "prev"; label: qsTr("Back"); onClicked: page.StackView.view.pop() }
            Label { Layout.fillWidth: true; text: qsTr("Settings"); font.pixelSize: 17 }
        }
    }

    Connections {
        target: App
        function onAccountChanged() { if (App.signedIn) password.clear() }
    }

    Flickable {
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        anchors.fill: parent
        contentHeight: column.height + 32 + window.safeBottom
        ColumnLayout {
            id: column
            x: Math.max(16 + window.safeLeft, (page.width - width) / 2)
            y: 16
            width: Math.min(page.width - 32 - window.safeLeft - window.safeRight, 560)
            spacing: 10

            Label { text: qsTr("Sync"); font.pixelSize: 18; font.bold: true }
            ColumnLayout {
                visible: !App.signedIn
                Layout.fillWidth: true
                spacing: 12
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    opacity: 0.75
                    text: qsTr("Your ournotesd server, the one your computers sync with. Only a sign-in token is kept on this device, not the password.")
                }
                TextField {
                    id: server
                    objectName: "server"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Server, such as https://example.org:8642")
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                }
                TextField {
                    id: user
                    objectName: "user"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Username")
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                }
                TextField {
                    id: password
                    objectName: "password"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Password")
                    echoMode: TextInput.Password
                    EnterKey.type: Qt.EnterKeyGo
                    inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                    onAccepted: signIn.clicked()
                }
                CheckBox {
                    id: verify
                    objectName: "verify"
                    Layout.fillWidth: true
                    checked: true
                    text: qsTr("Verify the server's certificate")
                }
                Label {
                    Layout.fillWidth: true
                    visible: !verify.checked
                    wrapMode: Text.Wrap
                    opacity: 0.75
                    text: qsTr("Off, for a server with a certificate of its own making: someone on the way to it could pose as the server.")
                }
                Button {
                    id: signIn
                    objectName: "signIn"
                    highlighted: true
                    enabled: server.text.trim() !== "" && user.text.trim() !== "" && password.text !== "" && !App.signingIn
                    text: App.signingIn ? qsTr("Signing In…") : qsTr("Sign In")
                    onClicked: {
                        if (!enabled)
                            return
                        App.signIn(server.text, user.text, password.text, verify.checked)
                    }
                }
            }
            ColumnLayout {
                visible: App.signedIn
                Layout.fillWidth: true
                spacing: 10
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WrapAnywhere
                    textFormat: Text.PlainText
                    text: qsTr("%1 at %2").arg(App.username).arg(App.server)
                }
                Label {
                    objectName: "syncStatus"
                    Layout.fillWidth: true
                    visible: text !== ""
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    opacity: 0.75
                    color: App.syncFailed ? Material.color(Material.Red) : Material.foreground
                    text: App.syncStatus
                }
                RowLayout {
                    Button { text: qsTr("Sync Now"); enabled: !App.syncing; onClicked: App.sync() }
                    Button { text: qsTr("Sign Out…"); flat: true; onClicked: leave.open() }
                }
                SwitchDelegate {
                    Layout.fillWidth: true
                    leftPadding: 0
                    rightPadding: 0
                    text: qsTr("Download all files")
                    checked: App.downloadAll
                    onToggled: App.downloadAll = checked
                }
                Label {
                    Layout.fillWidth: true
                    Layout.topMargin: -8
                    wrapMode: Text.Wrap
                    opacity: 0.65
                    font.pixelSize: 13
                    text: qsTr("Off, a PDF is downloaded when it is first opened, and stays here.")
                }
            }

            Label { text: qsTr("Reading"); font.pixelSize: 18; font.bold: true; Layout.topMargin: 14 }
            SwitchDelegate {
                Layout.fillWidth: true
                leftPadding: 0
                rightPadding: 0
                text: qsTr("Draw with a pen only")
                checked: App.penOnly
                onToggled: App.penOnly = checked
            }
            Label {
                Layout.fillWidth: true
                Layout.topMargin: -8
                wrapMode: Text.Wrap
                opacity: 0.65
                font.pixelSize: 13
                text: qsTr("A finger scrolls with any tool, and a palm on the screen draws nothing.")
            }
            Label {
                Layout.topMargin: 20
                opacity: 0.6
                objectName: "about"
                text: "OurNotes " + App.version + (App.built === "" ? "" : "\n" + qsTr("Built %1").arg(App.built)) + "\n" + qsTr("Free software, under the GNU Affero General Public License v3.")
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
        }
        ScrollBar.vertical: ScrollBar {}
    }

    Dialog {
        id: leave
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 420)
        modal: true
        focus: true
        onAboutToShow: window.popup = leave
        title: qsTr("Sign Out?")
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: App.signOut()
        contentItem: Label {
            wrapMode: Text.Wrap
            text: qsTr("The library stays on this device, and is no longer synced.")
        }
    }
}
