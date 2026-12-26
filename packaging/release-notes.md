## What's new

This version is about chats that work with your library: Claude, and now ChatGPT and Gemini
([mcp.md](https://github.com/tz61/OurNotes/blob/main/docs/mcp.md)).

**ChatGPT and Gemini**

- They sign you in on a page of your own server (OAuth), with your password there or a sign-in link that
  OurNotes makes. You say whether a chat may only read or also change things. It gets a token for these tools
  alone, good for an hour and renewed; `ournotesd tokens` lists it and takes it back. Claude can sign in this
  way too. It needs `--address` and two more paths passed on by the reverse proxy

**Finding things in papers**

- `search_text`: which PDFs say something, on which page, with the sentences around it, in the whole library,
  a collection or one paper. "Which of my papers report GPU-hours?" takes seconds, and a question about one
  number some hundred tokens in place of ten thousand and more
- Lists of items say when each was added, and are sorted by it if wanted: "What did I add in the last two weeks?"
- `get_outline`: a paper's sections with their pages, and its figures and tables with the place where each is,
  so that one goes into a note without looking for it first
- `read_text` gives a section by its number, leaves out the references if wanted, and reads an arXiv paper's own
  LaTeX: formulas can be copied from it, which a PDF's text garbles

**Notes**

- A part of a note is changed by its words, and the rest stays to the letter. Notes are read as Markdown,
  less than half as long as before
- A new note is checked: formulas that OurNotes cannot draw, pictures that are missing, a link to it
- Markdown: lists in lists, lists with blank lines between their entries, quotes of several lines

**Links into OurNotes on computers**

- A link that Claude, ChatGPT or Gemini gives to a paper, a page or a note opens in OurNotes on Linux, macOS and
  Windows too, not only on phones: in the window that is open, or else OurNotes starts with it. On macOS and
  Windows, start OurNotes once first

**Whose it is**

- Notes and annotations made by a chat say so ("Claude" beside the page in the list of annotations, on computers
  and phones). A chat deletes only its own annotations, unless you ask for yours to go
- What a chat added can be undone as well: it goes to the trash
- Several passages are marked at once; items are marked as related

**On your server**

- The text of all PDFs is read ahead, so that they can be searched, and arXiv's LaTeX is fetched: shortly
  after a paper was added on any device. 287 PDFs took six minutes and 60 MB on a small server

The same is there on the command line: `ournotes-cli find`, `outline`, `text --section`, `text --source latex`,
`edit-note --old`. For chats on the web, `ournotes-cli` is to be updated on the server; `ournotesd` is as it was.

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
