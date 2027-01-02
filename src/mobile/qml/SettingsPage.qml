import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

AppPage {
    id: page
    objectName: "settingsPage"
    function again() { return ["SettingsPage", {}] }

    property bool adding: false  // another server, beside those there are
    function used() { return App.accounts.find(a => a.active) ?? ({ id: "", server: "", username: "" }) }
    // What was in the form goes with it: a password above all
    function done() {
        adding = false
        for (const field of [server, user, password])
            field.clear()
        verify.checked = true
    }
    function goBack() {  // (of the page: out of the form first)
        if (!adding)
            return false
        done()
        return true
    }
    Connections {
        target: App
        function onSignedInTo(server) { page.done() }
    }

    Flickable {
        id: flick
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        anchors.fill: parent
        topMargin: bar.height
        property real above: topMargin  // (it changes as the device is turned: the top stays in sight)
        onTopMarginChanged: { if (contentY <= 2 - above) contentY = -topMargin; above = topMargin }
        contentHeight: column.height + 40 + window.safeBottom
        readonly property real gone: contentY + topMargin
        // The field being written in stays over the keyboard
        function follow() {
            const field = window.activeFocusItem
            if (!page.visible || !(field instanceof TextInput) || window.keyboard <= 0 || (window.popup && window.popup.visible))
                return
            const y = field.mapToItem(contentItem, 0, 0).y, end = height - window.safeBottom - 16
            if (y >= 0 && y <= column.height && y + field.height > contentY + end)
                contentY = y + field.height - end
        }
        Connections {
            target: window
            function onKeyboardChanged() { flick.follow() }
            function onActiveFocusItemChanged() { flick.follow() }
        }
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

            // --- not signed in, or to another server ---
            Column {
                objectName: "signInForm"
                visible: !App.signedIn || page.adding
                width: parent.width
                spacing: 20
                Card {
                    title: qsTr("With a code")
                    remark: qsTr("A device that is signed in shows one: Settings, Sign In Another Device; on a computer, Preferences, Sync.")
                    CardRow {
                        objectName: "scanCode"
                        visible: CodeScanner.there
                        icon_: "scan"
                        text: qsTr("Scan a Code")
                        enabled: !App.signingIn
                        leads: true
                        onClicked: CodeScanner.scan()
                    }
                    CardRow {
                        objectName: "pasteLink"
                        line: CodeScanner.there
                        icon_: "link"
                        text: App.signingIn ? qsTr("Signing In…") : qsTr("Paste a Sign-in Link…")
                        enabled: !App.signingIn
                        leads: true
                        onClicked: pasted.ask(qsTr("Paste the Link"), "", "ournotes://login?…", text => {
                            if (!window.askToSignIn(text.trim()) && App.signInLink(text).error === undefined)
                                window.say(qsTr("This is no sign-in link"))
                        })
                    }
                }
                Card {
                    title: qsTr("With a password")
                    remark: verify.checked ? qsTr("The ournotesd server that your computers sync with. This device keeps a sign-in token, not your password.")
                        : qsTr("The certificate is not checked, for a server with one of its own making: someone on the way to it could pose as the server.")
                    Field {
                        id: server
                        objectName: "server"
                        icon_: "server"
                        inCard: true
                        placeholderText: qsTr("Server, such as example.org:8642")
                        inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                        EnterKey.type: Qt.EnterKeyNext
                        onAccepted: user.forceActiveFocus()
                    }
                    Field {
                        id: user
                        objectName: "user"
                        icon_: "user"
                        inCard: true
                        line: true
                        placeholderText: qsTr("Username")
                        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                        EnterKey.type: Qt.EnterKeyNext
                        onAccepted: password.forceActiveFocus()
                    }
                    Field {
                        id: password
                        objectName: "password"
                        icon_: "lock"
                        inCard: true
                        line: true
                        secret: true
                        placeholderText: qsTr("Password")
                        EnterKey.type: Qt.EnterKeyGo
                        inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                        onAccepted: signIn.clicked()
                    }
                    CardRow {
                        icon_: "shield"
                        line: true
                        text: qsTr("Verify the certificate")
                        onClicked: verify.toggle()
                        Toggle { id: verify; objectName: "verify"; checked: true; Accessible.name: qsTr("Verify the certificate") }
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
                PillButton {
                    objectName: "cancelAdding"
                    visible: page.adding
                    width: parent.width
                    kind: "quiet"
                    text: qsTr("Cancel")
                    onClicked: page.done()
                }
            }

            // --- signed in ---
            Card {
                id: servers
                visible: App.signedIn && !page.adding
                readonly property bool several: App.accounts.length > 1
                title: several ? qsTr("Servers") : qsTr("Server")
                remark: App.goingOver !== "" ? qsTr("Going to %1 once the sync has ended…").arg(App.goingOver)
                    : several ? qsTr("Each has a library of its own on this device. Touch one to see that one's; nothing goes from one server to another.")
                    : ""
                Repeater {
                    model: App.accounts
                    CardRow {
                        id: account
                        required property var modelData
                        required property int index
                        objectName: "account"
                        line: index > 0
                        icon_: "server"
                        iconColor: modelData.active ? Theme.accent : Theme.faint
                        text: modelData.server
                        subtitle: modelData.username
                        Accessible.role: servers.several ? Accessible.RadioButton : Accessible.Button
                        Accessible.checked: modelData.active
                        onClicked: if (!modelData.active) App.useAccount(modelData.id)
                        Loader {
                            sourceComponent: account.modelData.active ? used : other
                            Component {
                                id: used
                                Item { implicitWidth: Theme.touch; implicitHeight: 32; Icon { anchors.centerIn: parent; name: "check"; size: 22; color: Theme.accent } }
                            }
                            Component {
                                id: other
                                IconButton {
                                    objectName: "leaveOther"
                                    name: "leave"
                                    label: qsTr("Sign out of %1").arg(account.modelData.server)
                                    iconSize: 20
                                    color: Theme.faint
                                    onClicked: leave.ask(account.modelData)
                                }
                            }
                        }
                    }
                }
                CardRow {
                    objectName: "signInAnother"
                    line: true
                    icon_: "devices"
                    text: qsTr("Sign In Another Device")
                    subtitle: qsTr("With a code, without the password")
                    leads: true
                    onClicked: window.openTool("CodePage")
                }
                CardRow {
                    objectName: "googleKey"
                    visible: googleKey.known
                    line: true
                    icon_: "key"
                    text: qsTr("Key for Google")
                    subtitle: googleKey.state
                    leads: true
                    onClicked: keyDialog.open()
                    GoogleKey {
                        id: googleKey
                        Component.onCompleted: ask()
                        onGiven: taken => { translating.askAllowance(); if (taken) keyField.clear() }
                    }
                    Connections {
                        target: App
                        function onAccountChanged() { googleKey.ask() }
                    }
                }
                CardRow {
                    objectName: "addServer"
                    line: true
                    icon_: "plus"
                    text: qsTr("Add Server…")
                    onClicked: {
                        page.done()  // (what one signed in with before)
                        page.adding = true
                        flick.contentY = -flick.topMargin
                    }
                }
            }
            Card {
                visible: App.signedIn && !page.adding
                title: qsTr("Sync")
                remark: App.downloadAll ? qsTr("Every PDF of the library is kept on this device.")
                    : qsTr("A PDF comes when it is first opened, and stays on this device.")
                CardRow {
                    objectName: "syncNow"
                    icon_: App.syncFailed ? "cloud-alert" : "sync"
                    iconColor: App.syncFailed ? Theme.danger : Theme.accent
                    text: App.syncing ? qsTr("Syncing…") : App.syncFailed ? qsTr("Try Again") : qsTr("Sync Now")
                    subtitle: App.syncFailed ? App.syncStatus : window.synced
                    enabled: !App.syncing
                    onClicked: App.sync()
                }
                CardRow {
                    line: true
                    icon_: "download"
                    text: qsTr("Download all files")
                    onClicked: App.downloadAll = !App.downloadAll
                    Toggle { Accessible.name: qsTr("Download all files"); checked: App.downloadAll; onToggled: App.downloadAll = checked }
                }
                CardRow {
                    line: true
                    icon_: "leave"
                    iconColor: Theme.danger
                    ink: Theme.danger
                    objectName: "signOut"
                    text: qsTr("Sign Out…")
                    onClicked: leave.ask(page.used())
                }
            }
            Column {
                width: parent.width
                spacing: 8
                Text {
                    text: qsTr("Appearance")
                    color: Theme.soft
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                Segments {
                    objectName: "appearance"
                    width: parent.width
                    implicitHeight: 42
                    model: [qsTr("Automatic"), qsTr("Light"), qsTr("Dark"), qsTr("HUD")]
                    current: App.appearance
                    onChosen: index => App.appearance = index
                }
            }

            Card {
                title: qsTr("Brightness of PDFs")
                remark: qsTr("Of the paper, for every PDF; also in a PDF's menu.")
                component Pages: Item {
                    id: pages
                    property string text
                    property bool dark: false
                    property bool line: false
                    width: parent.width
                    height: 54
                    Rectangle { visible: pages.line; x: 16; width: parent.width - x; height: 1; color: Theme.line }
                    Text {
                        x: 16
                        anchors.verticalCenter: parent.verticalCenter
                        text: pages.text
                        color: Theme.ink
                        font.pixelSize: Theme.body
                    }
                    Brightness {
                        objectName: pages.dark ? "darkBrightness" : "lightBrightness"
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width * 0.66
                        dark: pages.dark
                    }
                }
                Pages { text: qsTr("Light pages") }
                Pages { text: qsTr("Dark pages"); dark: true; line: true }
            }
            Card {
                title: qsTr("Reading")
                remark: qsTr("With a pen only: a finger scrolls with any tool, and a palm on the screen draws nothing. The time you read is kept in your own library, with your computers', and counted as there: a page takes its time without a touch, a PDF read aloud counts throughout, and leaving the app ends it at once.")
                CardRow {
                    icon_: "pen"
                    text: qsTr("Draw with a pen only")
                    onClicked: App.penOnly = !App.penOnly
                    Toggle { Accessible.name: qsTr("Draw with a pen only"); checked: App.penOnly; onToggled: App.penOnly = checked }
                }
                CardRow {
                    objectName: "countReading"
                    line: true
                    icon_: "clock"
                    text: qsTr("Count the time I read")
                    onClicked: App.countsReading = !App.countsReading
                    Toggle { Accessible.name: qsTr("Count the time I read"); checked: App.countsReading; onToggled: App.countsReading = checked }
                }
                Column {
                    visible: App.countsReading
                    width: parent.width
                    topPadding: 4
                    bottomPadding: 14
                    spacing: 10
                    Text {
                        x: 56
                        width: parent.width - x - 14
                        text: qsTr("Without a touch it counts for up to")
                        color: Theme.soft
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                    }
                    Segments {
                        id: minutes
                        objectName: "readingIdle"
                        // (one that was set on a computer has its place among them)
                        readonly property var choices: [1, 2, 3, 5, 10].concat([1, 2, 3, 5, 10].includes(App.readingIdleMinutes) ? [] : [App.readingIdleMinutes]).sort((a, b) => a - b)
                        x: 14
                        width: parent.width - 28
                        model: choices.map(m => qsTr("%1 min").arg(m))
                        current: choices.indexOf(App.readingIdleMinutes)
                        onChosen: index => App.readingIdleMinutes = choices[index]
                    }
                }
            }

            Card {
                title: qsTr("Notes")
                remark: qsTr("A formula on a line of its own has its number at the end of it, (1), (2)… Each can be given one or not as it is written, and all of a note in its menu.")
                CardRow {
                    objectName: "numberFormulas"
                    icon_: "formula"
                    text: qsTr("Number new formulas")
                    onClicked: App.numbersFormulas = !App.numbersFormulas
                    Toggle { Accessible.name: qsTr("Number new formulas"); checked: App.numbersFormulas; onToggled: App.numbersFormulas = checked }
                }
            }

            Card {
                title: qsTr("Reading Aloud")
                Voices {
                    id: aloud
                    onFailed: message => window.say(message)
                }
                CardRow {
                    objectName: "readAloudVoice"
                    icon_: "read-aloud"
                    text: qsTr("Voice")
                    value: aloud.said
                    subtitle: aloud.offered ? "" : qsTr("Once your server has a Google key, Google's voices can be chosen as well.")
                    leads: aloud.offered
                    enabled: aloud.offered
                    onClicked: voiceSheet.open()
                }
                remark: qsTr("How fast PDFs are read aloud (in a PDF's menu), and how loud, on this device. One that was given a speed of its own keeps it.")
                Item {
                    width: parent.width
                    height: paces.height + 28
                    Paces {
                        id: paces
                        objectName: "readAloudSpeeds"
                        x: 14
                        y: 14
                        width: parent.width - 28
                        current: App.readAloudSpeed
                        onChosen: speed => App.readAloudSpeed = speed
                    }
                }
                Volume { objectName: "readAloudVolume"; width: parent.width }
            }
            Card {
                title: qsTr("Translation")
                remark: translating.otherName === "" ? qsTr("Of words chosen in a PDF, by %1.").arg(translating.by)
                    : qsTr("Of words chosen in a PDF, by %1. What is in %2 already is translated into %3.").arg(translating.by).arg(translating.targetName).arg(translating.otherName)
                Translator { id: translating; Component.onCompleted: askAllowance() }
                Connections {
                    target: App
                    function onAccountChanged() { translating.askAllowance() }
                }
                CardRow {
                    objectName: "translateTo"
                    icon_: "translate"
                    text: qsTr("Translate into")
                    value: translating.targetName
                    leads: true
                    onClicked: languages.open()
                }
                PartRow {
                    objectName: "translatedThisMonth"
                    visible: translating.allowance.said !== undefined
                    text: qsTr("This month")
                    value: translating.allowance.said ?? ""
                    part: translating.allowance.part ?? 0
                    subtitle: visible ? qsTr("On all your devices, starts anew on %1").arg(translating.allowance.again) : ""
                }
                PartRow {
                    objectName: "spokenThisMonth"
                    visible: translating.spoken.said !== undefined
                    text: qsTr("Read aloud")
                    value: translating.spoken.said ?? ""
                    part: translating.spoken.part ?? 0
                    subtitle: visible ? qsTr("On all your devices, starts anew on %1").arg(translating.spoken.again) : ""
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

    LanguageSheet { id: languages; objectName: "languages"; translator: translating }
    VoiceSheet { id: voiceSheet; objectName: "voices"; voices: aloud }
    TextDialog { id: pasted; objectName: "pasteSignIn"; yes: qsTr("Go On") }
    // The key itself goes to the server and is not shown again, here or elsewhere
    AskDialog {
        id: keyDialog
        objectName: "keyDialog"
        title: qsTr("Key for Google")
        words: qsTr("A key of Google Cloud with the Cloud Translation API and the Cloud Text-to-Speech API. It is kept on %1, and all devices signed in there use the one given last.").arg(page.used().server)
        only: true
        no: qsTr("Close")
        writes: keyField
        onClosed: { keyField.clear(); keyField.shown = false; googleKey.forgetAnswer() }
        Column {
            width: parent.width
            spacing: 12
            Text {
                objectName: "keyState"
                width: parent.width
                text: googleKey.answer !== "" ? googleKey.answer : googleKey.state
                textFormat: Text.PlainText
                color: Theme.ink
                font.pixelSize: 15
                lineHeight: 1.15
                wrapMode: Text.Wrap
            }
            Field {
                id: keyField
                objectName: "keyField"
                icon_: "key"
                secret: true
                placeholderText: qsTr("Paste a key")
                inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                EnterKey.type: Qt.EnterKeyDone
                onAccepted: giveKey.clicked()
            }
            PillButton {
                id: giveKey
                objectName: "giveKey"
                width: parent.width
                enabled: keyField.text.trim() !== "" && !googleKey.busy
                waits: googleKey.busy
                text: googleKey.busy ? qsTr("Asking Google…") : qsTr("Use This Key")
                onClicked: if (enabled) googleKey.give(keyField.text)
            }
            PillButton {
                objectName: "removeKey"
                visible: googleKey.there
                width: parent.width
                kind: "danger"
                enabled: !googleKey.busy
                text: qsTr("Remove the Key")
                onClicked: removeKey.open()
            }
        }
    }
    AskDialog {
        id: removeKey
        objectName: "askRemoveKey"
        title: qsTr("Remove the Key?")
        words: qsTr("Every device signed in to this server does without from then on. At Google it stays valid until you delete it there.")
        yes: qsTr("Remove")
        danger: true
        onAccepted: googleKey.remove()
    }
    AskDialog {
        id: leave
        objectName: "askLeave"
        property var account: ({ id: "", server: "", active: true })
        readonly property var next: App.accounts.find(a => a.id !== account.id)  // (used in its place)
        function ask(which) { account = which; open() }
        title: App.accounts.length > 1 ? qsTr("Sign Out of %1?").arg(account.server) : qsTr("Sign Out?")
        words: !account.active ? qsTr("Its library stays on this device, and is there again when you sign in to it.")
            : next ? qsTr("Its library stays on this device, and is there again when you sign in to it. You see the one of %1 then.").arg(next.server)
            : qsTr("The library stays on this device, and is no longer synced.")
        yes: qsTr("Sign Out")
        danger: true
        onAccepted: App.signOut(account.id)
    }
}
