## What's new

**PDFs read aloud**

- R or the loudspeaker in the toolbar, *Read Aloud* in the phone's menu, or from any word: the text is
  read on from there, over the ends of the pages. The word that is said is marked and the page goes
  along; a click or a touch on another word goes on from that one
- Pause, a sentence back or on, and the speed from 0.5× to 3×, for all PDFs or for one. Page numbers, running
  heads, citations, tables and long formulas are left out
- The voices are the system's own, or Google's WaveNet voices with a key on your server: chosen for each
  language, with a few words to hear each by. When the month's free characters are used up, or without a
  connection, the system's voice reads on
- On an iPhone or iPad reading goes on with the screen locked or another app in front
- On Linux the system's voices need Speech Dispatcher: `sudo apt install speech-dispatcher speech-dispatcher-espeak-ng`

**Signing in with a code**

- A device that is signed in shows a QR code for another one: scanned by the phone's camera or in the app,
  or pasted as text on a computer, it signs in there. The code is good once, for ten minutes, and has
  neither the password nor a token in it; each device gets a token of its own and can be signed out singly
- `ournotes-cli login-code` and `ournotesd login-code` show one in the terminal

**One key for Google, for all devices**

- A Google Cloud key for translations and for reading aloud is kept on your server. It can be given and
  replaced from any device that is signed in, by `ournotes-cli google-key` or by `ournotesd google-key`;
  the one given last is used by all. The devices ask Google themselves
- The server counts for all of them, and stops at 80 % of what Google gives for nothing each month:
  400,000 characters for translations, 3,200,000 for reading aloud. How much was used stands in the
  settings. A key that is restricted to the server's IP address has to be freed of that at Google

**Memory and speed when zoomed in**

- A page zoomed in far is drawn in parts: what is in sight and some way around it, over a smaller image
  of the whole page. At 800 % that is about 400 MB at most on a dense screen, where a page with a large
  figure took 3 GB and more; it is sharp in a fifth of a second instead of three
- What is thrown stays sharp: parts are drawn by several threads, ahead of the way it goes, and a large
  picture is decoded only once
- Phone and tablet: the same, and much less is kept while one reads and when the app is in the
  background; Android's kept everything until now. A minimised window on a computer lets go of its
  pages as well, but for the one in sight

**Phone and tablet**

- Links into the library (`ournotes://…`), such as Claude gives, open the app from other apps: at the
  item, the note, the annotation, or the page of the PDF. What the phone does not have yet is synced
  first. Links between notes work as well
- A link in a PDF shows first where it leads, as on the computer: the reference, the figure, or the
  address on the web. A touch on that goes there, one elsewhere closes it. Two fingers zoom in it, and it
  scrolls through the whole document. Then there is a way back to where one was, and forward again, with
  the pages' numbers; also after a jump by the contents
- Text is selected with one hand beyond what is in sight: held at the edge of the screen, the finger, or
  a handle, brings the page along, the faster the nearer to the edge

**Dark pages**

- No gray band about photos: thin light frames and shadows around them become the paper, and the light
  rim of a photo, a wall or the sky, is not darkened any more

**Computer**

- macOS: a pinch over the preview of a link zooms the preview, not the page

**Claude and other MCP clients**

- Long answers are no longer cut off in the middle. Lists of items, annotations, collections and tags,
  the reading time and exports come in parts of whole entries: an answer says how many there are and,
  where there are more, the `next_offset` to go on from
- `reading_time` gives two months in one answer: each day has its papers by their keys and the time,
  the titles stand once. When each session was, and on which device, is asked for with `sessions`
- An item with very long notes says which were left out, instead of ending within one
- A part is some 60,000 bytes: Claude Code took no answer beyond 25,000 tokens, and other apps cut them

For codes and the key for Google, `ournotesd` is to be updated on the server; for Claude on the web and
the phone, `ournotes-cli` as well.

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
