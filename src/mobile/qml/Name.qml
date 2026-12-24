import QtQuick
import OurNotesMobile

// A name that may be long: in one line where it fits, else smaller and in two, and only then
// with dots. (`room`: how wide it may be, where its width follows its words.)
Text {
    id: name
    property real usual: Theme.body
    property real small: Math.round(usual * 0.8)
    property real room: width
    readonly property bool lengthy: full.advanceWidth > room + 0.5
    TextMetrics {
        id: full
        text: name.text
        font.family: name.font.family
        font.weight: name.font.weight
        font.pixelSize: name.usual
    }
    textFormat: Text.PlainText
    color: Theme.ink
    font.pixelSize: lengthy ? small : usual
    wrapMode: lengthy ? Text.Wrap : Text.NoWrap
    maximumLineCount: lengthy ? 2 : 1
    lineHeight: lengthy ? 0.95 : 1
    elide: Text.ElideRight
}
