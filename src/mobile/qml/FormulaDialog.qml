import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// A formula's LaTeX, with what it looks like over it as one types, and the signs a phone's
// keyboard hides.
AskDialog {
    id: dialog
    property var done: null  // (latex, display, numbered)
    property bool display: false
    // On a line of its own it may have a number at the end of it: one that is counted, or one that
    // is written in its LaTeX, \tag{7}
    property bool numbered: false
    readonly property bool written: App.formulaNumber(area.text).tagged
    property bool own: false  // one that is there: it can be removed
    yes: own ? qsTr("Done") : qsTr("Insert")
    ready: area.text.trim() !== "" || own

    function ask(latex, display, own, done) {
        dialog.title = own ? qsTr("Formula") : qsTr("New Formula")
        dialog.own = own
        dialog.display = display
        dialog.done = done
        const number = App.formulaNumber(latex)
        dialog.numbered = own && display ? number.tagged : App.numbersFormulas
        area.text = number.counted ? number.body : latex
        area.focus = true  // (at once with the dialog: the keyboard stays, see AskDialog)
        open()
        area.forceActiveFocus()
        area.cursorPosition = area.length
    }
    onAccepted: {
        if (done)
            done(area.text, dialog.display, dialog.numbered || dialog.written)
    }
    // A sign put in; `back`: how far before its end one goes on typing
    function put(latex, back) {
        Qt.inputMethod.commit()
        const chosen = area.selectedText, at = area.selectionStart
        if (chosen !== "")
            area.remove(area.selectionStart, area.selectionEnd)
        const text = chosen !== "" && back > 0 ? latex.slice(0, latex.length - back) + chosen + latex.slice(latex.length - back) : latex
        area.insert(at, text)
        area.cursorPosition = at + text.length - (chosen === "" ? back : 0)
    }

    // The next line, its = under the one above
    function nextLine() {
        Qt.inputMethod.commit()
        area.deselect()
        const line = App.alignedLine(area.text, area.cursorPosition)
        const at = area.cursorPosition
        area.insert(at, line.text)
        if (line.mark >= 0)
            area.insert(line.mark, "&")
        area.cursorPosition = at + line.text.length + (line.mark >= 0 ? 1 : 0)
        if (!own)
            display = true  // (several lines: hardly in a line of text)
    }

    Column {
        width: parent.width
        spacing: 12
        Rectangle {
            width: parent.width
            height: Math.max(76, Math.min(150, look.implicitHeight + 28))
            radius: 14
            color: Theme.sheet
            clip: true
            Text {
                anchors.centerIn: parent
                visible: area.text.trim() === ""
                text: qsTr("What it looks like")
                color: Theme.faint
                font.pixelSize: Theme.small
            }
            FormulaText {
                id: look
                objectName: "formulaLook"
                x: 12
                y: Math.max(14, (parent.height - implicitHeight) / 2)
                width: parent.width - 24
                height: implicitHeight
                visible: error === ""
                text: area.text.trim() === "" ? "" : "$$" + area.text.trim() + "$$"
                color: Theme.ink
                pixelSize: 20
            }
            Text {
                anchors.fill: parent
                anchors.margins: 12
                visible: look.error !== ""
                text: look.error
                textFormat: Text.PlainText
                color: Theme.soft
                font.pixelSize: 13
                wrapMode: Text.Wrap
                verticalAlignment: Text.AlignVCenter
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                maximumLineCount: 3
            }
        }
        Rectangle {
            width: parent.width
            height: Math.min(120, area.contentHeight + 24)
            radius: 14
            color: "transparent"
            border.width: area.activeFocus ? 2 : 1
            border.color: area.activeFocus ? Theme.accent : Theme.line
            Flickable {
                id: flick
                anchors.fill: parent
                anchors.margins: 2
                clip: true
                contentHeight: area.height
                boundsBehavior: Flickable.StopAtBounds
                TextEdit {
                    id: area
                    Component.onCompleted: App.letScroll(this)
                    objectName: "formulaText"
                    width: flick.width
                    height: Math.max(flick.height, contentHeight + 20)
                    leftPadding: 14
                    rightPadding: 14
                    topPadding: 10
                    bottomPadding: 10
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase | Qt.ImhSensitiveData
                    color: Theme.ink
                    selectionColor: Theme.accent
                    selectedTextColor: Theme.overAccent
                    font.pixelSize: Theme.body
                    font.family: "monospace"
                    onCursorRectangleChanged: {
                        const r = cursorRectangle
                        if (r.y < flick.contentY + 6)
                            flick.contentY = Math.max(0, r.y - 6)
                        else if (r.y + r.height > flick.contentY + flick.height - 6)
                            flick.contentY = r.y + r.height + 6 - flick.height
                    }
                    Accessible.name: qsTr("LaTeX")
                    Text {
                        x: 14
                        y: 10
                        visible: area.length === 0 && area.preeditText === ""
                        text: "E = mc^2"
                        color: Theme.faint
                        font: area.font
                    }
                }
            }
        }
        ListView {
            id: signs
            objectName: "formulaSigns"
            width: parent.width
            height: 40
            orientation: ListView.Horizontal
            spacing: 6
            clip: true
            model: [
                ["\\", "\\", 0], ["\\\\ &=", qsTr("Next line, aligned at ="), -1], ["x²", "^{}", 1], ["x₁", "_{}", 1], ["{ }", "{}", 1], ["a/b", "\\frac{}{}", 3], ["√", "\\sqrt{}", 1],
                // (what is chosen, or what is typed next, in a colour)
                ["●", "\\textcolor{red}{}", 1, "#ff6666"], ["●", "\\textcolor{blue}{}", 1, "#2ea8e5"], ["●", "\\textcolor{green}{}", 1, "#5fb236"],
                ["●", "\\textcolor{orange}{}", 1, "#f19837"], ["●", "\\textcolor{violet}{}", 1, "#a28ae5"],
                ["∑", "\\sum_{}^{}", 4], ["∫", "\\int_{}^{}", 4], ["∂", "\\partial ", 0], ["∇", "\\nabla ", 0], ["α", "\\alpha ", 0],
                ["β", "\\beta ", 0], ["θ", "\\theta ", 0], ["λ", "\\lambda ", 0], ["μ", "\\mu ", 0], ["π", "\\pi ", 0], ["σ", "\\sigma ", 0],
                ["ω", "\\omega ", 0], ["≤", "\\le ", 0], ["≥", "\\ge ", 0], ["≠", "\\ne ", 0], ["≈", "\\approx ", 0], ["·", "\\cdot ", 0],
                ["×", "\\times ", 0], ["→", "\\to ", 0], ["∞", "\\infty ", 0], ["∈", "\\in ", 0], ["𝐱", "\\mathbf{}", 1], ["ℝ", "\\mathbb{R}", 0]
            ]
            delegate: T.AbstractButton {
                id: sign
                required property var modelData
                implicitWidth: Math.max(42, words.implicitWidth + 20)
                implicitHeight: 40
                focusPolicy: Qt.NoFocus
                Accessible.name: modelData[1]
                objectName: modelData[2] < 0 ? "formulaNextLine" : modelData[3] ? "formula" + modelData[3] : ""
                onClicked: modelData[2] < 0 ? dialog.nextLine() : dialog.put(modelData[1], modelData[2])
                background: Rectangle { radius: 11; color: Theme.fill; opacity: sign.down ? 0.6 : 1 }
                contentItem: Item {
                    Text { id: words; anchors.centerIn: parent; text: sign.modelData[0]; textFormat: Text.PlainText; color: sign.modelData[3] ?? Theme.ink; font.pixelSize: 17 }
                }
            }
        }
        Segments {
            objectName: "formulaKind"
            width: parent.width
            model: [qsTr("In the Line"), qsTr("On a Line of Its Own")]
            current: dialog.display ? 1 : 0
            onChosen: index => dialog.display = index === 1
        }
        T.AbstractButton {
            id: number
            objectName: "formulaNumber"
            visible: dialog.display
            width: parent.width
            implicitHeight: 40
            focusPolicy: Qt.NoFocus
            Accessible.name: qsTr("Number")
            readonly property bool on: dialog.numbered || dialog.written
            function turn() {
                if (dialog.written)
                    area.text = App.formulaNumber(area.text).body
                dialog.numbered = !on
            }
            onClicked: turn()
            contentItem: Item {
                Text {
                    x: 4
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Number at the End of the Line")
                    color: Theme.ink
                    font.pixelSize: Theme.body
                }
                Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; focusPolicy: Qt.NoFocus; checked: number.on; onToggled: { number.turn(); checked = Qt.binding(() => number.on) } }
            }
        }
        PillButton {
            objectName: "formulaRemove"
            focusPolicy: Qt.TabFocus
            visible: dialog.own
            width: parent.width
            kind: "danger"
            icon_: "trash"
            text: qsTr("Remove the Formula")
            onClicked: {
                if (dialog.answered)
                    return
                dialog.answered = true
                if (dialog.done)
                    dialog.done("", false, false)
                dialog.leave()
            }
        }
    }
}
