import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// A code that signs another device in to the server in use.
ScrollPage {
    id: page
    objectName: "codePage"
    title: qsTr("Sign In Another Device")
    SignInCode { id: code; objectName: "signInCode"; Component.onCompleted: make() }

    Column {
        width: parent.width
        spacing: 14
        Text {
            width: parent.width
            text: qsTr("Scan this with the other phone or tablet: with its camera, or in OurNotes there, Settings, Scan a Code. For a computer copy the link, and paste it there where a server is added.")
            textFormat: Text.PlainText
            color: Theme.soft
            font.pixelSize: 15
            lineHeight: 1.15
            wrapMode: Text.Wrap
        }
        // (on white, in the dark too: else no camera reads it)
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width, 300)
            height: width
            radius: 18
            color: "white"
            border.width: 1
            border.color: Theme.line
            QrPicture {
                objectName: "qr"
                anchors.fill: parent
                anchors.margins: 6
                visible: code.link !== ""
                text: code.link
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("QR code for signing in")
            }
            Text {
                objectName: "codeState"
                anchors.centerIn: parent
                width: parent.width - 48
                visible: code.link === ""
                text: code.busy ? qsTr("Asking the server…") : code.error !== "" ? code.error : qsTr("This code is too old now.")
                textFormat: Text.PlainText
                horizontalAlignment: Text.AlignHCenter
                color: "#55585f"
                font.pixelSize: 15
                wrapMode: Text.Wrap
            }
        }
        Text {
            objectName: "codeLeft"
            width: parent.width
            text: code.left === "" ? " " : qsTr("Good for one device, for %1").arg(code.left)
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignHCenter
            color: Theme.ink
            font.pixelSize: 15
        }
        PillButton {
            objectName: "copyCode"
            width: parent.width
            kind: "quiet"
            icon_: "copy"
            visible: code.link !== ""
            text: qsTr("Copy Link")
            onClicked: { code.copy(); window.say(qsTr("Copied")) }
        }
        PillButton {
            objectName: "newCode"
            width: parent.width
            visible: code.link === "" && !code.busy
            text: qsTr("New Code")
            onClicked: code.make()
        }
        Text {
            objectName: "codeWarning"
            width: parent.width
            visible: text !== ""
            text: code.warning
            textFormat: Text.PlainText
            color: Theme.danger
            font.pixelSize: 13
            lineHeight: 1.15
            wrapMode: Text.Wrap
        }
        Text {
            width: parent.width
            text: qsTr("Whoever has this code or its link can sign in to %1 as %2 until then, once. The device gets a sign-in of its own, which the server can end by itself.").arg(App.server).arg(App.username)
            textFormat: Text.PlainText
            color: Theme.soft
            font.pixelSize: 13
            lineHeight: 1.15
            wrapMode: Text.Wrap
        }
    }
}
