import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// Into which language words are translated.
Sheet {
    id: sheet
    required property Translator translator
    title: qsTr("Translate Into")
    list: names
    onAboutToShow: names.positionViewAtIndex(translator.languages.findIndex(l => l.code === translator.target), ListView.Contain)
    ListView {
        id: names
        anchors.fill: parent
        clip: true
        maximumFlickVelocity: 8000
        bottomMargin: window.safeBottom + 12
        model: sheet.translator.languages
        delegate: MenuRow {
            required property var modelData
            objectName: "language-" + modelData.code
            width: names.width
            menu: sheet
            text: modelData.name
            chosen: modelData.code === sheet.translator.target
            onClicked: sheet.translator.target = modelData.code
        }
        T.ScrollIndicator.vertical: Slim {}
    }
}
