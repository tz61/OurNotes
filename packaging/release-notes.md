## What's new

**Reading aloud, over music**

- A volume for what is read aloud, in the bar over the page and in the settings: for all PDFs, kept on each
  device by itself. Google's voices, and all voices on Android, get up to three times as loud as they are,
  without crackling; the systems' own voices elsewhere are at their loudest by themselves
- On phones and tablets, music that plays already as the reading begins plays on beside it. Without music all
  is as before. On an iPhone the lock screen's buttons are the music's then

**Marking up PDFs**

- Three widths, thin, medium and thick, for underlines, areas and drawings: on computers in the toolbar and in an
  annotation's menu, on phones and tablets under the colors
- *Draw* makes straight lines and arrows, too. The eraser cuts a line where it is rubbed
- The text inside an area can be selected and its links clicked: only its line is the area's own. It is moved by
  the line, and resized by eight handles on it
- The words over an underline can be selected: it is clicked at its line
- Text on a page is typed on the page itself, without a white box under it on dark pages

**Notes: a page to read and write on**

- On computers a note has lines of a length that reads well, its headings beside it, grounds for code and lines
  beside quotes; on phones the same grounds, *Contents* and *Find in Note*, and wide tables and code that are moved
  sideways by themselves
- A note opens where it was left, on this computer or another device, and at the size it was given there
- Every line is as high with Chinese in it as without, and a table's columns are divided so that words stay whole
- Long notes open faster: in 0.4 seconds on a Pixel 3, where it took more than 2
- *Continue Reading* is on computers as well, over the list of the library, and has notes in it
- Undo goes back to where the change was made; zoomed or resized, a note stays at its place
- Fixed: empty lines that came or went as a note was opened, and crashes at a table's edge, after an undo and, on
  iPhones, as a formula was tapped

**Formulas**

- Numbers at the end of a formula's line, (1), (2)…: for one, for all of a note or for each new one. They are counted
  again as formulas come, move and go
- References to them, and to headings, that keep the right number, are followed with a click, and back with Ctrl+Left
- Some of a formula can be selected, copied, cut and colored: a term, a numerator, some of its lines
- Aligned lines need no environment: `a &= b \\ &= c`, and Ctrl+Enter begins the next. `\\[6pt]`, `align*` and the
  other starred environments, and LaTeX's colors are known
- Signs that were missing or others (the left `\big\langle`, `\Omega` where LyX's fonts are installed) are right
- Headings show their formulas, not their LaTeX, in the lists of headings as well

**Reading time**

- The time with a note counts, as part of its paper's; the window says what a day's time went to
- A page is read without touching anything: up to 3 minutes without input count now, and a PDF read aloud counts
  throughout. How many minutes is a setting, the same on all devices

**Command line and chats**

- `annotate` and `annotation` have `--line-width`; for chats, `annotate_pdf` and `edit_annotation` have `line`
- `number-formulas` (for chats `number_formulas`) numbers a note's formulas, and `[(2)](#formula-2)` refers to one
- Chats read a long note whole, in parts. `edit_note` refuses a text that leaves out much of the note, unless all of
  it is to be replaced; `list_changes` and `undo_change` are there with `mcp --write` as well
- For chats on the web, `ournotes-cli` is to be updated on the server; `ournotesd` is as it was

## Downloads

| System | File | |
|---|---|---|
| macOS, Apple silicon | `OurNotes-*-macos-arm64.dmg` | open it and drag OurNotes to Applications |
| macOS, Intel | `OurNotes-*-macos-x86_64.dmg` | |
| Windows 10/11 | `OurNotes-*-windows-x64.zip` | unzip, then run `OurNotes\bin\ournotes.exe` |
| Linux | `OurNotes-*-x86_64.AppImage` | `chmod +x` it, then run it |
| Linux (folder) | `ournotes-*-linux-x86_64.tar.gz` | `bin/ournotes`, `bin/ournotes-cli`, `bin/ournotesd` |
| Android 9 or later | `OurNotes-*-android-arm64.apk` | open it on the phone or tablet and allow the installation |
| iPhone, iPad (iOS 17 or later) | `OurNotes-*-ios-unsigned.ipa` | not signed: see below |
| Chrome and other Chromium browsers | `OurNotes-Connector-*-chrome.zip` | the browser extension: unzip, then *Load unpacked* (see below) |

**macOS:** the app is not notarized by Apple. On first start macOS refuses to open it;
choose *System Settings → Privacy & Security → Open Anyway*, or run
`xattr -dr com.apple.quarantine /Applications/OurNotes.app`. `ournotes-cli` and
`ournotesd` are in `OurNotes.app/Contents/MacOS/`.

**Linux:** the packages use the system's OpenSSL 3 (`libssl3`, present on Ubuntu 22.04,
Debian 12, Fedora 36 and newer). With fcitx5 (`QT_IM_MODULE=fcitx`), typing through the input
method needs the `ibus` package installed: OurNotes reaches fcitx5 through Qt's IBus plugin,
so fcitx5 must be running when OurNotes starts (if typing through it does nothing, restart
OurNotes).

**Phones and tablets:** the app works on the library of your `ournotesd` server. Sign in with the server, user name and password
you use there. Android asks to allow installing apps from the browser or file manager that
opens the package.

**iPhone and iPad:** the app is not in the App Store. The package is not signed; a tool such as
AltStore or Sideloadly signs it with your own Apple ID and installs it. With a free Apple ID
that lasts 7 days: install it again over the old one, which keeps the library, before or
after it ends.

**Browser extension:** saves the page you are reading, with its PDF, to the running
OurNotes. Unzip it into a folder you keep, open `chrome://extensions`, turn on *Developer
mode* and choose *Load unpacked* with that folder. Click its button or press Alt+Shift+O on
a page. See `docs/browser-connector.md`.

**AI agents** (Claude Code, Codex, ...): every package has an `AGENTS.md` beside the
programs (in macOS: `OurNotes.app/Contents/Resources/AGENTS.md`) that tells an agent what
`ournotes-cli` can do with a library and where it is; `ournotes-cli guide` prints it too.

`SHA256SUMS.txt` lists the checksums of all files.
