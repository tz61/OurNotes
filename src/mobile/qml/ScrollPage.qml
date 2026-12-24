import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// A page of cards under a large title, which goes into the bar as they are scrolled.
AppPage {
    id: page
    default property alias inside: column.data
    property alias buttons: bar.buttons
    function toTop() { flick.contentY = -flick.topMargin }
    Flickable {
        id: flick
        objectName: "scroll"
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        anchors.fill: parent
        topMargin: bar.height
        property real above: topMargin  // (it changes as the device is turned: the top stays in sight)
        onTopMarginChanged: { if (contentY <= 2 - above) contentY = -topMargin; above = topMargin }
        contentHeight: column.height + 40 + window.safeBottom
        readonly property real gone: contentY + topMargin
        Column {
            id: column
            x: Math.max(Theme.pad + window.safeLeft, (page.width - width) / 2)
            y: 2
            width: Math.min(page.width - 2 * Theme.pad - window.safeLeft - window.safeRight, 560)
            spacing: 24
            Text {
                width: parent.width
                text: page.title
                textFormat: Text.PlainText
                color: Theme.ink
                font.pixelSize: Theme.large
                font.weight: Font.Bold
                wrapMode: Text.Wrap
            }
        }
        T.ScrollIndicator.vertical: Slim {}
    }
    TopBar {
        id: bar
        title: page.title
        titleShown: Math.max(0, Math.min(1, (flick.gone - 22) / 20))
        raised: flick.gone > 4
        onBack: window.leave()
    }
}
