# AI assistants (MCP)

## AI assistants (MCP)

JS Panel has a built-in [Model Context Protocol](https://modelcontextprotocol.io) server, so an AI
assistant can build and fix panels in your running foobar2000: read a panel's script, write a new
one, look at a screenshot of the result, click it, read its errors and console, and look up the API.
It is the same on Windows and macOS, and needs nothing else installed. For the skin around the
panels (layout, buttons, images), [Panels UI](https://github.com/santiagorod92/foo_ui_panels/blob/main/docs/ai-assistants.md#ai-assistants-mcp)
has its own MCP server; connect both and the assistant can work on a whole theme like Eole.

1. **Preferences › Display › JS Panel › MCP** (or *View › JS Panel › MCP server › Enabled*): turn on
   *MCP server for AI assistants*. The server listens on `http://127.0.0.1:41750/mcp` (the next free
   port up to 41759 if that one is taken), only on this computer.
2. In the same tab, pick your client and press **Copy command**: it copies the whole command or
   configuration, token included, for **Claude Code** (`claude mcp add --transport http foo_js_panel …
   --header "Authorization: Bearer <token>"`), **Codex** (a `[mcp_servers.foo_js_panel]` block for
   `~/.codex/config.toml`), **Gemini CLI** (`gemini mcp add --transport http …`), **Cursor**
   (`~/.cursor/mcp.json`), **VS Code** (`mcp.json`) and **Claude Desktop** (through
   [`mcp-remote`](https://www.npmjs.com/package/mcp-remote), needs Node.js). The token is shown masked
   until you press the eye button, and the preview under the list masks it too; **New token** replaces
   it. *View › JS Panel › MCP server › Copy client setup* still copies all of them at once.
3. Ask, for example: *"Make the panel called Browser show the playing track's cover with the title
   under it, and a progress bar at the bottom."*

| Tool | What it does |
|---|---|
| `list_panels` | the open panels: id, name, script file, status or error, size, API names the script used that JS Panel lacks |
| `get_panel_script` / `set_panel_script` | read a panel's script; replace it (syntax-checked first, written to its file, reloaded; the result has the status, error and console) |
| `list_files` / `read_file` / `search_files` | the files of a theme made of several scripts (`list_panels` gives each panel's files: its script, what it `include`s and imports) |
| `edit_file` / `write_file` | change a file: a unique piece of text replaced (best for big theme files) or the whole file; scripts are syntax-checked first and the panels that use the file reload and report their status and console |
| `screenshot_panel` | the panel as a PNG, painted by its own `on_paint` |
| `send_mouse` | a click, double-click, move or wheel at a point in the panel |
| `evaluate` | JavaScript in the panel's global scope, like the editor's console (the script's state, `fb.*`, `plman.*`…) |
| `get_console` / `reload_panel` | the status, full error with stack and `console.log` lines; reload from the file |
| `get_api_reference` / `get_samples` / `check_script` | the API (this README's reference and the typings), the built-in samples, a syntax check |
| `read_log` / `get_diagnostics` | `foo_js_panel.log` and the *Copy diagnostics* report |

With the [Web UI](web-ui.md#web-ui-gatefold-and-foo_ui_webview2-themes) as foobar2000's interface (Gatefold or
another web template), the assistant can work on the template too, on Windows and macOS:

| Tool | What it does |
|---|---|
| `list_web_windows` | the Web UI's windows (the main one, popups such as Gatefold's mini player), the template's folder and whether it gets `window.fb2k` or `window.gf` |
| `web_screenshot` | a window's page as a PNG |
| `web_evaluate` | JavaScript in the page (`document`, `window.fb2k` / `window.gf`, the theme's own globals): an expression's value, awaited, or what statements `return`; errors with their stack |
| `web_console` | the pages' `console` lines, uncaught errors and calls to methods the Web UI lacks |
| `web_call` | a Web UI method called directly, as a page would (`playlist.getAll`, `gf/library.albums`…) |
| `web_reload` | reload a window's page |

`read_file`, `edit_file` and `write_file` work on the template's files (`webview-ui/<name>/`), and a
change reloads its windows. `get_api_reference` with topic `web` lists every Web UI method.

**Security.** Anything that can call the server can run code in foobar2000 (`evaluate`, and scripts
can start programs), so it is off until you turn it on, accepts connections from this computer only,
requires the token on every request and refuses requests from web pages (Host and Origin checks).
*MCP server › New token* replaces the token, and clients with the old one are refused. Before
`set_panel_script` first overwrites a script file, it keeps the original in
`<profile>/foo_js_panel/backups/`. Files can only be read and written in the profile folder, in the
folders of the open panels' scripts and in the Web UI's template folder.
