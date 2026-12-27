## What's new

**Text on a page, as large as wanted**

- On computers a text box was always 14 points, larger than a paper's own text. Drag a corner now: the box
  gets larger or smaller with its text and formulas (an edge, as before, only makes its lines longer or
  shorter); or choose *Text Size* in its menu, from 6 to 72 points
- On phones and tablets, touch the text and then A− or A+
- New text is as large as the page's own, or as the text box put into this PDF or changed last

**Reading aloud, and marking what is heard**

- On computers, Esc puts the highlighter or another tool down first and closes a translation, and the PDF is
  read on. The next Esc ends the reading. R is as it was

**Where a link leads**

- The preview of a link in a PDF was sometimes a narrow strip, as wide as an equation's number or a table's
  heading, or showed the other column. It is as wide now as the column the link leads to. Of 18,463 links in
  296 papers, 1,226 showed less than 30% of the page's width; now 10 do, to narrow tables and short lines

**Tabs and the library, on computers**

- Back in the library from the tab of a PDF or a note, its item is selected: where the list shows it already,
  or else in the first of its collections
- The status bar names the article in front: first author, year and address, which a click opens
- A tab's menu (a right click) copies a reference to it, a link or its entry for a bibliography
- With a PDF open the window gets no narrower than the toolbar, so that the find field and all buttons stay
  in sight

**Notes**

- On computers, *Add Note* beside a PDF made none where there was one already: it makes a new one now
- On computers, lists stand in only as far as their numbers need, and by the size of the text

**Command line and chats**

- Answers to chats are shorter, and cost fewer tokens: empty fields are left out, and what all entries have
  alike is said once. A list of 22 papers took 27,300 characters and takes 8,200, 62
  collections took 7,700 and take 3,600, 54 annotations took 8,900 and take 6,300
- `list_collections` finds collections by their names (`query`; `ournotes-cli collections --search`), and
  items say which collections they are in by path
- `ournotes-cli annotation KEY --font-size N` takes the text box with it; for chats, `edit_annotation` has
  `text_size` and `get_annotations` tells it. For chats on the web, `ournotes-cli` is to be updated on the
  server; `ournotesd` is as it was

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
