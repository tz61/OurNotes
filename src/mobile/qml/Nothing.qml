import QtQuick
import OurNotesMobile

// Said in the place of what there is none of.
Column {
    id: nothing
    property string icon_
    property string text
    width: parent ? parent.width : 0
    topPadding: 60
    spacing: 14
    Icon { anchors.horizontalCenter: parent.horizontalCenter; name: nothing.icon_; size: 44; color: Theme.faint }
    Text {
        width: parent.width
        text: nothing.text
        textFormat: Text.PlainText
        color: Theme.soft
        font.pixelSize: Theme.body
        lineHeight: 1.15
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }
}
