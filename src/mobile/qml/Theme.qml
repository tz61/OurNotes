pragma Singleton
import QtQuick
import OurNotesMobile

// Colours, sizes and times of the whole app.
QtObject {
    readonly property bool dark: App.appearance === 0 ? Application.styleHints.colorScheme === Qt.Dark : App.appearance === 2

    readonly property color paper: dark ? "#121317" : "#ffffff"     // what is read: the list, a note
    readonly property color ground: dark ? "#121317" : "#f2f3f6"    // behind cards
    readonly property color surface: dark ? "#1e2026" : "#ffffff"   // cards
    readonly property color sheet: dark ? "#1a1c21" : "#f2f3f6"     // comes over the page, with cards on it
    readonly property color raised: dark ? "#282b33" : "#ffffff"    // over all that: menus, tools, cards on a sheet
    readonly property color fill: dark ? "#292c34" : "#e9ebf0"      // fields, chips, what is pressed
    readonly property color ink: dark ? "#eceef3" : "#15171c"
    readonly property color soft: dark ? "#a2a8b5" : "#5f6673"      // second lines
    readonly property color faint: dark ? "#7f8695" : "#868e9d"     // icons that wait
    readonly property color line: dark ? "#1cffffff" : "#17000000"
    readonly property color accent: dark ? "#84a9ff" : "#2b5fdd"
    readonly property color overAccent: dark ? "#0c1b3f" : "#ffffff"
    readonly property color tint: dark ? "#3384a9ff" : "#1c2b5fdd"   // behind what is chosen
    readonly property color danger: dark ? "#ff8080" : "#cf2f3b"
    readonly property color desk: dark ? "#24262c" : "#dfe1e6"       // around a PDF's pages
    readonly property color shade: dark ? "#8c000000" : "#59101420"  // over what waits behind a sheet

    readonly property int pad: 16
    readonly property int bar: 52
    readonly property int touch: 44

    readonly property int large: 30
    readonly property int title: 21
    readonly property int head: 17
    readonly property int body: 16
    readonly property int small: 14
    readonly property int tiny: 12

    readonly property int quick: 130
    readonly property int move: 340
    readonly property var ease: [0.32, 0.72, 0.0, 1.0, 1.0, 1.0]  // (as iOS moves its pages)

    // An item's kind: its icon and its colour
    readonly property var kinds: ({
        journalArticle: ["article", 0], magazineArticle: ["article", 0], newspaperArticle: ["article", 0],
        encyclopediaArticle: ["article", 0], dictionaryEntry: ["article", 0], preprint: ["article", 1],
        manuscript: ["article", 1], book: ["book", 2], bookSection: ["book", 2], thesis: ["cap", 3],
        conferencePaper: ["slides", 4], presentation: ["slides", 4], report: ["chart", 5],
        webpage: ["globe", 6], blogPost: ["globe", 6], forumPost: ["globe", 6], computerProgram: ["code", 7],
        dataset: ["data", 4], patent: ["award", 2], standard: ["award", 2], videoRecording: ["media", 5],
        audioRecording: ["media", 5], podcast: ["media", 5], film: ["media", 5], tvBroadcast: ["media", 5],
        radioBroadcast: ["media", 5], artwork: ["picture", 8], map: ["picture", 4], letter: ["mail", 7],
        email: ["mail", 7], instantMessage: ["mail", 7], interview: ["mail", 7], note: ["note", 9],
        attachment: ["pdf", 10], pdf: ["pdf", 10], link: ["link", 6], file: ["file", 7]
    })
    readonly property var hues: dark
        ? ["#7fb0f5", "#f0a765", "#e2b36a", "#a4a9f5", "#74cf9b", "#c79bf2", "#6cc8e6", "#a7afbd", "#f08fb8", "#e8c65a", "#f58a86"]
        : ["#2f74cf", "#cf7420", "#a8752a", "#5b62c9", "#2c8f58", "#8a4fc7", "#1a86ab", "#5f6b7c", "#c4497f", "#b58a10", "#cf3f3f"]
    function kindIcon(kind) { return (kinds[kind] ?? kinds.file)[0] }
    function kindColor(kind) { return hues[(kinds[kind] ?? kinds.file)[1]] }
}
