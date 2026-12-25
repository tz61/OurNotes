import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// Which voice PDFs are read aloud with: this device's, or for each language one of Google's.
// One that is chosen says a few words.
Sheet {
    id: sheet
    required property Voices voices
    title: qsTr("Read Aloud With")
    list: rows
    onAboutToShow: rows.positionViewAtBeginning()
    onClosed: voices.hush()
    ListView {
        id: rows
        objectName: "voiceRows"
        anchors.fill: parent
        clip: true
        maximumFlickVelocity: 8000
        bottomMargin: window.safeBottom + 12
        property bool wanted: false  // (not before it is seen for the first time)
        Connections { target: sheet; function onAboutToShow() { rows.wanted = true } }
        model: wanted ? [{ code: "device" }, { code: "remark" }].concat(sheet.voices.all) : []
        delegate: Loader {
            id: row
            required property var modelData
            width: rows.width
            sourceComponent: ({ "": head, "device": device, "remark": remark })[modelData.code] ?? voice
            Component {
                id: device
                MenuRow {
                    objectName: "voiceOfDevice"
                    menu: null
                    text: qsTr("This Device's Voice")
                    chosen: !sheet.voices.google
                    onClicked: sheet.voices.chooseDevice()
                }
            }
            Component {
                id: remark
                Text {
                    leftPadding: 18
                    rightPadding: 18
                    topPadding: 8
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: qsTr("Google's voices (WaveNet) are online: the text that is read goes to Google.")
                    color: Theme.soft
                    font.pixelSize: 13
                }
            }
            Component {
                id: head
                Text {
                    leftPadding: 18
                    topPadding: 16
                    bottomPadding: 6
                    text: row.modelData.name
                    textFormat: Text.PlainText
                    color: Theme.soft
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
            }
            Component {
                id: voice
                MenuRow {
                    objectName: "voice-" + row.modelData.code
                    menu: null
                    text: row.modelData.name
                    chosen: sheet.voices.isChosen(row.modelData.language, row.modelData.code, sheet.voices.turn)
                    onClicked: sheet.voices.choose(row.modelData.language, row.modelData.code)
                }
            }
        }
        T.ScrollIndicator.vertical: Slim {}
    }
}
