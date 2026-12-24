import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

AppPage {
    id: page
    objectName: "settingsPage"

    // when the last sync was, as one says it
    property date now: new Date()
    Timer { interval: 20000; repeat: true; running: page.visible; onTriggered: page.now = new Date() }
    readonly property string synced: {
        const then = App.lastSync
        if (isNaN(then))
            return ""
        const minutes = Math.floor((Math.max(now.getTime(), then.getTime()) - then.getTime()) / 60000)
        return minutes < 1 ? qsTr("Up to date") : minutes < 60 ? qsTr("Synced %1 min ago").arg(minutes)
            : then.toDateString() === now.toDateString() ? qsTr("Synced at %1").arg(then.toLocaleTimeString(Qt.locale(), Locale.ShortFormat))
            : qsTr("Synced on %1").arg(then.toLocaleDateString(Qt.locale(), Locale.ShortFormat))
    }
    Connections {
        target: App
        function onAccountChanged() { if (App.signedIn) password.clear() }
    }

    Flickable {
        id: flick
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        anchors.fill: parent
        topMargin: bar.height
        contentHeight: column.height + 40 + window.safeBottom
        readonly property real gone: contentY + topMargin
        Column {
            id: column
            x: Math.max(Theme.pad + window.safeLeft, (page.width - width) / 2)
            y: 2
            width: Math.min(page.width - 2 * Theme.pad - window.safeLeft - window.safeRight, 560)
            spacing: 26

            Text {
                text: qsTr("Settings")
                color: Theme.ink
                font.pixelSize: Theme.large
                font.weight: Font.Bold
            }

            // --- not signed in ---
            Column {
                visible: !App.signedIn
                width: parent.width
                spacing: 12
                Text {
                    width: parent.width
                    text: qsTr("Sign in to the ournotesd server your computers sync with. This device keeps a sign-in token, not your password.")
                    color: Theme.soft
                    font.pixelSize: 15
                    lineHeight: 1.2
                    wrapMode: Text.Wrap
                }
                Item { width: 1; height: 2 }
                Field {
                    id: server
                    objectName: "server"
                    icon_: "server"
                    placeholderText: qsTr("Server, such as example.org:8642")
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                    EnterKey.type: Qt.EnterKeyNext
                    onAccepted: user.forceActiveFocus()
                }
                Field {
                    id: user
                    objectName: "user"
                    icon_: "user"
                    placeholderText: qsTr("Username")
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                    EnterKey.type: Qt.EnterKeyNext
                    onAccepted: password.forceActiveFocus()
                }
                Field {
                    id: password
                    objectName: "password"
                    icon_: "lock"
                    secret: true
                    placeholderText: qsTr("Password")
                    EnterKey.type: Qt.EnterKeyGo
                    inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                    onAccepted: signIn.clicked()
                }
                Card {
                    remark: verify.checked ? "" : qsTr("Off, for a server with a certificate of its own making: someone on the way to it could pose as the server.")
                    CardRow {
                        icon_: "shield"
                        text: qsTr("Verify the certificate")
                        onClicked: verify.toggle()
                        Toggle { id: verify; objectName: "verify"; checked: true }
                    }
                }
                PillButton {
                    id: signIn
                    objectName: "signIn"
                    width: parent.width
                    enabled: server.text.trim() !== "" && user.text.trim() !== "" && password.text !== "" && !App.signingIn
                    waits: App.signingIn
                    text: App.signingIn ? qsTr("Signing In…") : qsTr("Sign In")
                    onClicked: {
                        if (!enabled)
                            return
                        Qt.inputMethod.hide()
                        App.signIn(server.text, user.text, password.text, verify.checked)
                    }
                }
            }

            // --- signed in ---
            Card {
                visible: App.signedIn
                title: qsTr("Sync")
                remark: App.downloadAll ? qsTr("Every PDF of the library is kept on this device.")
                    : qsTr("A PDF comes when it is first opened, and stays on this device.")
                CardRow {
                    icon_: "user"
                    text: App.username
                    subtitle: App.server.replace(/^https?:\/\//, "")
                }
                CardRow {
                    line: true
                    objectName: "syncNow"
                    icon_: App.syncFailed ? "cloud-alert" : "sync"
                    iconColor: App.syncFailed ? Theme.danger : Theme.accent
                    text: App.syncing ? qsTr("Syncing…") : App.syncFailed ? qsTr("Try Again") : qsTr("Sync Now")
                    subtitle: App.syncFailed ? App.syncStatus : page.synced
                    enabled: !App.syncing
                    onClicked: App.sync()
                }
                CardRow {
                    line: true
                    icon_: "download"
                    text: qsTr("Download all files")
                    onClicked: App.downloadAll = !App.downloadAll
                    Toggle { checked: App.downloadAll; onToggled: App.downloadAll = checked }
                }
                CardRow {
                    line: true
                    icon_: "leave"
                    iconColor: Theme.danger
                    ink: Theme.danger
                    text: qsTr("Sign Out…")
                    onClicked: leave.open()
                }
            }
            Column {
                width: parent.width
                spacing: 8
                Text {
                    leftPadding: 4
                    text: qsTr("Appearance")
                    color: Theme.soft
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                Segments {
                    objectName: "appearance"
                    width: parent.width
                    implicitHeight: 42
                    model: [qsTr("Automatic"), qsTr("Light"), qsTr("Dark")]
                    current: App.appearance
                    onChosen: index => App.appearance = index
                }
            }

            Card {
                title: qsTr("Reading")
                remark: qsTr("With a pen only: a finger scrolls with any tool, and a palm on the screen draws nothing.")
                CardRow {
                    icon_: "pen"
                    text: qsTr("Draw with a pen only")
                    onClicked: App.penOnly = !App.penOnly
                    Toggle { checked: App.penOnly; onToggled: App.penOnly = checked }
                }
            }

            Card {
                title: qsTr("About")
                CardRow {
                    icon_: "info"
                    text: "OurNotes " + App.version
                    subtitle: App.built === "" ? "" : qsTr("Built %1").arg(App.built)
                    objectName: "about"
                }
                CardRow {
                    line: true
                    icon_: "code"
                    text: qsTr("Source and Releases")
                    subtitle: qsTr("Free software, under the GNU AGPL v3")
                    leads: true
                    onClicked: Qt.openUrlExternally("https://github.com/tz61/OurNotes")
                }
            }
        }
        T.ScrollIndicator.vertical: Slim {}
    }

    TopBar {
        id: bar
        title: qsTr("Settings")
        titleShown: Math.max(0, Math.min(1, (flick.gone - 22) / 20))
        raised: flick.gone > 4
        onBack: window.leave()
    }

    AskDialog {
        id: leave
        title: qsTr("Sign Out?")
        words: qsTr("The library stays on this device, and is no longer synced.")
        yes: qsTr("Sign Out")
        danger: true
        onAccepted: App.signOut()
    }
}
