## What's new

**Reading aloud on Android goes on in the background**

- With another app in front, or the screen off, a PDF is read on, as on an iPhone. A notification, the lock
  screen and the buttons of headphones pause it, go on and end it

**Reading aloud with the page zoomed in**

- The word that is said stays in the middle and the page glides along under it, instead of being fetched back
  from the edge. That goes for each way by itself, and by the column the word is in, or the whole text where
  lines go from side to side: a column that is seen as a whole does not move. Moved by hand, the page stays
  for a while

**Less memory in the background**

- iPhone 17, with a paper open, behind other apps: 49 MB, with the library open 41 MB (0.3.8: 127 MB). Apps
  that hold much are the first the system ends. Reading aloud there holds no more than the page being read
- macOS: what a PDF took goes back to the system when it is closed or the window minimised. After two
  papers were read and closed: 181 MB (before: 306 MB)
- Windows: a minimised window lets go of its pages as well: 134 MB of 294 MB. On all computers that is five
  seconds after it was minimised, not twenty
- Icons and the first pages in the lists take as many pixels as are seen, a seventh to a ninth of what they
  took before: less memory in front as well, on phones and tablets of both kinds

**Ctrl+Tab through many PDFs**

- After a restart each PDF was opened as its tab was passed, a tenth of a second of standing still for each:
  now those passed by are not, only the one where it stops (3 to 8 ms for a tab, before: 82 to 154). A paper
  with many annotations opens in about half the time

**Links from Claude open OurNotes on the phone**

- Claude's apps open no links but `https:` ones, so `ournotes://…` did nothing there. `ournotes-cli mcp --http`
  now has a page that opens such a link in the app, and gives links by way of it (`--links`, see
  [mcp.md](https://github.com/tz61/OurNotes/blob/main/docs/mcp.md#on-the-web-and-the-phone)). What a link leads to stays in the browser: neither the server nor a proxy
  hears of it

**Mended**

- iPhone, iPad and Mac: some Chinese, Japanese and accented letters were cut in two at the end of a note's
  title and in other places where spaces are taken off
- iPhone, iPad and Mac: *Storage* said that hardly any space was free where the system still had plenty that it
  uses for caches meanwhile (7 GB of an iPhone's 102). Sizes are counted there, and on Android, as the
  system's settings count them
- Computer: with the interface at 150 % and other scales between whole ones, a page zoomed in far could have
  thin light lines across it, seen best while it glides along with what is read aloud
- Computer: Preferences closed while a voice was being tried ended the program
- Phone and tablet: *Settings* opened late, half a second on an older Android phone

For the links, `ournotes-cli` is to be updated on the server; `ournotesd` is as it was.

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
