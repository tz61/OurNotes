## What's new

**Everywhere**

- One look and one set of colours on Linux, macOS, Windows, the phone and the tablet: thin
  lines, slim scroll bars, room between the rows, a short line under a button that opens a menu
- A new theme, *HUD*: near black, with mint, a little yellow and red. In *Preferences → General
  → Colours* on the computer, in *Settings → Appearance* on the phone

**On the phone and the tablet**

- A new look, and a swipe back that follows the finger, from the edge or the
  middle of a page
- Notes are written there: headings, lists, quotes, pictures, links and formulas, with an undo
  that goes back word by word
- New papers: by DOI, arXiv ID or ISBN, from a PDF, or shared from another app; an item's
  title, authors and other fields, its tags and its collections are changed on its page
- What was read last, how far, and the time read today, together with the computer's
- A search shows the words it found, in an abstract, a note, a highlight or the text of a PDF,
  and opens them there
- *Tools*, as on the computer: sync history and conflicts, storage and sync status, reading
  time, duplicates to merge, the full-text index
- Several servers, each with a library of its own on the device: add them in *Settings*, touch
  one to go to its library
- How bright the paper is, of light pages and of dark ones, in a PDF's menu and in *Settings*
- Two taps make a column as wide as the screen; *Fit to Text* leaves out the margins of every
  page; all pages of a PDF at a glance; a selection translated; a PDF shared with its annotations
- On a tablet the contents stay beside the page, and a keyboard's keys work
- Smoother: 120 pictures a second are asked for on iPhones whose screen shows as many; the first flick on a
  page just opened moves it, and so does a quick one in a list that came up from the bottom

**On the computer**

- `[` and `]`, the panels beside a PDF: shown or hidden is one choice for every PDF, and is
  kept for the next start
- Formulas are drawn in the list of annotations; the info beside a PDF fits its pane; the
  list of an item's notes shows whole rows, the last edited first
- *Help → Keyboard Shortcuts* (F1) lists every key; the preferences are in groups, with
  reading and notes on a page of their own

**Sync**

- A first sync broken off goes on where it was, and nothing written is lost over a connection
  that comes and goes, or when several devices change the same item at once
- What is deleted stays deleted; a note that another device changed or deleted while you write
  in it is kept, both versions; so are two PDFs that replaced the same one on two computers
- One file that cannot be read, or that the server refuses, no longer keeps the others from
  being synced
- The server needs no update; update all your computers and phones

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
