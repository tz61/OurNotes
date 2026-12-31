# OurNotes in a chat: Claude, ChatGPT, Gemini (MCP)

`ournotes-cli mcp` is a [Model Context Protocol](https://modelcontextprotocol.io) server:
a chat in the Claude desktop app (or another MCP client) can search the library, read its
PDFs and notes, see your highlights, cite and export, and, if you allow it, write notes,
change fields and tags, file items and mark passages. It runs on your computer, started
by the chat app, and talks to it over standard input and output; nothing goes anywhere
but to the chat you are in.

## Setting it up in the Claude desktop app

Open *Settings → Developer → Edit Config*, or the file itself:

| System  | Config file                                                     |
|---------|-----------------------------------------------------------------|
| macOS   | `~/Library/Application Support/Claude/claude_desktop_config.json` |
| Windows | `%APPDATA%\Claude\claude_desktop_config.json`                     |
| Linux   | `~/.config/Claude/claude_desktop_config.json`                     |

and add OurNotes under `mcpServers` (keep what else is in the file):

```json
{
  "mcpServers": {
    "ournotes": {
      "command": "/home/you/.local/bin/ournotes-cli",
      "args": ["mcp"]
    }
  }
}
```

`command` is the full path of `ournotes-cli` (a `~` is not expanded):

- Linux, installed with `scripts/install-linux.sh`: `/home/you/.local/bin/ournotes-cli`
- macOS: `/Applications/OurNotes.app/Contents/MacOS/ournotes-cli`
- Windows: the folder you unzipped OurNotes into, as
  `C:\\Users\\you\\OurNotes\\ournotes-cli.exe` (backslashes doubled in JSON)

Quit the Claude app completely and start it again. In a chat, the **+** button under the
message box → *Connectors* then lists *ournotes*, with a switch that turns it on or off.
Claude asks before it uses a tool the first time, and you can allow it once or always.

### Letting it change the library

With `"args": ["mcp"]` the chat can only read. To let it write notes and change items
too, add `--write`:

```json
"args": ["mcp", "--write"]
```

What it changes goes out with the app's next sync and shows in an open app within
seconds; *Tools → Sync History* lists it as `ournotes-cli mcp`. Items, notes and
attachments are not deleted for good: `trash_items` moves them to the trash, where you can
restore them. Annotations have no trash, in the app either: `delete_annotations` deletes
them for good, and tells what each was (its page, text and comment).

### Another library

The library is the one the app uses (`~/OurNotes` unless changed in the app). For another:
`"args": ["--data-dir", "/path/to/library", "mcp"]`.

## Other MCP clients

Any client that starts a local (stdio) server works the same way: the command
`ournotes-cli`, the argument `mcp` (and `--write`). For Claude Code:

```sh
claude mcp add ournotes -- ~/.local/bin/ournotes-cli mcp
```

(Claude Code can also run `ournotes-cli` itself: see [agents.md](agents.md).) The
claude.ai website and the phone app cannot start programs on your computer: for them there
is the next section.

## On the web and the phone

(ChatGPT and Gemini: set up the same way, then see [below](#chatgpt-gemini-and-others-signing-in-with-oauth).)

Claude on the web and in the phone app reaches a *custom connector* over the internet, from
Anthropic's own addresses. If you have an [ournotesd server](server.md), `ournotes-cli mcp
--http` beside it is one: you ask for papers on a subject, and those you want are in your
library with their PDFs, on all your devices.

It offers the tools that read (pages as pictures too), those that **add** (papers, notes, marks
in PDFs, collections, tags), and those that change notes, items' fields and annotations or delete
annotations. What was there before such a change is kept on the server (the last 200):
ask Claude what it changed, or to undo it, and it uses `list_changes` and `undo_change`; what
you wrote since is not written over unless you say so. Items, notes and PDFs cannot be
deleted, moved to the trash or replaced (Claude's research mode uses a connector's tools
without asking each time).
Who asks shows a token of your ournotesd server, which you give Claude and can take back; the
service itself keeps none. Paths of files and addresses of pictures are refused, so that a
text Claude has read cannot send it to the server's own files or network.

While nothing is asked, the service reads the text of the library's PDFs one after the other, so that
all of them can be searched, and fetches the LaTeX source of those that are on arXiv (one every few
seconds). Both are kept beside the copy of the library, without the PDFs; `--no-reading-ahead` turns
that off, and then each is read when it is asked for. A new library of some hundred papers takes a
quarter of an hour or two.

A paper that you add on any device is read so shortly after it was synced. For that the service
watches your `ournotesd` with the token that a chat showed it, which it keeps in memory only: after a
restart, from the next time that a chat uses it. With a token of its own it does so from the start:

```sh
sudo sh -c 'umask 077; ournotesd token alice --device "MCP service" > /etc/ournotesd/mcp-token'
sudo systemctl edit ournotes-mcp
```

```ini
[Service]
LoadCredential=token:/etc/ournotesd/mcp-token
ExecStart=
ExecStart=/usr/local/bin/ournotes-cli mcp --http 127.0.0.1:8643 --server https://127.0.0.1:8642 --insecure --token-file %d/token --data-dir /var/lib/ournotes-mcp
```

(`%d` is known to systemd 250 and later; before that, `/run/credentials/ournotes-mcp.service/token`.)

1. On the server, put `ournotes-cli` in `/usr/local/bin` and start the service, which listens
   on 127.0.0.1:8643 only:

   ```sh
   sudo install -m 644 packaging/ournotes-mcp.service /etc/systemd/system/
   sudo systemctl daemon-reload
   sudo systemctl enable --now ournotes-mcp
   ```

2. A reverse proxy passes `/mcp` on to it, under a name of its own on port 443 (Claude takes
   no other port). For nginx:

   ```nginx
   location = /mcp {
       proxy_pass http://127.0.0.1:8643;
       proxy_http_version 1.1;
       proxy_buffering off;
       proxy_read_timeout 300s;
       client_max_body_size 8m;
   }
   ```

   Only [Anthropic's addresses](https://platform.claude.com/docs/en/api/ip-addresses) need to
   get there; every customer of theirs has the same, so the token is what counts.

   Claude's apps open only links that begin with `https:`, so `ournotes://…` does nothing in
   them (since 0.3.9 there is a way round). The service has a page that opens such a link in
   OurNotes: pass its address on too, under any name that your phone reaches, and tell the
   service that address with `--links` (`sudo systemctl edit ournotes-mcp`):

   ```nginx
   location = /o/ {
       proxy_pass http://127.0.0.1:8643;
   }
   ```

   ```ini
   [Service]
   ExecStart=
   ExecStart=/usr/local/bin/ournotes-cli mcp --http 127.0.0.1:8643 --server https://127.0.0.1:8642 --insecure --links https://example.org/o/ --data-dir /var/lib/ournotes-mcp
   ```

   Links then read `https://example.org/o/#…`. What they lead to stands after the `#`, which
   browsers keep to themselves: neither the server nor a proxy hears what you open. In notes
   they are links of OurNotes' own again.

3. A token for Claude alone: `sudo ournotesd token alice --device Claude`. `sudo ournotesd tokens
   alice` lists it, and `sudo ournotesd revoke-token alice ID` takes it back; Claude is out within a
   minute, your devices stay signed in.

4. On claude.ai, *Settings → Connectors → Add custom connector*: the address
   `https://…/mcp`, and as the way to sign in *API key*, sent as *Authorization: Bearer*, with
   that token. The phone app has the connector then as well.

### ChatGPT, Gemini and others: signing in with OAuth

ChatGPT and Gemini take no token: they send you to a page where you sign in and say what they may do
(OAuth). The service has such a page of its own once it is told its address for the world, with
`--address` (`sudo systemctl edit ournotes-mcp`):

```ini
[Service]
ExecStart=
ExecStart=/usr/local/bin/ournotes-cli mcp --http 127.0.0.1:8643 --server https://127.0.0.1:8642 --insecure --address https://mcp.example.org --data-dir /var/lib/ournotes-mcp
```

and the reverse proxy passes these on besides `/mcp`, to every address (your browser opens the page;
Google does not say from which addresses Gemini comes):

```nginx
location /oauth/ {
    proxy_pass http://127.0.0.1:8643;
}
location /.well-known/oauth- {
    proxy_pass http://127.0.0.1:8643;
}
```

If something in front of the server checks for browsers (Cloudflare's challenge, for one), let `/mcp`,
`/oauth/` and `/.well-known/oauth-` through without it: a chat's servers cannot answer it.

Then, with `https://mcp.example.org/mcp` as the address:

- **ChatGPT**, on the web: [chatgpt.com/plugins](https://chatgpt.com/plugins), the plus button, *Add custom MCP
  server*, *OAuth* as authentication, *Create as a plugin*. In a chat: `@` and its name. OpenAI
  [names](https://help.openai.com/en/articles/12584461-creating-custom-mcp-apps-in-chatgpt) Business, Enterprise
  and Edu as the plans that have this (December 2026).
- **Gemini**, on the web at gemini.google.com: *Settings → Connected Apps → Custom apps → Add a custom app*. In a
  chat: `@` and its name, in the phone app too. Google
  [asks](https://support.google.com/gemini/answer/17209137) for a personal account, 18 years or over, in the US,
  in English, with *History* on (December 2026).
- **Claude**: *Add custom connector* with the address, and *OAuth* as the sign-in method.

The page asks for the user name and the password of your `ournotesd`, or for a sign-in link that OurNotes
makes on a device of yours (*Sign In Another Device*). A box says whether the chat may change things or only
read. The password goes to your own server and nowhere else.

- What a chat gets is a token for the tools here, not for your server: it is good for an hour, and the one
  it gets the next with is used once. `sudo ournotesd tokens alice` lists the chat by its name, and
  `sudo ournotesd revoke-token alice ID` ends it.
- You are only ever sent back to ChatGPT, Claude, Gemini or a program on your own computer. Others are to be
  named: `--oauth-also chat.example.com`.
- A link to that page that somebody sends you would let *their* chat in: sign in there only when you have
  just added OurNotes to a chat yourself.

Notes and marks say which chat made them (`createdBy`), and a chat deletes only its own annotations
unless you ask for yours to go.

`journalctl -u ournotes-mcp` tells which tool was used when, not with what.

Claude does not hand the files of a chat (one you gave it, a PDF it made) to a connector that is
added by its address. On the phone, *Share → OurNotes* takes such a PDF; or ask for a note
instead.

## The tools

Reading (always offered):

| Tool | What it gives |
|------|---------------|
| `list_libraries` | your libraries and group libraries |
| `list_collections` | every collection's path (`FA26/CS8803`) and number of items, or with `query` those with these words in their path |
| `search_items` | items by words (titles and authors; every field and the notes; or the PDFs' text too), collection, tags, unfiled or in the trash; with when each was added, and sorted by that if wanted; 50 at a time unless asked for more or fewer |
| `search_text` | where words stand in the PDFs' text, with their pages and the sentences around them: in all PDFs, a collection's, or one |
| `get_item` | one item's fields, notes (as Markdown) and attachments |
| `get_outline` | a PDF's sections with their pages; its figures and tables, with the area where each is |
| `read_text` | a PDF's text by section or pages, without the references if wanted; an arXiv paper's LaTeX by section; a note |
| `view_page` | a PDF's page, or a part of it, as a picture with its annotations: figures, tables, scanned pages |
| `get_annotations` | your highlights, underlines, notes and drawings in an item's PDFs |
| `reading_time` | how long you read PDFs and notes on your devices, by day and by paper; with `sessions`, when and on which |
| `list_tags`, `get_related` | tags; the items marked as related |
| `format_citations` | a bibliography or in-text citations in a style (APA, IEEE, ...) |
| `export_items` | BibTeX, RIS or CSL JSON |
| `get_link` | a Markdown link (or one for each of several pages) that opens an item, a note or a page in OurNotes: from other apps on the phone and the tablet (since 0.3.8; from Claude's app with `--links`, see above), on the computer from its notes |

Answers say only what there is: empty fields are left out, what all entries have alike (the
library, the PDF) is said once, and of an item's many authors a list gives the first five.
`ournotes-cli ... --json` gives everything, for scripts.

An answer holds some 60,000 bytes (about 25,000 tokens, the most that Claude Code takes). What is
longer comes in parts, always of whole entries: a list has `total` and, where there is more,
`next_offset`, which the same tool takes as `offset`; a PDF ends at a page and says which. An item's
notes that are too long together are named, to be asked for by their own keys.

To answer a question about a paper, `search_text` with its key gives the lines that matter, some hundred
tokens in place of tens of thousands. LaTeX is longer than the text by half, but its formulas can be
copied: it comes a section at a time, as one file, without comments, drawings and references, with the
paper's own commands that the section uses defined before it. It is fetched from arXiv when it is first asked
for. A paper that arXiv has as a PDF only is read as text, and the answer says so.

Changing (with `--write`):

| Tool | What it does |
|------|--------------|
| `add_note`, `edit_note` | a note (in Markdown) under an item or of its own; words of it replaced, all of it, or something added. The answer says how many formulas and pictures it has, and which the app cannot show |
| `number_formulas` | a number, (1), (2)…, for every formula of a note that has a line of its own; or none |
| `set_fields` | an item's title, date, abstract, DOI and other fields |
| `tag_items`, `file_items` | tags added and removed; items put into a collection |
| `add_related` | items marked as related to each other |
| `create_collection` | a new collection |
| `annotate_pdf` | a highlight, underline or note on a passage of a PDF, found by its words; or an area of a page marked; several at once with `marks` |
| `edit_annotation` | an annotation's comment or colour, how thick its line is, or the size of a text box's text |
| `replace_file` | a PDF's file replaced by a new version (a path on your computer), its annotations, links and page kept; or the previous file put back |
| `add_items` | items by DOI, arXiv ID, ISBN or PMID (looked up online) |
| `trash_items` | items, notes or attachments moved to the trash |
| `list_changes`, `undo_change` | what the tools changed, deleted or added, and one such change undone |
| `delete_annotations` | highlights, notes and drawings in PDFs deleted (annotations only; the chat's own, unless you asked for yours to go) |

`undo_change` puts back what was changed or deleted, and moves what was added to the trash. What there was
before is kept in `changes.json` beside the library: the last 200 changes, some megabytes at most.

Notes are written in Markdown; coloured text is `<span style="color: #ff6666">...</span>`
in it (the app's colours: red `#ff6666`, blue `#2ea8e5`, green `#5fb236`, ...), around a formula too; some
of a formula is coloured in its LaTeX, `$E = \textcolor{red}{m} c^2$` (`red`, `orange`, `yellow`, `green`,
`blue`, `violet`, `magenta` and `gray` are the app's colours there). `<u>`, `<s>`, `<sub>`, `<sup>` work too. A formula with `\tag{}`
in it, `$$E = mc^2 \tag{}$$`, has a number at the end of its line, counted down the note and again as formulas
come and go (`\tag{7}` stays 7); `[(2)](#formula-2)` in the text refers to number 2 and follows it as its number
changes, `[there](#Words of a heading)` goes to a heading. A figure or any place of a PDF's page is put in as a picture
with `![caption](pdf:KEY?page=3&area=72,90,540,300)` (points from the page's top left; without
`area`, the whole page). A part of a note is changed by its words (`old_text`): only the paragraphs
they are in are written anew, and the rest of the note stays to the letter, your colours too. A long note
is read in parts of some 60 KB, and none is cut short unsaid. A whole note given anew that leaves out much of
the one there is refused, with what is missing, unless the chat says that you want it so (`replace_all`);
one with "(the rest unchanged)" in place of text always is. What
Markdown does not have (a centred paragraph, say) is named, and changed as HTML with `format: html`. If the note is open in OurNotes when Claude changes it, Ctrl+Z in
the note takes the change back (and Ctrl+Shift+Z brings it again), while it stays open.

Each tool runs the `ournotes-cli` command of the same purpose (`items`, `show`, `text`,
`add-note`, ...), on the library as it is at that moment, so the chat sees what the app
has just changed and the app sees what the chat changed.

## Things to ask

- "In my FA26/CS8803 collection, which papers are about attention? Summarise each in two
  lines."
- "Read the PDF of *Attention Is All You Need* and explain section 3; link the pages you
  use."
- "What did I highlight in that paper? Put my highlights and comments into a note under
  it." (needs `--write`)
- "Give me the APA references of everything tagged *exam*."
- "Find items without a date and fill them in from their PDFs." (needs `--write`)

## When it does not show up

The Claude app writes what the server says to its logs: `~/Library/Logs/Claude/` on
macOS, `%APPDATA%\Claude\logs\` on Windows, `~/.config/Claude/logs/` on Linux, in
`mcp-server-ournotes.log`. The first line the server writes there names the library it
opened. Run the command by hand to see that it starts:

```sh
~/.local/bin/ournotes-cli mcp      # waits for messages; Ctrl+D ends it
```
