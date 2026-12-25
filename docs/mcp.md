# OurNotes in a chat with Claude (MCP)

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
text Claude has read cannot send it to the server's own files or network. Searching the
PDFs' text is not offered; reading a PDF is.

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

`journalctl -u ournotes-mcp` tells which tool was used when, not with what.

Claude does not hand the files of a chat (one you gave it, a PDF it made) to a connector that is
added by its address. On the phone, *Share → OurNotes* takes such a PDF; or ask for a note
instead.

## The tools

Reading (always offered):

| Tool | What it gives |
|------|---------------|
| `list_libraries` | your libraries and group libraries |
| `list_collections` | every collection's path (`FA26/CS8803`), key and number of items |
| `search_items` | items by words (titles and authors; every field and the notes; or the PDFs' text too), collection, tags, unfiled or in the trash; 50 at a time unless asked for more or fewer |
| `get_item` | one item's fields, notes and attachments |
| `read_text` | a PDF's text, 20 pages at a time from any page, or a note's |
| `view_page` | a PDF's page, or a part of it, as a picture with its annotations: figures, tables, scanned pages |
| `get_annotations` | your highlights, underlines, notes and drawings in an item's PDFs |
| `reading_time` | how long you read PDFs on your devices, by day and by paper; with `sessions`, when and on which |
| `list_tags`, `get_related` | tags; the items marked as related |
| `format_citations` | a bibliography or in-text citations in a style (APA, IEEE, ...) |
| `export_items` | BibTeX, RIS or CSL JSON |
| `get_link` | a Markdown link that opens an item, a note or a page in OurNotes: from other apps on the phone and the tablet (since 0.3.8; from Claude's app with `--links`, see above), on the computer from its notes |

An answer holds some 60,000 bytes (about 25,000 tokens, the most that Claude Code takes). What is
longer comes in parts, always of whole entries: a list has `total` and, where there is more,
`next_offset`, which the same tool takes as `offset`; a PDF ends at a page and says which. An item's
notes that are too long together are named, to be asked for by their own keys.

Changing (with `--write`):

| Tool | What it does |
|------|--------------|
| `add_note`, `edit_note` | a note (in Markdown) under an item or of its own; replaced or added to |
| `set_fields` | an item's title, date, abstract, DOI and other fields |
| `tag_items`, `file_items` | tags added and removed; items put into a collection |
| `create_collection` | a new collection |
| `annotate_pdf` | a highlight, underline or note on a passage of a PDF, found by its words; or an area of a page marked |
| `edit_annotation` | an annotation's comment or colour |
| `replace_file` | a PDF's file replaced by a new version (a path on your computer), its annotations, links and page kept; or the previous file put back |
| `add_items` | items by DOI, arXiv ID, ISBN or PMID (looked up online) |
| `trash_items` | items, notes or attachments moved to the trash |
| `delete_annotations` | highlights, notes and drawings in PDFs deleted (annotations only) |

Notes are written in Markdown; coloured text is `<span style="color: #ff6666">...</span>`
in it (the app's colours: red `#ff6666`, blue `#2ea8e5`, green `#5fb236`, ...), and
`<u>`, `<s>`, `<sub>`, `<sup>` work too. A figure or any place of a PDF's page is put in as a picture
with `![caption](pdf:KEY?page=3&area=72,90,540,300)` (points from the page's top left; without
`area`, the whole page). To change a note you formatted, Claude reads its
HTML with `get_item`, changes what it should, and sends it back whole with `format: html`,
so your colours stay. If the note is open in OurNotes when Claude changes it, Ctrl+Z in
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
