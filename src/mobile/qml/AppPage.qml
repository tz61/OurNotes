import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// A page of the stack: its ground, the shadow at its side and the shade over it while it
// slides (see Main).
T.Page {
    id: page
    property real dim: 0        // 0..1: under a page that covers it
    property real reach: width  // how far from the left a swipe back may begin: everywhere
    property color ground: Theme.ground
    // How it is opened again after the system ended the app: [its file, its properties] (see
    // Main); null: it is not
    function again() { return null }
    background: Rectangle {
        color: page.ground
        Rectangle {
            visible: page.x > 0
            x: -width
            width: 22
            height: parent.height
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "#00000000" }
                GradientStop { position: 1; color: Theme.dark ? "#66000000" : "#26000000" }
            }
        }
    }
    MouseArea {  // once left it is not touched any more: two quick taps opened two pages
        parent: page
        z: 1001
        anchors.fill: parent
        visible: page.T.StackView.status === T.StackView.Deactivating
    }
    Rectangle {
        parent: page
        z: 1000
        anchors.fill: parent
        visible: page.dim > 0
        color: "black"
        opacity: page.dim * (Theme.dark ? 0.35 : 0.12)
    }
}
