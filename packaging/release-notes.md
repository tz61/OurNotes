## What's new

**On the iPhone and iPad**

- The app no longer ends itself when it is opened again after a while. One saw the last page for
  a moment, then the home screen: the system had taken the connection to the server away
- Words are translated by the device itself (iOS 18 and later), since Google refuses the app's
  requests there. The first time, iOS asks to download the languages
- The line at the bottom of the screen goes away while the screen is not touched

**On every phone and tablet**

- Opened again after the system ended it, the app is where it was left: the PDF at its place and
  zoom, the note, the item
- Adding a paper by DOI, arXiv ID, ISBN or PMID works, with its PDF. Until now each was refused,
  because the app did not find the certificates to check the servers with
- *Translate into* in the settings, English unless you choose another language. What is in it
  already is translated into the next of your device's languages
- While you read, scrolling takes the buttons away and no longer brings them back; a tap on the
  page does. Two taps still zoom, and leave the buttons as they are
- Hold a word and move on without lifting the finger: the selection follows
- A search looks in titles, authors and years, in every field, or in everything with the text of
  the PDFs: choose it under the search field
- On a turned phone, a PDF is beside the camera and no longer under it; so are menus
- A collection shows the items in it, as on the computer, and not those of the collections inside it
- The page of an item says when it was published and when it was added, each by its name
- The rows of the library are alike whatever the length of a title: authors and dates stay in line
- A dialog opened from a menu has the keyboard at once

**Everywhere**

- Addresses of arXiv's web pages (`arxiv.org/html/...`) are recognised, not only those of the
  abstract and the PDF; those of ar5iv and alphaXiv as well
- On the computer, rows of a list are as high whatever is written in them: sorted so that a
  Chinese title came first, the whole list was higher
- A connection that is cut never ends the program

The server needs no update.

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
