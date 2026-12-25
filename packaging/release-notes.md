## What's new

**Dark and gray pages**

- Colours are adjusted to the paper, whatever gray the slider gives it. Headings, links and figures
  keep their hues and get as light, or as dark, as reads well there: pure blue on black was hardly
  seen. The ink is a little softer on black and lighter on gray. *Preferences → PDFs* turns it off
- Charts, formulas and diagrams that are pictures lose their white boxes: their white becomes the
  paper and their black the ink. Photos, renderings and heat maps keep their colours, also those
  inside a chart; their whites glare less, and no light line is left about them
- The same on the phone, where the pages follow the brightness as it moves

**Links in PDFs**

- The letters of a link are drawn in a quiet blue where they are black or gray; no longer bold, and
  without the gray remains and double edges there were, as in arXiv's line up the side of a page.
  Links with colours of their own are left alone
- The link under the pointer is lit, with its other lines
- On the phone and the tablet links are seen as well; until now they were only followed there

**Annotations**

- A comment has the same sign on the computer as on the phone, in the same place: past the end of
  the line, over no words
- Phone and tablet: the card of a tapped annotation shows the formulas in its comment, and a long
  comment scrolls there instead of being cut off

**Command line and Claude**

- `ournotes-cli reading`, and the tool `reading_time` for Claude: how long PDFs were read, by day
  and by paper, on all your devices

The server is to be updated only for Claude on the web and the phone to see the reading time.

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
