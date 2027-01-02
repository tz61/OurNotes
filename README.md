# OurNotes

OurNotes is an open-source reference manager in the spirit of Zotero: collect papers,
read and annotate PDFs, write notes, cite, and keep everything in sync — through
**your own server** (`ournotesd`) or **a plain folder** (USB drive, NAS, network share).

It is written in C++17 with Qt 6 and MuPDF, and targets Linux, macOS and
Windows, with an app for Android, iPhone and iPad to read, annotate, write notes and sync.

<!-- drawn by the test "docs: the README's screenshot" in tests/gui/test_gui.cpp, from a
     made-up library of well-known papers -->
![OurNotes: the library, with a paper's note and its formula beside the list](docs/images/screenshot.png)

## Features

- **Library** — personal and group libraries, nested collections, tags with colours,
  related items, duplicate detection and merging, trash. All 37 Zotero item types and
  their fields; data is stored in Zotero's API JSON shape. Items dragged onto another
  library or one of its collections are copied there, with their notes, attachments
  (and files) and annotations.
- **Zotero import** — copies everything from a Zotero data directory: libraries
  (including groups), collections, items, creators, tags, relations, notes (with embedded
  images), attachments and their files, annotations (highlights, underlines, notes,
  images, ink), tag colours, reading positions and CSL styles. Zotero's files are only
  read. Re-running the import picks up items changed in Zotero since.
- **PDF reader** — continuous scrolling, zoom/fit, thumbnails, outline, links, find. Links
  in the PDF are shown in a quiet blue when they have no colour of their own (View → Highlight
  Links in PDFs, the page's context menu or Preferences turn that off). A citation such as
  [12] that the PDF does not link is a link all the same, to that entry of its numbered
  references. One that the mouse rests on shows where it leads, small (a
  reference: its column, from it on); with the mouse in that preview, the wheel scrolls it
  (Shift: across, on into the next pages), Ctrl+wheel zooms it and a drag moves it, until
  the mouse leaves it. Followed, Ctrl+Left (or the mouse's back button) goes back to where
  it was followed from and Ctrl+Right forward again, as in a browser. Text selected across
  two pages is highlighted or underlined on both as one annotation, as Zotero keeps it
  (across more pages: one for each two).
  Annotation tools: highlight, underline, sticky note, text box, area (image), ink,
  eraser and picture, eight colours, comments, move/resize. Draw is freehand, a straight line or an
  arrow: the arrow on the Draw button chooses (on a phone: a second tap on Draw). Underlines, areas and drawings are thin,
  medium or thick: the button beside the colour says how the next are drawn, *Line Width* in the menu
  of one changes it (on a phone: a second tap on the pen or the underline tool, and below the colours of
  the one that is chosen); exported PDFs have them as thick. Lines and arrows are kept as ink, so they
  stay in exported PDFs and in Zotero. A click on an annotation selects it (Delete
  deletes it); a comment shows over the page while the mouse rests on its annotation and is
  edited right there after a click on the annotation selected (or on its badge), with `$…$`
  formulas as in notes. An area is selected and moved by its line, and resized by the handles on
  it; the text, links and highlights inside it are selected and clicked as without it. An underline
  is clicked at its line as well, and the words over it are selected as any others. A text box shows its `$…$` and `$$…$$` as formulas too (their source
  while it is edited, and in exported PDFs). New text is as large as the page's, or as the text
  box put into the PDF or changed last; a corner dragged makes the box larger or smaller with
  its text (an edge: only its lines longer or shorter), and so does *Text Size* in its menu.
  The picture tool (9) puts a picture on the page: with it, a
  click offers the one on the clipboard (from Snipaste or any other screenshot tool, a
  browser, an image file copied, or its path) and one from a file, and Ctrl+V pastes at the
  mouse; it is then moved, and resized in its proportions, like an area. Pictures are synced
  as attachments under the PDF and are in exported PDFs; OurNotes before 0.3.0 shows a frame
  in their place. Annotations are stored like Zotero's
  (PDF user-space coordinates) and imported Zotero annotations line up exactly.
  Annotations already inside a PDF are shown read-only; *File → Export PDF with
  Annotations* writes yours into a copy of the file. Each document reopens where it was
  left (page, zoom and scroll position, kept in `storage/<KEY>/.zotero-reader-state`
  like Zotero), and the open tabs and the library's selection come back after a
  restart; restored tabs load when first shown. Beside the PDF the paper's Info (authors,
  year and the other fields, tags, related items) and its notes, the top note open;
  Info or Notes, whichever was chosen last, there and in the library alike. Shift+wheel
  scrolls sideways. On the page, keys 1–9 pick the tools (Highlight and Underline have the
  text cursor and mark as the mouse goes, in the colour chosen; a double click marks a
  word), Q, W and E your three colours (yellow, red and green to begin with; the
  gear beside the colour button changes them, for every PDF), F fits the width (twice: the
  page), H goes back to the library, `[` and `]` show or hide the left and right panels
  (in every PDF, and for the next start too), I and N open Info and Notes, and L turns the pages dark or back to the PDF's own
  colours (in a light theme too), T translates the selection, R reads aloud; Ctrl+Shift+T reopens a closed tab. `=`
  puts the tabs in one row (the library, the last ones and the one in front, the others in
  the list of the `⋯` button), and all of them back; anywhere but in
  a field or the library's list of items, where it expands all like `+`. Back in the library
  from a tab, the item it shows is selected, in the first of its collections if the list
  there does not have it. The status bar names the article in front: its first author, date
  and address, which a click opens. A slider in the
  toolbar sets the page colour for all PDFs: white to gray, or black to gray for dark
  pages; only the paper, not the text or the pictures on it. See [Key bindings](#key-bindings).
- **Signing in on another device** — a device that is signed in to your server shows a QR code
  (*Preferences → Sync → Sign In Another Device*) for a phone's camera, or a link for another
  computer; each device gets a sign-in of its own, which can be ended by itself.
- **Translation** — text selected in a PDF, or a highlight's text, is translated by Google
  Translate (T, the Translate button over the selection, or its menu) and shown under it: a
  word with how it is said and its meanings by part of speech. The language to translate into
  is chosen there and kept (text already in it is put into English); in Preferences the
  selection can be translated as soon as it is made. What is translated is sent to Google. With
  a [key for Google](docs/server.md#a-key-for-google) on your server, given once from any device,
  all your devices use Google's Cloud Translation.
- **Reading aloud** — R in a PDF, the loudspeaker in the toolbar or *Read Aloud from Here* in the
  page's menu: the text is read from there on, sentence by sentence and page after page, and
  the word that is said is marked, its page kept in sight; where its column is wider or
  higher than the window, the word stays in the middle and the page glides under it. A click on another word goes on
  from that one; Space pauses, Esc ends it (with another tool than the first in hand, or a
  translation open, Esc goes back to the first tool and closes the translation, and the next
  Esc ends the reading). A bar over the page goes back and on by sentences
  and sets the speed, from half to three times as fast, for all PDFs or for this one, and the
  volume, so that it is heard over music: kept on each device by itself, and with Google's voices
  (on Android with all) up to three times as loud as the voice is. Page
  numbers, running heads, citations, tables and long formulas are left out. The voices are the
  system's own, or, with a [key for Google](docs/server.md#a-key-for-google) on your server,
  Google's WaveNet voices, which sound much better: chosen for each language in Preferences,
  with a few words to hear each by. With these the text that is read goes to Google; with the
  system's OurNotes sends nothing anywhere. macOS and Windows have voices (better ones can be
  added in their settings), Linux needs Speech Dispatcher, which most desktops bring along
  (`sudo apt install speech-dispatcher speech-dispatcher-espeak-ng`).
- **Updates** — at each start OurNotes asks GitHub for the latest release, and says so if there
  is a newer one, with its download page. "Don't Remind Me Again" there, or Preferences, turns
  this off; Help → Check for Updates… looks at any time. Nothing is installed by itself.
- **Reading time** — counted while OurNotes is in front with a PDF or a note shown. A page is read
  without touching anything, so up to 3 minutes without input count as well (set in Preferences or
  a phone's settings, for all your devices at once), and a PDF read aloud counts throughout. Another
  window or program in front, or OurNotes minimized, ends it at once, and time in the library is not
  counted: the same on computers, phones and tablets. Today's total
  is at the right of the status bar, dimmed while not counting. *Tools → Reading Time* (or
  a click on it) shows the last two weeks as bars and, for the day picked, what the time went
  to: each paper (with its notes) and note, how long, and in which hours, each in its colour;
  then the day's sessions, and what was read most in 30 days (a double-click opens it). The
  sessions are kept in your own library, never a group's, and synced with it, so those of every
  computer, phone and tablet add up, and each shows them all ([format](docs/sync-protocol.md#reading-time)).
- **Continue Reading** — over the list of the whole library, the PDFs and the notes filed under no
  item that were read last, on this computer or another device: a click opens one where it was
  left. Its heading folds it away. On a phone it is on the library's first page.
- **Notes** — rich-text notes (headings, lists, quotes, code, tables, links, colours, pictures)
  saved as Zotero-compatible note HTML; add selected text or annotations to a note. A note is
  a page: its lines no longer than is easy to read, in the middle of a wide window, with its
  contents beside it when it has three headings or more (the button in the bar hides them).
  The bar has a button for each thing and wraps in a narrow pane; the table button takes the
  number of rows and columns from the squares the mouse goes over. Code, inline or as a
  block (Ctrl+E), stands on a grey ground, a quote beside a line. A comma or full stop after a formula stays on
  its line, and a table's columns are divided so that words are not broken while there is room. A
  change made elsewhere to an open note (a sync, `ournotes-cli`, a chat) is shown at once,
  and Ctrl+Z takes it back while the note stays open. Text pasted from a web page, a chat
  or another program takes the note's own font, size and colours; bold, italic, links,
  code, headings, formulas and colours that mark something are kept. Every line is as high as
  one with Chinese in it, so that notes in both languages are evenly spaced.
  References: *Copy Reference* on text selected in a PDF (its context menu, or the button
  over the selection) or on an annotation, pasted into a note, is the text in quotes and
  (Smith, 2020, p. 3), a link back to that place; *Add to Note* and *Add Note from
  Annotations* make the same. *Copy Link* in the library's context menu links to items and
  notes, *Copy Reference* and *Copy Link* in a tab's menu to the PDF or note in it (*Copy
  Bibliography* there: its entry in the style chosen), and the Link button and pasting take such links too. A click on one in a note
  opens it: a note in its tab, the PDF at the page with the passage marked for a moment,
  the annotation, or the item in the library. The links (`ournotes://item/…`) name the
  library by an ID that is the same on every computer it syncs to; `ournotes-cli link`
  makes them for agents.
  LaTeX math: type `$…$`, or `$$` to start a formula (on an empty line: a display
  formula) and type its LaTeX in place with a live preview (lines aligned at their `&=` need no
  environment around them: Ctrl+Enter begins the next one); Ctrl+M / Ctrl+Shift+M do the
  same. Click a formula to edit it in the note; leaving it (arrow keys, Enter, Esc, the
  closing `$`) renders it again. A `$` typed after `$$…` or `$…` in the line closes the
  formula; pasting into a formula just opened makes it at once; one left empty keeps its
  `$` signs, and putting the cursor between them opens it again. Rendered with MicroTeX in the text colour (or a colour
  set in Preferences) and stored like Zotero's math. Dragging over a formula selects what is
  passed of it, from either side, as LaTeX is made of it (a term, a numerator, some of its
  lines), also on from words or from another formula: copied it is that part (`$…$`), Delete
  takes it out, typing or Enter opens the source with it selected. The colour button colours it
  (`\textcolor{red}{…}`, shown in the red that words have here), or what is selected in the source. Colours are written as in LaTeX:
  `\textcolor`, `\color`, `\colorbox`, names (`teal`, `ForestGreen`, `red!50!blue`), `[HTML]{FF8800}`;
  one that could not be read on the note's background is shown lighter or darker.
  Display formulas can have a number at the end of their line, (1), (2)…: one by one (*Number* in
  a formula's context menu, the switch in the phone's formula dialog), all of a note's (*Number All
  Formulas on Lines of Their Own* and *Remove the Numbers* in the formula button's menu, or the note's on a
  phone; a `$…$` that is a paragraph by itself becomes `$$…$$` with it), or each new one (*Number New Formulas* there). They are counted down the note, and again
  whenever a formula is put in, moved or taken out, in the same step to undo. One written by
  hand, `\tag{7}` or `\tag{3.1}`, stays as it is. The number is in the formula's LaTeX, `\tag{1{}}`
  (the empty `{}` marks it as counted), so Zotero shows it as well.
  *Refer to a Formula* (in the same menus; a phone's link button) puts its number into the text as a link that
  says whatever number the formula has by then, and (?) once it is gone; *Copy Reference* in a formula's menu does the same
  for another note, and *Link to a Heading* leads to a heading. A click goes there and Ctrl+Left back (Back
  on a phone). A `$…$` written on a line by itself becomes `$$…$$` as the line is left (Ctrl+Z: as typed). Pictures pasted or dropped in are shown small: into text, on a line of
  their own; into a line of pictures, where the cursor is (a click beside them, between
  them or on a picture's left or right edge puts it there), or right after the one picked.
  A click on a picture picks it (an outline, no text cursor beside it), with buttons to
  make it small, medium, large, as wide as the note or as large as it is, to add a caption
  under it, to align it, to put it beside the pictures above (or drag it there) or back on
  a line of its own, and to open or delete it; its corners drag it larger or smaller.
  Pictures on one line are a row, all as high: resizing one resizes the row, which is
  never wider than the note; text typed beside them goes on a line of its own, and Enter
  between two breaks the row. Selecting a paper shows its
  notes in a tab next to Info; a note filed under no item opens in a tab of its own
  (double-click or Enter), the note alone, as a PDF opens. Markdown typed or pasted becomes formatting (`# `, `- `,
  `1. `, `> `, `**bold**`, `*italic*`, `` `code` ``, `[text](url)`; Ctrl+Z gives back the
  markup). A table is typed as in Markdown: a row of cells between `|`s, a `|---|---|`
  row under it, then Enter; Tab and Enter go from cell to cell (and add rows), the
  context menu adds and deletes rows and columns, and Markdown tables pasted in are
  tables too. Delete and Backspace stop at the edges of a cell and of a table; an empty line
  beside a table goes with either. Backspace at the start of a heading shows its `## ` to change the level;
  leaving the line makes it a heading again. Ctrl+F in a note finds in it, in a bar at
  the bottom of the note (with the same history, Tab and Aa as the search; Esc closes it). A note is made larger or
  smaller with − / + or Ctrl+wheel, and opens at that size the next time on this computer; a
  click on the percentage (Ctrl+0) gives it the size set in Preferences again. It opens where it
  was left, on this computer or another device: at the same paragraph, however wide the lines are
  there and also when something was written in above it ([format](docs/sync-protocol.md#reading-place)).
- **Adding items** — by DOI, ISBN, arXiv ID or PMID (arXiv PDFs are downloaded), by
  dropping PDFs (metadata is found from the identifiers or title in the file, with a
  progress window), or by importing BibTeX / RIS / CSL JSON. PDF text is read locally;
  only the identifier or title is sent to the public Crossref, arXiv, Open Library, Library of Congress or
  PubMed APIs (no account or API key needed).
- **Browser extension** — the OurNotes Connector (`browser/chrome`, for Chrome and other
  Chromium browsers) saves the page you are reading to OurNotes with Alt+Shift+O or its
  button: the item from the page's citation tags (or JSON-LD, Dublin Core, Open Graph)
  and its PDF, as the browser fetched it, into the collection selected in OurNotes or
  another one picked in its popup, with tags. Nothing is saved until *Done*: Cancel or
  clicking elsewhere saves nothing. See [docs/browser-connector.md](docs/browser-connector.md).
- **Citing** — export BibTeX, RIS, CSL JSON; bibliographies and in-text citations in
  APA, Chicago (author-date), IEEE, MLA, Harvard, Nature and Vancouver.
- **Search** — title/creator/year, all fields and tags, or everything including the
  full text of PDFs (indexed in the background with SQLite FTS5). The search field, and
  a PDF's find, keep a history as a shell does (the last 1000 searches, on this
  computer): Up and Down go through earlier searches, Tab completes from them (again, or
  in an empty field: a list, five at a time, PgUp/PgDn for more, Ctrl+Backspace to forget
  one), Esc clears the
  search and the selection (in a PDF: the word and its hits). Shift+Enter finds
  backwards; the Aa button (Alt+C) matches case. Esc in any other field gives the keys
  back to the page or the item list (there, Esc again selects nothing; I and N open Info
  and Notes, as on a PDF's page).
- **Sync** — two-way, per object, with attachment files; last writer wins and the losing
  version is kept in *Tools → Sync Conflicts*. *Tools → Sync History* lists what the last
  syncs brought in and sent out, and which of it `ournotes-cli` (an agent, a script) made
  or synced. Library names are synced, and deleting an (empty)
  library deletes it everywhere. Works with a `ournotesd` server (HTTP/HTTPS, multiple
  users, shared libraries) or with a folder.
- **Command line** — `ournotes-cli` does what the app does with a library: items, their
  fields and authors, notes, attachments, annotations on PDFs, collections, tags, the
  trash, import/export and citing, indexing, syncing and the preferences; also on headless
  machines. `ournotes-cli mcp` lets a chat with Claude search and read the library (and,
  if allowed, change it).

## Building

Requirements: a C++17 compiler, CMake ≥ 3.21, Qt ≥ 6.5 (Widgets, Svg), OpenSSL ≥ 3
(for HTTPS). MuPDF is built from source automatically on Linux and macOS; SQLite is
downloaded at configure time. nlohmann/json, cpp-httplib and doctest are vendored.

### Linux

```sh
sudo apt install build-essential cmake libssl-dev libgl1-mesa-dev   # Debian/Ubuntu
# Qt 6 from your distribution (qt6-base-dev libqt6svg6-dev) or the Qt installer, e.g.
#   pip install aqtinstall && aqt install-qt linux desktop 6.8.3 linux_gcc_64 -O ~/Qt
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=~/Qt/6.8.3/gcc_64
cmake --build build -j
ctest --test-dir build          # set OURNOTES_NO_NETWORK=1 to skip online lookups
./build/src/gui/ournotes
sudo cmake --install build      # installs ournotes, ournotes-cli, ournotesd, .desktop file
```

### Installing on Linux (per user)

```sh
scripts/install-linux.sh                # build + install, menu entry and desktop launcher
scripts/install-linux.sh --uninstall    # remove it again (your library is kept)
```

The script builds a release copy, installs it with its own Qt runtime in
`~/.local/opt/ournotes`, links `ournotes`, `ournotes-cli` and `ournotesd` into `~/.local/bin`,
and adds the icon, an application-menu entry and a launcher on the desktop. Options:
`--qt DIR`, `--prefix DIR`, `--no-desktop-shortcut`, `--no-build`.

### macOS

```sh
brew install cmake openssl@3 qt
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
      -DOPENSSL_ROOT_DIR="$(brew --prefix openssl@3)" -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build build -j
open build/src/gui/ournotes.app
```

`scripts/build-dmg.sh` builds a self-contained `OurNotes.app` (with Qt, OpenSSL, and
`ournotes-cli` and `ournotesd` in `OurNotes.app/Contents/MacOS`) and packs it into
`dist/OurNotes-<version>-macos-<arch>.dmg`. Options: `--qt DIR`, `--no-build`; it signs
ad hoc unless `CODESIGN_IDENTITY` (and `NOTARY_PROFILE` for notarization) is set.

### Windows (Visual Studio 2022)

```powershell
vcpkg install openssl                  # MuPDF is downloaded and built with MSBuild
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake ^
      -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/msvc2022_64
cmake --build build --config Release
build\src\gui\Release\ournotes.exe    # with Qt's bin directory on PATH
```

Without vcpkg, OpenSSL 3 from elsewhere (the Shining Light installer, a Miniconda's
`Library` directory) works with `-DOPENSSL_ROOT_DIR=<dir>`. Its `libssl-3-x64.dll` and
`libcrypto-3-x64.dll` are copied next to the programs when they are built, and installed
with them.

Other build options: `-DMUPDF_ROOT=<prefix>` uses an existing MuPDF build;
`-DOURNOTES_BUILD_GUI=OFF -DOURNOTES_BUILD_CLI=OFF` builds only the sync server (no Qt, no
MuPDF); `-DOURNOTES_WITH_OPENSSL=OFF` builds without HTTPS.

### Android and iOS

The app for phones and tablets (`src/mobile`) needs Qt 6.9 or later; it is developed with
6.11.3. Both scripts first build MuPDF and OpenSSL for the device (`scripts/mobile-deps.sh`).

```sh
# Android: the SDK with NDK 27, a JDK 17 or later, Qt for Android and for this computer
scripts/build-android.sh                # dist/OurNotes-<version>-android-arm64.apk
# iOS, on a Mac with Xcode: Qt for iOS and for macOS
scripts/build-ios.sh                    # dist/OurNotes-<version>-ios-unsigned.ipa
DEVELOPMENT_TEAM=<team id> scripts/build-ios.sh xcode   # an Xcode project, to run it on your own device
```

Android updates an installed app only from a package signed with the same key.
`scripts/android-keystore.sh` makes one for releases and puts it into the repository's
GitHub secrets; without it packages are signed with a debug key. With
`-DOURNOTES_BUILD_MOBILE=ON` the app is also built for the computer itself, with its tests.

### Packages and releases

| System | Script | Creates |
|---|---|---|
| macOS | `scripts/build-dmg.sh` | `dist/OurNotes-<version>-macos-<arch>.dmg` |
| Linux | `scripts/package-linux.sh` | `dist/OurNotes-<version>-<arch>.AppImage` and `dist/ournotes-<version>-linux-<arch>.tar.gz` |
| Windows | `scripts\package-windows.ps1` | `dist\OurNotes-<version>-windows-x64.zip` |
| Android | `scripts/build-android.sh` | `dist/OurNotes-<version>-android-arm64.apk` |
| iPhone, iPad | `scripts/build-ios.sh` | `dist/OurNotes-<version>-ios-unsigned.ipa` |

Each bundles the Qt runtime. Pushing a tag `v<version>` (the version in `CMakeLists.txt`;
`v<version>-rc1` and the like make a pre-release) runs `.github/workflows/release.yml`,
which builds all of them on GitHub (macOS for Apple silicon and Intel) and publishes them
as a release. Running that workflow by hand builds the packages without publishing them.
The Windows zip is also built by every CI run (`.github/workflows/ci.yml`) and kept for two
weeks under the run's *Artifacts*.

> Status: developed and tested on Linux (Ubuntu 22.04, GCC 11, Qt 6.11) and macOS 26
> (Apple silicon, Homebrew Qt 6.12). On Windows 11 (Visual Studio 2022, Qt 6.5.3) it
> builds and its tests pass; the application itself has seen little use there yet.

## Key bindings

![OurNotes key bindings](docs/images/keybindings.svg)

The reader's keys (1–9, Q, W, E, F, H and the others) and = work while the page has the keyboard; typed into a comment,
a note or a field they are just text. *Help → Keyboard Shortcuts* (F1) shows them in OurNotes.
`scripts/keybindings-figure.py` draws the figure.

## Getting started

On first start OurNotes offers to import an existing Zotero library (it looks for
`~/Zotero` or the data directory configured in Zotero). You can also import later with
*File → Import from Zotero…* or:

```sh
ournotes-cli import-zotero ~/Zotero
```

The interface is scaled to 150% by default (100% on macOS); change it in *Preferences → General →
Interface scale* (100–300%, applied on restart). A `QT_SCALE_FACTOR` set in the
environment takes precedence. *Colours* follow the system's light or dark theme by
default, or can be set to Light, Dark or HUD (near black, with mint; applied immediately). They
and the look of the controls are the same on Linux, macOS and Windows, and the phone app's. In dark mode PDF pages
are shown dark too (light text on dark paper, colours keep their hue); switch to the
PDF's own colours with L on the page, the moon button in the reader toolbar or in
Preferences, and to dark pages in a light theme the same way.

Data lives in `~/OurNotes` (database `ournotes.sqlite`, files in `storage/<KEY>/`), like
Zotero's data directory; change it in *Preferences → General* or with
`OURNOTES_DATA_DIR`. Settings and sync tokens are in `~/.config/ournotes/config.json`
(macOS: `~/Library/Application Support/OurNotes`, Windows: `%APPDATA%\OurNotes`).

OurNotes was called freePen before. On its first start it takes over freePen's settings
(copied from `~/.config/freepen`) and moves the library from `~/freePen` to `~/OurNotes`;
a data directory chosen in the settings stays where it is. An `ournotesd` server finds the
data of a server set up as `freepend`.

## Sync

**With a server.** On any machine you control:

```sh
ournotesd useradd alice                     # prompts for a password
ournotesd serve --port 8642                 # add --cert/--key for HTTPS, or use a reverse proxy
```

Then in OurNotes: *Preferences → Sync → Add Server…*, enter the URL, user name and
password (only a sign-in token is stored). Libraries can be shared between accounts with
`ournotesd share <library-uid> bob --role write`. See [docs/server.md](docs/server.md) for
TLS, systemd and backups, and [docs/sync-protocol.md](docs/sync-protocol.md) for the API.

**With a folder.** *Preferences → Sync → Add Folder…* and pick a directory on a USB drive
or network share. Every computer that syncs with the same folder gets the same libraries.
Use it from one computer at a time (it is not meant for live sharing by Dropbox-style
tools, which can corrupt databases).

*Tools → Storage and Sync Status* shows what OurNotes takes on this computer's disk (the
database, the full-text index, each library's files) and the room left, and how the sync
target is doing: its version and sync API, its disk, and what it holds of each library.

Sync runs automatically after edits, as soon as another computer has sent its changes (a
server tells at once, from 0.1.10 on; a folder is looked at every few seconds), and every 15
minutes (configurable), or with the sync button. Attachment files are transferred during sync
or, optionally, when first opened.

## Phones and tablets

The app for Android (9 or later) and for iPhone and iPad (iOS 17 or later) syncs with an
`ournotesd` server: *Sign In…*, then the server, user name and password you use on your
computers (for a server with a certificate of its own making, turn off *Verify the server's
certificate*). A PDF is downloaded when it is first opened and stays on the device, unless
*Download all files* is on.

![OurNotes on a phone: the library, a paper with its highlights, its page and a note](docs/images/phone.png)

- The library: collections, tags, search, sorting, when each item was added, what was read last
  with how far, light, dark or in the *HUD* theme. A search looks in titles, in every
  field, or also in the text of the PDFs, and shows the words it found in an
  abstract, a note, a highlight or the text of a PDF, and a tap on them opens them there. A tap
  opens an item's PDF, or a web page in the browser; ⓘ shows its details. A swipe to the right
  goes back, from the edge as from the middle of a page.
- An item held, or swiped to the left, is moved to another collection or to the trash; swiped all
  the way, it goes to the trash at once. Both can be undone. *Trash* and *Duplicate Items* are in
  the panel with the collections; from the trash an item is restored or deleted for good.
- Left for another app, it is where it was when it is opened again, also if the system ended it meanwhile.
- New papers: *+* takes a DOI, an arXiv ID or address, an ISBN or a PDF, as does *Share → OurNotes* from a
  browser or a file manager. An item's title, authors and other fields, its tags and its
  collections are changed on its page.
- Notes, written there too: headings, lists, quotes, pictures, links and formulas, which are
  drawn as they are typed (`$…$`), saved as the desktop saves them (with its tables and code).
  Markdown pasted in becomes what it stands for. Each opens where it was left, on the computer as
  well. A button at the top of a note shows its contents,
  *Find in Note* is in its menu, two taps on a word begin to write there, and a table or code wider than the
  screen is moved sideways by a finger while the text around it stays.
- PDFs: scroll, pinch to zoom, find (with which place it is of how many), contents, all pages at a glance, links, dark pages, the
  paper as bright as you like it, a selected sentence translated (by Google with the key your server has, if you give it one, or by the
  device itself on iOS 18 and later; into which language is in *Settings*). A held word is selected, and more as the finger goes on. Two taps make the column under them as wide as the screen, and
  *Fit to Text* leaves out the margins of every page. *Read Aloud* in the menu reads on from what is seen, or from the word
  that is touched, with the device's own voice or one of Google's, also with the screen locked or another app in front, and beside music that plays already. The buttons go away as one reads, and a tap on the page shows them.
  Each opens at the page it was left at, on the computer as well,
  and the time read counts together with the computer's. *Share…* sends a PDF with its
  annotations in it.
- *Tools*, as on the computer: the syncs so far and their conflicts, storage and the server's
  status, reading time, duplicate items to merge, the index of the PDFs' text.
- Sign in by scanning the code another device shows (*Settings → Scan a Code*, or the phone's own
  camera), or show one for the next device.
- Several servers can be signed in to, each with a library of its own on the device: touch one in
  *Settings* to go to its library. Nothing goes from one server to another.
- Annotations: highlight, underline, drawing, eraser, text boxes with `$…$` formulas (A− and A+
  make one smaller and larger), notes and pictures, in the same colours, with undo. Held, a word is selected, to copy or mark.
  With *Draw with a pen only*, a finger scrolls whatever the tool.
- With a keyboard: space and the arrows go through a PDF, Ctrl/⌘ with F, +, −, 0 and Z find,
  zoom and undo; B, I and U with it make words of a note bold, italic and underlined.

Folder targets are for computers only.

## Command line

```text
ournotes-cli info | libraries | collections | items [--search TEXT]
ournotes-cli items --collection "FA26/CS8803" --json      ournotes-cli show KEY --json
ournotes-cli text KEY      ournotes-cli set KEY title="New title"      ournotes-cli tag KEY --add exam
ournotes-cli add-note KEY - < summary.md                  ournotes-cli file KEY --collection "FA26"
ournotes-cli add paper.pdf 10.1038/nature14539 arXiv:2301.08243
ournotes-cli import refs.bib            ournotes-cli export --format ris -o out.ris
ournotes-cli cite KEY... --style ieee   ournotes-cli index
ournotes-cli new-item book title="Deep Learning"          ournotes-cli creators KEY "Goodfellow, Ian"
ournotes-cli attach KEY slides.pdf      ournotes-cli merge KEY KEY      ournotes-cli rename-tag todo later
ournotes-cli annotate KEY --quote "Theorem 2" --comment "check"       ournotes-cli export-pdf KEY -o a.pdf
ournotes-cli render INK_KEY -o doodle.png          ournotes-cli add-image NOTE figure.png
ournotes-cli find "GPU-hours"                       # which PDFs say it, on which pages
ournotes-cli outline KEY                            # a paper's sections, figures and tables
ournotes-cli link KEY --page 3 --markdown           # [(Smith, 2020, p. 3)](ournotes://...), for a note
ournotes-cli add-server https://host:8642 --user alice    ournotes-cli sync
ournotes-cli login-code                             # a QR code that signs one more device in
ournotes-cli help                      # every command
```

**AI agents** (Claude Code, Codex, ...) can work on a library through `ournotes-cli`:
summarise the papers in a collection into notes, rename titles, tag and file items.
[docs/agents.md](docs/agents.md) tells them how (also `ournotes-cli guide`); point an agent
at it. Changes go out with the app's next sync, and an open app shows them within seconds;
*Tools → Sync History* tells them apart from the user's own.

**A chat with Claude** (the desktop app, or another MCP client) can use the library too:
`ournotes-cli mcp` is a local MCP server that searches items, reads PDFs and notes, shows
your highlights, cites and exports, and with `--write` writes notes, tags, files and
marks passages. Beside your own `ournotesd` server, `ournotes-cli mcp --http` does the same for
Claude, ChatGPT and Gemini on the web and the phone. [docs/mcp.md](docs/mcp.md) shows how to add either.

## Architecture

```
src/core     Qt-free library: SQLite database (items/collections/settings as JSON with
             derived columns), FTS5 full-text index, Zotero importer, sync engine
src/sync     sync storage (also used for folder targets), HTTP and folder transports,
             HTTP API of the server
src/server   ournotesd, the sync daemon (needs only the C++ standard library + core)
src/pdf      MuPDF wrapper: rendering, text geometry, search, outline, annotations
src/formats  BibTeX/RIS/CSL JSON, DOI/arXiv/ISBN/PMID lookup, citation styles
src/cli      ournotes-cli
src/gui      Qt 6 desktop application
src/mobile   app for Android and iOS (QML), over the same library, sync and PDF code
tests/       doctest suites for every module (GUI tests use Qt Test, offscreen)
resources/   item type schema, application icon (SVG source + generated PNG/ICO/ICNS)
tools/       gen_schema.py (schema from a Zotero database), render_icons (icon assets)
scripts/     install-linux.sh
```

Every object (item, collection, setting) carries the server version it was last synced
at and a local revision counter; deletions leave tombstones. A sync pulls changes since the
last known library version, reconciles them with local edits, transfers files by MD5, and
pushes local changes with optimistic concurrency.

## Known limitations

- Citation styles are built in; the CSL files copied from Zotero are kept in
  `~/OurNotes/styles` but not yet interpreted.
- EPUB and HTML snapshots open in the system viewer; annotations are PDF-only.
- Zotero feeds, saved searches and its web sync are not imported/supported.
- Notes are rewritten as clean HTML when you edit them; Zotero-specific markup
  (embedded citation data) in edited notes is reduced to its visible text.

## License

OurNotes is free software under the GNU Affero General Public License v3 (see `LICENSE`),
the same license as Zotero and MuPDF. The item type schema is derived from Zotero.
Third-party code: MuPDF (AGPL-3.0), Qt (LGPL-3.0), SQLite (public domain),
nlohmann/json, cpp-httplib, doctest and MicroTeX (MIT), tinyxml2 (zlib).
