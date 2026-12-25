## What's new

**Your library in Claude, on the web and the phone**

- `ournotes-cli mcp --http` beside your own `ournotesd` server is a custom connector for Claude on
  claude.ai and in the phone apps. It finds papers and adds them with their PDFs (arXiv IDs, DOIs),
  reads PDFs and looks at their pages, writes notes, marks passages and figures, and files and tags
- It changes notes, items' fields and annotations too. What was there before is kept on the server
  (the last 200 changes), and Claude puts it back when you ask. It cannot delete, trash or replace
  items and PDFs
- Claude signs in with a token of its own. `ournotesd tokens` lists the devices signed in, and
  `ournotesd revoke-token` signs one of them out without the others. See `docs/mcp.md`

**Claude on the computer**

- It sees the pages of a PDF, with figures, tables and scanned text; marks an area of a page; puts
  a figure into a note as a picture; and changes an annotation's comment and colour

**Text boxes on a PDF's page**

- A word longer than its box is broken into lines. On the phone it went on beside the box, on the
  computer it was cut off. A box is as high as its text at least
- A box that reaches beside the page is taken hold of there too, and boxes no longer leave the page

**Phone and tablet app**

- The card of a tapped annotation shows the formulas in its comment, not their source, and a long
  comment scrolls there instead of being cut off

**Command line**

- `render` writes JPEG files too (`-o page.jpg`, `--fit`, `--most`), and `--json` tells what part of
  the page it is. In a note's Markdown `![caption](pdf:KEY?page=3&area=x0,y0,x1,y1)` is a picture of
  that place

The server is to be updated for the token commands; sync itself works with 0.2.4 and later.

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
