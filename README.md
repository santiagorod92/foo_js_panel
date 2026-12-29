# JS Panel (foo_js_panel)

JavaScript panels for **foobar2000 v2** on **Windows (x64, x86, ARM64) and macOS** (universal).
A panel runs a script that draws itself and reacts to the mouse and to playback, with an API
modelled on **Spider Monkey Panel** (`on_paint(gr)`, `gr.FillSolidRect`, `fb.TitleFormat`,
`window.SetInterval`, …). The goal is for themes built on Spider Monkey Panel / JScript Panel,
which only ever ran on Windows, to run on macOS too.

The engine is [QuickJS-ng](https://github.com/quickjs-ng/quickjs) (ES2023), built into the
component. Nothing else needs installing.

> **Status: early.** The engine, the panel on both platforms and most of the Spider Monkey
> Panel API work, and the Eole theme runs as a Panels UI skin ([how](#running-the-eole-theme)).
> See [Roadmap](#roadmap) for what's left.

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/santirod)

## Start here

New to foobar2000 scripting? The pieces, in plain words:

- **foobar2000** is the music player; its window is made of *panels* (the playlist, the album
  art, the seek bar…).
- **JS Panel** (this component) is a panel whose contents are a small program written in
  JavaScript (the "JS" in its name): the script draws the panel and decides what clicks do. A
  "theme" such as Eole or CaTRoX is a set of those scripts plus a layout that places them.
- **[Panels UI](https://github.com/santiagorod92/foo_ui_panels)** is a separate component, from a
  separate repository: it replaces foobar2000's whole window with a skin. To use a full theme
  like Eole you install both: Panels UI rebuilds the theme's layout as a skin, and JS Panel runs
  each of its scripts. Old Panels UI skins like fooAvA are Panels UI only and don't need JS Panel
  ([Setting up fooAvA](https://github.com/santiagorod92/foo_ui_panels#setting-up-fooava)).
- **[foo_navidrome](https://github.com/santiagorod92/foo_navidrome)** is optional: it brings the
  music of your own Navidrome (Subsonic) server, and scripts see it like local files.
- **Web themes** such as [Gatefold](https://github.com/DEVIROYrus/gatefold-foobar2000) are web
  pages (HTML and JavaScript) that replace the whole window. JS Panel's **Web UI** runs them on
  Windows and on macOS (where they had no host until now), with nothing else to install.

Every piece is a `.fb2k-component` file: double-click it (or drag it onto foobar2000) and restart
foobar2000. No Python, no command line.

| I want to… | Install | Follow |
|---|---|---|
| Run **Eole**, **CaTRoX** or another Columns UI + Spider Monkey Panel theme | JS Panel + Panels UI | [Running the Eole theme](#running-the-eole-theme) (CaTRoX and others: the same steps with their `.fcl`) |
| Add one scripted panel to foobar2000's Default UI | JS Panel | [Installation](#installation) |
| Run a script written for JScript Panel 3 or WSH Panel Mod | JS Panel | [JScript Panel 3 scripts](#jscript-panel-3-scripts), [WSH Panel Mod scripts](#wsh-panel-mod-scripts) |
| Have an AI assistant (Claude, Cursor, VS Code…) write and fix panel scripts | JS Panel | [AI assistants (MCP)](#ai-assistants-mcp) |
| Run **Gatefold** or another foo_ui_webview2 web theme, on Windows or macOS | JS Panel | [Web UI](#web-ui-gatefold-and-foo_ui_webview2-themes) |
| Bring back **fooAvA** | Panels UI only | [Setting up fooAvA](https://github.com/santiagorod92/foo_ui_panels#setting-up-fooava) |
| Change a theme's colours, layout or behaviour, or make my own | JS Panel and/or Panels UI | [Customizing guides](docs/README.md): [JS Panel scripts](docs/js-panel-scripts.md), [Web UI templates](docs/web-ui-templates.md), [Panels UI skins](https://github.com/santiagorod92/foo_ui_panels/blob/main/docs/customizing-skins.md) |

## Screenshots

[Eole](https://github.com/Ottodix/Eole-foobar-theme) by Ottodix, imported from its Columns UI layout
and running as a Panels UI skin on macOS, every panel a JS Panel, the library coming from a
Navidrome server through foo_navidrome ([how](#running-the-eole-theme); Eole isn't included here).
Now playing, with the artist's photos, biography and lyrics:

![Eole's Now playing view on macOS](docs/screenshots/eole-nowplaying.png)

Library and Playlists:

| | |
|---|---|
| ![Eole's Library view on macOS](docs/screenshots/eole-library.png) | ![Eole's Playlists view on macOS](docs/screenshots/eole-playlists.png) |

The script editor, with syntax colours, line numbers and the syntax check in the status line
(on Windows it opened on the line that failed, its number in red):

| macOS | Windows |
|---|---|
| ![The script editor on macOS](docs/screenshots/editor-macos.png) | ![The script editor on Windows](docs/screenshots/editor-windows.png) |

A JScript Panel 3 script (gradients, string fonts, `WriteText`) in a Panels UI layout, and a
script's popup menu with foobar2000's Playback menu, checked and grayed items and submenus:

| macOS | Windows |
|---|---|
| ![A JScript Panel 3 script on macOS](docs/screenshots/jsp3-macos.png) | ![A JScript Panel 3 script on Windows](docs/screenshots/jsp3-windows.png) |
| | ![A popup menu on Windows](docs/screenshots/menu-windows.png) |

## Installation

Install `foo_js_panel_<version>.fb2k-component` from the
[releases](https://github.com/santiagorod92/foo_js_panel/releases) (*Preferences › Components ›
Install…*). The same file holds the macOS bundle and the three Windows builds.

- **Windows (Default UI):** *View › Layout › Enable layout editing mode*, right-click where it
  goes › *Add New UI Element…* › **JS Panel**.
- **macOS:** *View › Layout › Edit Layout*, add a `foo_js_panel` line; give each panel its own
  script with `foo_js_panel script="~/Music/scripts/now_playing.js"` (`~` is your home folder, a
  relative path starts in the foobar2000 profile folder).
- **Panels UI:** `$panel(MyPanel,JS Panel,x,y,w,h)` in a skin script.

A new panel runs a built-in sample (now playing, a progress bar, click to play/pause).
Right-click it:
- **Edit script…** opens the script in an editor window with line numbers and syntax colours
  (keywords, strings, numbers, comments, regular expressions; pasting always pastes plain text): syntax is checked as
  you type (the status line shows the error and its line, its number turns red, **F8** jumps to
  it), a script that stopped on an error opens on the line that failed, **Apply** (Ctrl+S / ⌘S) saves the file and reloads
  the panel, **OK** (Ctrl+Enter / ⌘↩) applies and closes, **Revert** goes back to what was there
  when it opened. Editing the built-in sample saves it as a new file in
  `<profile>/foo_js_panel/` and the panel switches to it. Below the code, a **console** shows the
  script's `console.log` output and evaluates what you type in the running panel (Enter; **F6**
  switches between the code and the console): any expression or statement in its global scope
  (your variables, `window`, `fb`, `plman`…), with objects shown as `{key: value}` and the panel's
  own objects with their main properties (`GdiBitmap {Width: 600, Height: 600}`). `:watch EXPR`
  keeps an expression's value on show above the console, refreshed twice a second; `:unwatch N`,
  `:clear` and `:help` do what they say. It still answers after the script stopped on an error.
  **Ctrl+Space** completes the name being typed from the running panel: after `fb.` it lists `fb`'s
  methods and properties, after a variable of yours its members, otherwise the globals (on macOS
  also **F5** or **⌥Esc**, the system's completion keys; macOS keeps Ctrl+Space for switching input
  sources unless you turn that shortcut off).
- **Import package…** installs a Spider Monkey Panel package from its `.zip` (as SMP 1.6 exports
  them, `package.json` at the top or in one folder) into `<profile>/foo_js_panel/packages/<id>/`
  and switches the panel to its `main.js`; installing one that's already there asks first. A panel
  running a package also offers **Export package…**, which zips its folder back.
- **Choose script file…** picks a `.js` file; **Reload script** re-reads it. A panel also reloads
  by itself within a second when its script, or a file it `include()`s, `@import`s or `import`s, is saved
  from any editor (*View › JS Panel › Reload scripts when their files change*, on by default).
  A script inside the foobar2000 profile folder is remembered relative to it (as
  `%fb2k_profile_path%…`), and so are its panel properties, so a portable install synced between
  computers (Dropbox and the like) finds both wherever the folder sits.
- **Font…** sets the font this panel's script gets from `window.GetFontDUI` / `GetFontCUI`:
  `Face[, size in px][, bold][, italic][, underline]`, e.g. `Segoe UI, 16` or `Helvetica Neue, 14, bold`,
  for every kind except the console's monospaced one; without a size the host's stays. It's kept per script, like the panel properties, so the panels running
  the same script share it, and it wins over the host's fonts and Panels UI's `font.*` settings. Empty
  goes back to those. The panel reloads to pick it up, and the menu shows **Font… (custom)** while one
  is set. Scripts that ask for a font (the built-in samples, most playlists and libraries) follow it; a
  script that names its own face with `gdi.Font` keeps it.
- **Samples** switches the panel to a ready-made script, copied to
  `<profile>/foo_js_panel/samples/` so you can edit it. A copy you haven't edited is updated when JS
  Panel ships a newer version of that sample; one you edited is kept as it is:
  **Now playing**, **Album art** (the playing or focused track's cover), **Playlist** (the active
  playlist: click, Ctrl/Shift+click, double-click or Enter plays, Delete removes, arrows, the
  wheel, drag tracks out and drop tracks or files in), **Seekbar and volume** and **Text display**
  (the playing or selected track's tags through title formatting, wrapped, with empty lines kept;
  scroll with the wheel or the scrollbar, whose thumb drags and whose track pages). Its text is the
  title formatting at the top of the script: right-click › *Edit text…* opens it in the editor (line
  breaks there are ignored, use `$crlf()`); *Follow the selected track* picks the selection over the
  playing track, wherever it was made (playlist, Album List, Facets, Library Search…). Shift+right-click shows the JS Panel menu.
  **Waveform seekbar** draws the playing track's waveform (peaks and RMS, read from the file in
  the background with `utils.GetWaveformAsyncV2`), the played part in the accent colour; click or
  drag to seek, hover to see the time. **Lyrics** shows the playing track's lyrics: a `.lrc` file
  next to the track first, then the `SYNCEDLYRICS` / `LYRICS` / `UNSYNCEDLYRICS` tags, then
  Navidrome's for `navidrome://` tracks. Synced lyrics (`[mm:ss.xx]`, `[offset:]` honoured) follow
  the playback with the current line centred; plain ones scroll with the wheel or the scrollbar.
 On Windows the choice is saved with that panel; on macOS (where layout elements have no
settings of their own) it's the default script for every JS Panel without a `script=` in the
layout.
- **Install from the author** downloads a script or theme from its author's GitHub page, at the
  version JS Panel was checked against, and switches the panel to it: Library Tree, Playlist
  Manager and World Map (regorxxx), Find & Play (Wil-B) and Georgia-ReBORN (TT). It asks first,
  naming the source. Scripts go to `<profile>/foo_js_panel/scripts/<name>/`, Find & Play to the
  packages folder, Georgia-ReBORN to `<profile>/georgia-reborn/`, where it expects to be, and their
  fonts to `<profile>/foo_js_panel/fonts/`, so nothing needs installing by hand. It's the author's
  own code, run as the panel's script; nothing of theirs ships with JS Panel.

When a script stops on an error, the panel shows the file and line, the message and three buttons:
**Edit at line N** (a click elsewhere on the panel does the same) opens the editor on that line,
**Reload** runs the script again and **Copy details** copies a report to paste into an issue (your
home folder shown as `~`; also *Copy error details* in the right-click menu). Below the message it
lists the APIs the script used that JS Panel doesn't have yet; a name the script defines itself
first (a polyfill) isn't counted.

**Preferences › Display › JS Panel** (also *View › JS Panel › Preferences...*) gathers the settings
and an editor:
- **General:** reload scripts when their files change, scale scripts with the display DPI, Navidrome
  tracks in the library.
- **Web UI:** the template the Web UI loads (automatic = the first one installed), another folder,
  installing one from its `.zip`, and opening its folder.
- **Code:** edits the Web UI template's text files (HTML, CSS, JavaScript, JSON…) and every open
  panel's script with the files it `include`s or imports, so a theme can be changed without leaving
  foobar2000, also in the Web UI, where right-clicking belongs to the page. **Save** (⌘S on macOS;
  on Windows the page's **Apply** saves too) checks a JavaScript file's syntax first and refuses one
  with an error, keeps the file's line endings and BOM, and reloads the Web UI or the panels that use
  the file; the first time a file is saved, its original is kept in `foo_js_panel/backups` in the
  profile. **Revert** goes back to the saved text. Edits to several files are kept until they're
  saved; closing the page with unsaved ones asks first on macOS (Windows asks through *Apply*).
- **Diagnostics:** verbose logging, *Copy Diagnostics* (with the slowest panel callbacks and Web UI
  calls), the log file and a link to report an issue.

### Updates

Once a day, shortly after foobar2000 starts, the component looks for new releases of Panels UI, JS
Panel and Navidrome (the ones you have installed) and shows what changed. **Yes** downloads each
release, checks it against the SHA-256 checksum GitHub publishes for it, and leaves it for
foobar2000 to install at its next start; then it offers to restart foobar2000. *Don't remind me
about these versions* skips those releases until a newer one comes out. *View › JS Panel › Check
for updates...*, or the **Check for updates...** button in the Diagnostics tab of Preferences ›
Display › JS Panel, checks right away, and *Check for updates automatically* in that menu turns the
daily check off (for all three components). It works on Windows (x86, x64, ARM64) and macOS, for
components installed from foobar2000's Components page; a development build doesn't check by
itself.

## Works with Panels UI

[Panels UI (reborn)](https://github.com/santiagorod92/foo_ui_panels) hosts a JS Panel like any
other panel: `$panel(Browser,JS Panel,0,40,%_width%,$eval(%_height% - 40))`, and
`panel.Browser.script = js/browser.js` in the skin's `foo_ui_panels.ini` picks the script that
panel runs (relative to the skin folder), so every JS Panel in a skin has its own. With JS Panel
installed, Panels UI's layout wizard also offers three layouts built on it, each written out with
its scripts in `js/`, ready to edit:
- **Albums + JS**: the Album browser with a now-playing bar (`js/now_playing.js`:
  the album cover, title, artist and album, progress; click to play/pause, wheel for next/previous).
- **Playlist + JS**: the playlist (double-click or Enter plays, Delete removes, drop files to
  add) with the same bar.
- **Library + Navidrome**: two JS Panels on the left, the Media Library as artists › albums
  (`js/library_tree.js`) and the Navidrome artists (`js/navidrome_artists.js`), next to the
  playlist. Click to select (a panel takes the keyboard when clicked), then double-click or Enter
  plays (the library one through a "Library selection" playlist) and Ctrl+double-click /
  Ctrl+Enter adds; arrows, Page Up/Down, Home/End move, ←/→ fold/unfold an artist.

Both components work without the other. The two share their drawing code (Panels UI's `gfx::Canvas`, GDI+ on Windows and
CoreGraphics/CoreText on macOS), so text and shapes look the same in both.

## AI assistants (MCP)

JS Panel has a built-in [Model Context Protocol](https://modelcontextprotocol.io) server, so an AI
assistant can build and fix panels in your running foobar2000: read a panel's script, write a new
one, look at a screenshot of the result, click it, read its errors and console, and look up the API.
It is the same on Windows and macOS, and needs nothing else installed. For the skin around the
panels (layout, buttons, images), [Panels UI](https://github.com/santiagorod92/foo_ui_panels#ai-assistants-mcp)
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

With the [Web UI](#web-ui-gatefold-and-foo_ui_webview2-themes) as foobar2000's interface (Gatefold or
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

## Web UI (Gatefold and foo_ui_webview2 themes)

JS Panel also has a **Web UI (JS Panel)** user interface: foobar2000's whole window becomes a web
page. It speaks both APIs web themes for foobar2000 are written against:
[foo_ui_webview2](https://github.com/NereaFantasia/foo_ui_webview2)'s `window.fb2k` and the
`window.gf` of [Gatefold](https://github.com/DEVIROYrus/gatefold-foobar2000)'s own component, so
Gatefold 2.x runs as well as 1.x and other foo_ui_webview2 templates. Those hosts are Windows only;
the Web UI runs on Windows (WebView2: x64, ARM64 and 32-bit foobar2000) and on macOS (WebKit), from
the same JS Panel component.

On Windows the page is drawn by the Microsoft Edge **WebView2 Runtime**, which Windows 11 and an
up-to-date Windows 10 already have; without it the window says so and links to Microsoft's
installer.

| | |
|:---:|:---:|
| ![Gatefold's Home on macOS, in the Web UI](docs/screenshots/gatefold-home.jpg) | ![Gatefold's Now playing on macOS, its colours taken from the cover](docs/screenshots/gatefold-nowplaying.jpg) |
| Gatefold 2.5 on macOS: Home | Now playing, in the colours of the cover |

**Installing a theme such as Gatefold:**

1. Download the theme's zip. For Gatefold, `gatefold-theme-x.y.z.zip` from its
   [latest release](https://github.com/DEVIROYrus/gatefold-foobar2000/releases/latest).
2. *View › JS Panel › Install Web UI template…* and pick the zip. JS Panel unpacks it into
   `webview-ui/<name>/` in the profile and makes it the template the Web UI loads (an older copy is
   kept as `.<name>.old`).
3. *Preferences › Display*: choose **Web UI (JS Panel)** as the user interface and restart foobar2000.

Choosing the Web UI before any template is installed shows a page with the same *Install a
template* button. A template can also be copied by hand into `webview-ui/<name>/` (its `index.html`
directly inside); with several, *Preferences › Display › JS Panel › Web UI* (or *View › JS Panel ›
Web UI template…*) picks one, and its **Code** tab edits the template's files. Tracks from
foo_navidrome are part of the library (*Navidrome tracks in the library*), or come from the Media
Library itself when it has a `navidrome://` folder (see below).

A template that says it needs Gatefold's component (its `gatefold.json`) gets `window.gf`; any other
gets `window.fb2k`. Playback, playlists and autoplaylists, the queue, the library (albums, search,
folders), artwork, lyrics, tags and embedded covers, titleformat, the main and context menus, output
devices, ReplayGain, DSP presets, advanced preferences, files and dialogs, HTTP, waveforms and decoded
PCM, the live audio for its spectrum, VU meters and *Live spectrum* seek bar, popup windows (Gatefold's mini player) and the window itself (zoom, full screen, always on top)
are there. With Gatefold 2.x the window has no system title bar: Gatefold's own bar moves the window
and a double click on it maximizes it. On Windows its own minimize, maximize and close buttons work
the window; on macOS (where a double click zooms, as *System Settings* says) they're hidden and
macOS's traffic lights sit at its left, centred on its buttons. Gatefold's playback speed works
(0.5× to 2×, keeping the pitch or not): JS Panel adds its own *JS Panel playback speed* to foobar2000's
DSP chain the first time you change it. Its tray icon and menu work too, and so does hiding the window
there when it's minimized or closed (on macOS the icon sits in the menu bar), along with its progress on
the taskbar button (the Dock icon on macOS), Gatefold's buttons in the taskbar
thumbnail (Windows), the Mica and acrylic backdrops (Windows 11; a translucent window on macOS),
foobar2000's own keyboard shortcuts while the page has the focus, and its *Exit* and *Restart*. What
only Gatefold's or foo_ui_webview2's Windows components do answers `UNSUPPORTED` / `NOT_SUPPORTED`,
and the themes hide it: updating the component itself, importing Gatefold 1.x's data. Gatefold 2.x's own *Update* still
works: it downloads the new release, checks it, and JS Panel puts it in place of the template
(the previous version is kept for its *Roll back*). Gatefold 2.6's playlist editing works too: replacing a
playlist in one step, undoing a removal, and putting tracks whose files moved back in their playlists. When the library changes (new or removed files, edited tags, play counts, the Navidrome library arriving), Gatefold 2.x gets only the tracks that changed instead of reading the whole library again. Gatefold's equalizer works too, graphic (10 bands) and parametric (bells, shelves, low and high cuts, auto gain): JS Panel adds its own *JS Panel equalizer* to foobar2000's DSP chain the first time you switch it on, and while it's off it leaves the sound untouched. On a laptop Gatefold also learns when you're on battery or in Low Power Mode / battery saver, and slows its animations down as it does on Windows. A theme can check `fb2k.platform` /
`gf.info.platform` (`'windows'` or `'macos'`); `<html>` gets the `platform-windows` or `platform-mac`
class. The theme's own files
(`storage.*` in Gatefold) live in `foo_js_panel/web-data/<template>/` in the profile. On Windows
F12 (or *Inspect* in the page's context menu) opens the WebView2 developer tools, on macOS Safari's
*Develop* menu inspects the page; its console messages, errors and calls to methods the Web UI lacks
go to `foo_js_panel.log` (INFO with *Verbose logging*).

The page is served from a web address, as YouTube's embedded player requires (it refuses a page
without one with error 153, *Video player configuration error*), so Gatefold's YouTube view plays
videos. On Windows that's `https://foo-ui-webview2.local/`, the same address foo_ui_webview2 uses,
answered inside WebView2. On macOS WebKit can't answer an `https` address itself, so while the Web UI
is open JS Panel serves the template on `http://127.0.0.1:41790/` (the next free port up to 41799),
only to its own window: every request must carry a cookie with a token made at each start, and
anything else gets *403*. The server stops with the Web UI's last window. The page's saved settings
(`localStorage`) are copied once from the old `webui://app` address; the file
`foo_js_panel/webui-origin-migrated` in the profile marks that it's done.

**Web Panel:** the same template can also be one panel of a layout instead of the whole window: add
the *Web Panel* element in the Default UI or Columns UI layout editor, or `$panel(<name>,Web Panel,…)`
in a Panels UI skin, with any user interface. A template sees `window.getMode()` answer `panel` and
the window calls (minimize, maximize, full screen, frame) do nothing there.

With *Reload scripts when their files change* on, the Web UI and its panels reload when a file of the
template changes, so a template can be edited in any editor. On macOS ⌘ shortcuts reach the page as
Ctrl ones (`ctrlKey` is set), as templates written for Windows expect. Gatefold's `tags.write` writes
ReplayGain values (`replayGain`) and clears them (`clearReplayGain`); a `RATING` written to a Navidrome
track goes to the server through foo_navidrome. The template's files carry an `ETag`, so the page
revalidates them instead of downloading them again at every start, and the log says how long the page
took to load (`page loaded in … ms: N files (M unchanged)`).

**Caches:** decoded waveforms (`utils.GetWaveformAsync`, `GetWaveformAsyncV2` and the Web UI's
waveform calls) are kept in `foo_js_panel/cache/waveforms` (2000 tracks), so a track is decoded once;
a file that changes is decoded again. The Web UI decodes one waveform per window at a time: asking for
another track's cancels the one still decoding (with a streamed track, that's a whole download that
would compete with playback), and two requests for the same track share one decode. Album art of
streamed tracks (Navidrome) is kept, already resized, in `foo_js_panel/cache/art` for a week. Plain GET requests from `fetch`, XMLHTTP,
`utils.HTTPRequestAsync` and the Web UI's `net.fetch` whose answer allows caching (`Cache-Control:
max-age`, `Expires`; not `no-store`, `no-cache`, cookies or authorization) are answered from
`foo_js_panel/cache/http` until they expire. These folders can be deleted at any time.

## Columns UI themes (Eole and others)

Themes made for Columns UI + Spider Monkey Panel ship a layout export, a `.fcl` file. Panels UI
turns one into a skin whose panels are JS Panels: **View › Panels UI › Import Columns UI layout…**
(Panels UI 1.20 or later). Its README's
[Importing a Columns UI layout](https://github.com/santiagorod92/foo_ui_panels#importing-a-columns-ui-layout)
lists what's converted. Third-party themes aren't included here: you download your own copy.

### Other authors' themes and scripts

`make themes-check` (macOS) fetches the themes listed in `tests/themes.tsv`, each at a fixed
commit, and runs every one of their panels in the engine, offline and sandboxed. It saves a
picture of each panel and `build/themes/report.md`, with the panels that load and paint and the
API names they use that JS Panel doesn't have yet. As of this release:

| Theme | Author | Panels | Notes |
|---|---|---|---|
| [Georgia-ReBORN](https://github.com/TT-ReBORN/Georgia-ReBORN) | TT | 1/1 | Its Audio Wizard peak meter reads what's playing (the waveform and full-track analysis stay empty). *Install from the author* sets it up with its fonts; on macOS its fonts are found by the names Windows uses for them. Its cache folders are made where it expects them on macOS too (its file name cleaner is patched in memory, see below). |
| [CaTRoX (QWR)](https://github.com/TheQwertiest/CaTRoX_QWR) | TheQwertiest | 16/16 | SMP 1.6 packages; Panels UI's *Import Columns UI layout…* on its `layout/theme.fcl` installs them, copies its fonts to the folder below and builds the skin, on macOS and Windows. |
| [Library Tree](https://github.com/regorxxx/Library-Tree-SMP) | regorxxx (after Wil-B) | 1/1 | regorxxx's maintained version, with many fixes over Wil-B's original. Its fonts (Font Awesome 4, EmojiTwo) load through `utils.LoadFont`, and *Install from the author* puts them in place. Its host check is patched in memory so it doesn't ask for Spider Monkey Panel 1.6.1 / JSplitter (also in Playlist Manager and World Map). |
| [Biography](https://hydrogenaudio.org/index.php/topic,112914.msg1086723.html#msg1086723) | Wil-B, maintained by regorxxx | 1/1 | Use regorxxx's current release from that Hydrogenaudio post: [Wil-B's original](https://github.com/Wil-B/Biography) (what's checked here, at a fixed commit) no longer downloads with today's sites and can crash foobar2000 under every host. |
| [Find & Play](https://github.com/Wil-B/Find-and-Play) | Wil-B | 1/1 | |
| [Spider Monkey Panel samples](https://github.com/TheQwertiest/foo_spider_monkey_panel/tree/master/component/samples) | TheQwertiest, marc2003 and others | 23/23 | `basic`, JS Smooth (Browser, Playlist, Playlist Manager) and JSPlaylist. |
| [DarkOneJSP3](https://github.com/Pav-Osmolski/DarkOneJSP3) | Pav-Osmolski (after tedGo) | 6/6 | JScript Panel 3. Copy its `user-components-x64/foo_jscript_panel3` folder's `helpers.txt` and `samples` into `<profile>/foo_js_panel/jsp3/`. |
| [Cadence](https://github.com/firenev22/cadence-foobar2000) | firenev22 | 1/1 | JScript Panel 3, one panel; use `panels/cadence-relative.stub.txt` with the theme in `<profile>/Cadence`. |
| [JSP3 scripts](https://github.com/dertex909/foobar2000-Jscript-Panel-3-scripts) | dertex909 | 3/3 | Buttons, output switcher, VU meter. |
| [Playlist Manager](https://github.com/regorxxx/Playlist-Manager-SMP) | regorxxx | 1/1 | Uses Spider Monkey Panel's `docs` files (built in) and JSplitter's extras (`utils.LoadFont`, `MD5`, `GetFolderSizeAsync`…); a few calls it checks for first (`fb.AddLocationsAsync`, `utils.RunCmdAsync`…) aren't there yet and it falls back. |
| [World Map](https://github.com/regorxxx/World-Map-SMP) | regorxxx | 1/1 | Same helpers as Playlist Manager. |
| [JSP3 contributions](https://github.com/ZoeySamples/foobar2000-JScriptPanel3-contributions) | ZoeySamples | 1/1 | Volume slider; the lyrics widget runs once its support files are in `jsp3/custom/`. The other widgets load icons from paths you edit in the script first. |

Like Eole's, Georgia-ReBORN's files are adapted in memory as they're read (nothing is written to
disk): its `CleanFilePath` only split paths at `\` and turned `/` into `_`, so on macOS its cache
landed in a flat `_Users_…` file; JS Panel makes it split at both.

`make mac-vm-catrox` and `make win11-arm-catrox ARCH=…` import CaTRoX into the test VMs'
foobar2000 through Panels UI and check its panels, fonts and log (after `make themes-check
THEMES=catrox`, which fetches it).

### Running the Eole theme

[Eole](https://github.com/Ottodix/Eole-foobar-theme) runs this way on Windows and macOS, with your
[Navidrome](https://www.navidrome.org/) server as the library if foo_navidrome is installed.

**You need:** foobar2000 v2, JS Panel, [Panels UI](https://github.com/santiagorod92/foo_ui_panels)
as the user interface and Eole itself. Optional:
[foo_navidrome](https://github.com/santiagorod92/foo_navidrome) 1.38 or later for the server's
tracks, ratings and artist photos. Columns UI, Spider Monkey Panel and Eole's other components
aren't needed.

1. **Install the components:** JS Panel and
   [Panels UI](https://github.com/santiagorod92/foo_ui_panels/releases/latest) (and foo_navidrome
   if you want it): double-click each `.fb2k-component` and restart foobar2000. Then
   *Preferences › Display › User interface module* → **Panels UI (reborn)** and restart
   foobar2000 again (close the layout wizard if it opens).
2. **Get Eole:** download it from its GitHub page (green *Code* button › *Download ZIP*) and
   unzip it anywhere.
3. **Import it:** *View › Panels UI › Import Columns UI layout…* and pick
   `themes/eole/columnsUI_eole.fcl` in the unzipped folder (the `.fcl` file is the layout Eole
   exported from Columns UI). Eole's `themes` and `wsh-data` folders are copied into your
   foobar2000 profile folder, the **Eole** skin is written and Panels UI switches to it.
4. **Set it up:**
   - **Dark theme:** Eole's ☰ menu (top left) › *Dark theme*, once in each view (Library,
     Playlists, Now playing…). If a panel shown later (such as the Library Tree) is still light,
     toggle it off and on while that panel is visible.
   - **Navidrome library:** on by default (*View › JS Panel › Navidrome tracks in the library*):
     the server's tracks join the Media Library in the filters, the Library Tree and the album
     browser. The first start after foobar2000 opens takes a moment while the list loads. With
     foobar2000 2.26.4 or newer, the server can instead be a Media Library folder (foo_navidrome
     1.50 or newer, the Media Library's network location dialog with a `navidrome://` address): when the library has one, `fb.GetLibraryItems()` and the templates use only the
     library's copy and JS Panel doesn't add the server's tracks a second time, so every song
     shows up once.
   - **Title bar:** Eole hides the system title bar and draws its own (drag it to move the window,
     double-click to maximize).
   - **Library filter:** the arrow next to *Genres* switches between Genres, Artists, Albums and
     the Library Tree. In Artists, the photos come from the Biography's cache and, for artists
     it hasn't seen yet, from Navidrome. The Library Tree's arrow menu picks its view (by folder,
     artist, album artist, album, genre, year).
   - **Tracklist background:** the tracks shown under an album take their colour from the cover,
     so a light cover gives a light list. Right-click the album browser › *Tracklist ›
     Background › Transparent background* keeps the theme's own colour.
   - **Biography:** last.fm, Wikipedia and AllMusic text, with photos from last.fm and
     Navidrome. On macOS last.fm's pages may answer foobar2000 with a JavaScript check instead
     (seen in testing; Windows got them), and then the Wikipedia text and the Navidrome photos
     still show.

Eole's view buttons (Library, Playlists, Now playing, Visualization, mini player) and its ☰ ›
*Skin settings › Panel layout* options switch the layout as on Columns UI. Eole's lyrics (ESLyric)
and spectrum (Shpeck) components don't exist on macOS, so the Now playing view's lyrics are Panels
UI's *Lyric Show* and the Visualization view is Panels UI's *Spectrum*.

JS Panel adapts Eole's own files as it loads them, without changing them on disk: `navidrome://`
tracks can be rated like local files, the Biography's and the Artists filter's photos also come
from Navidrome, and Enter in the Library Tree replaces the playlist with the selection and plays
it.

To update Eole, unzip the new version and import it again; your settings stay in
`PROFILE/foo_js_panel/properties/` (`PROFILE` is the foobar2000 profile folder). A skin built by
the Python scripts of JS Panel 1.1 and 1.2 names its panel scripts differently, so its panels start from
Eole's saved settings after the first import.

## JScript Panel 3 scripts

A script written for JScript Panel 3 runs with a compatibility layer over the same engine. It's
picked when the script's `// ==PREPROCESSOR==` header imports `lodash` or a JScript Panel 3 file, or
when it calls JScript Panel 3-only drawing (`gr.WriteText`, `FillRectangle`…):
- The header's `@name`, `@author` and `@version` are `window.Name` and `window.ScriptInfo`'s, for
  Spider Monkey Panel scripts too.
- `@import` lines load before the script: `lodash` is built in (3.10.1, the API JScript Panel 3
  scripts are written for, plus its `nest`), `%fb2k_component_path%`
  is `<profile>/foo_js_panel/jsp3/` and `%fb2k_profile_path%` the profile folder. JScript Panel 3's
  own `helpers.txt` and `samples` folder aren't included: copy them there from its
  `.fb2k-component` (it's a zip) to run scripts that import them. An import of
  `%fb2k_component_path%samples\js\lodash.min.js` gets the built-in lodash, whatever copy is there.
- Names are found whatever their case, as JScript Panel 3 found them (`window.repaint()`,
  `gr.fillrectangle`), for reading and for setting.
- `gr`: `Clear`, `FillRectangle`, `DrawRectangle`, `Fill/DrawRoundedRectangle`, `Fill/DrawEllipse`
  (centre and radii), `DrawImage`/`DrawBitmap` (opacity 0–1), `DrawImageWithMask`, `WriteText`,
  `WriteText2`, `WriteTextSimple`, `WriteTextLayout` with JSON font strings and the DirectWrite
  alignment, wrapping and trimming values; see below for `$rgb` and gradients.
- `window.GetFontDUI/CUI` return font strings; `IsDefaultUI`, `DPI`, `SetSelection`,
  `SetPlaylistTracking`, `SetPlaylistSelectionTracking`. `DPI` is 96 unless *View › JS Panel ›
  Scale scripts with the display DPI* is on (off by default): on Windows it then reports the
  display's DPI (168 at 175 %), so scripts that size their fonts with it look the same at any
  scaling, as in JScript Panel 3. The same setting applies to the `AppliedDPI` value
  `WScript.Shell.RegRead` answers. On macOS it stays 96: panels draw in points there.
- `utils`: `CalcTextWidth`, `CalcTextWidth2`, `CreateTextLayout(2)`, `InputBox`, `TextBox`,
  `ColourPicker(default)`, `MessageBox`, `Run`, `ReadUTF8`, `ListFiles`/`ListFolders` (`.toArray()`),
  `IsFolder`, `CreateFolder`, `RemovePath`, `RemoveFolderRecursive`, `RenamePath`, `CopyFile`,
  `GetLastModified`, `Get/SetClipboardText`, `Now`, `TimestampToDateString`,
  `DateStringToTimestamp`, `ReplaceIllegalChars`, `ConvertToAscii`, `HashString`, `LoadImage`,
  `LoadImageAsync`, `HTTPRequestAsync` (`on_http_request_done`), `DownloadFileAsync`, `DownloadImageAsync`.
- `fb`: `ComponentPath` (the folder above), `VersionString`, `CustomVolume`, `CheckComponent`;
  `GetAudioChunk(duration, offset)` (the playing audio: `ChannelCount`, `ChannelConfig`, `SampleRate`,
  `SampleCount`, `Data`; `null` while nothing plays); `GetAlbumArtStub(art_id)` is foobar2000's stub image for that kind (*Preferences › Display › Album art*), `null` when none is set.
- `plman`: `GetPlaylistItemCount`, `FindPlaylist`, `GetPlaylistSelectedIndexes`, `InvertSelection`,
  `RemovePlaylists`, `GetPlaybackOrders`, the lock-mask functions, `SelectQueryItems`,
  `SortPlaylistsByName`, `MovePlaylistSelectionV2`, `GetGUID(p)` / `FindByGUID(guid)` (-1 when there's
  none), the playlist recycler (`RecyclerCount`,
  `GetRecyclerName`, `GetRecyclerItems`, `RecyclerRestore`, `RecyclerPurge`).
- Handles and lists: `GetAlbumArt`/`GetAlbumArtAsync`/`GetAlbumArtThumbAsync`/`GetAlbumArtEmbedded`,
  `IsInLibrary`, `AddItem(s)`, `GetItem`, `InsertItem(s)`, `RemoveByIdx`, `Reverse`, `Randomise`,
  `SortByPath`…; images' `CreateBitmap`, `FlipRotate` and `Path` (the file an image was loaded from:
  the album art file, the track itself for embedded art, empty for an image made in the script).

Every sample of JScript Panel 3.8.5 loads and paints, album art included
(`make jsp3-check JSP3=<unzipped component>`).
Its buttons use Segoe Fluent Icons, which ships with Windows 11 only: on macOS, Panels UI's canvas draws
the icons the samples use (playback, rating, hearts, check boxes, chevrons, menu, volume, playback orders…)
as the matching Unicode symbols.
`PushLayer`/`PopLayer` clip; linear gradient brushes fill rectangles (other shapes and radial
brushes use the blend of their first and last stops); `$rgb` codes, `$font` codes and colour-range
arrays colour single-line text (wrapped text draws in one colour).

## WSH Panel Mod scripts

Scripts written for WSH Panel Mod (and WSH Panel Mod Plus), the panel most Columns UI themes from
before Spider Monkey Panel were made for, run with their own compatibility layer. It's picked when
the `// ==PREPROCESSOR==` header has a `@feature` line, or when the script uses a name only WSH Panel
Mod had (`window.GetColorCUI`, `CollectGarbage()`, `new VBArray`, `.toArray()`, `on_timer`
timer objects, `WatchMetadb`, `BoxBlur`, `fb.PlaybackOrder`, `fb.trace`…):
- Names are found whatever their case, as JScript found them (`fb.PlayBackOrder`,
  `gr.gdidrawtext`), for reading and for setting.
- `@import` lines load before the script, with `%fb2k_path%`, `%fb2k_component_path%` and
  `%fb2k_profile_path%`.
- JScript's globals: `CollectGarbage()`, `VBArray` (`toArray`, `getItem`, `ubound`…), `Enumerator`
  (over arrays, `FileSystemObject` collections and handle lists), `ScriptEngine()`; arrays answer
  `.toArray()`.
- The American spellings: `window.GetColorCUI` / `GetColorDUI`, `utils.GetSysColor`,
  `on_colors_changed()`, images' `GetColorScheme`.
- `window.CreateTimerInterval` / `CreateTimerTimeout` → a timer with `ID` and `Dispose()`, sent to
  `on_timer(id)` until `window.KillTimer(timer)`.
- `@feature "v1.4"` behaves as in WSH Panel Mod: without it, `on_selection_changed(handle)` gets
  the selected track, and a script that calls `window.WatchMetadb(handle)` only hears
  `on_metadb_changed(handle, fromhook)` for that track.
- The playlist functions WSH Panel Mod kept on `fb` (`fb.PlaylistCount`, `ActivePlaylist`,
  `GetPlaylistName`, `CreatePlaylist`…), `plman.GetPlaybackQueueCount`, `IsPlaybackQueueActive`,
  `GetPlaylistFocusItemHandle`, `InsertPlaylistItemsFilter` (skips tracks already in the playlist).
- `gdi.CreateStyleTextRender()`: outlined text draws a ring of copies under the text, glowing
  text a blurred halo, shadows a solid copy at the offset. Fonts' `Height`, `MeasureString`'s lowercase
  `x`, `y`, `lines`, `chars`, images' `BoxBlur` (a stack blur), `utils.PathWildcardMatch`, and
  `Dispose()` on fonts, lists, title formats and the tooltip.
- Not there: VBScript, `window.GetBackgroundImage()` (pseudo-transparency; it answers `null`, use
  a see-through Panels UI panel instead), `utils.GetAlbumArt(rawpath)` and
  `GetAlbumArtEmbedded(rawpath)` (they answer `null`; `GetAlbumArtV2` and `GetAlbumArtAsync`
  work), tooltip custom painting, themed progress bars and buttons (`CreateThemeManager` only draws
  tree expand glyphs).

The 24 samples that came with WSH Panel Mod 1.5.6 load and paint, except `Preprocessor`, which
imports a file it asks you to copy next to `foobar2000.exe` first.

## What's implemented

| Object | Members |
|---|---|
| callbacks | `on_paint(gr)`, `on_size(w, h)`, `on_key_down(vkey)` (Windows virtual-key codes on both platforms, punctuation as `VK_OEM_*` and the keypad's operators as `VK_ADD` etc. included; return `true` when handled, other keys go on to foobar2000's shortcuts), `on_get_album_art_done(handle, art_id, image, path)` (`path`: the album art file, or the track for embedded art), `on_library_items_added / removed / changed(handles)`, `on_mouse_move / lbtn_down / lbtn_up / lbtn_dblclk / rbtn_down / rbtn_up / rbtn_dblclk (x, y, mask)` (return `true` from `on_mouse_rbtn_up` to skip the default menu), `on_mouse_mbtn_down / mbtn_up / mbtn_dblclk (x, y, mask)`, `on_mouse_leave()`, `on_mouse_wheel(step)` (whole notches; on Windows a touchpad's or smooth-scroll mouse's small movements add up to a step), `on_mouse_wheel_h(step)` (horizontal: a tilt wheel, or a sideways trackpad swipe on macOS; positive is right), `on_playback_queue_changed(origin)` (0 added, 1 removed, 2 playback advanced), `on_key_up(vkey)` (on macOS also for keys let go while ⌘ is held, which AppKit doesn't deliver to views), `on_char(codepoint)` (WM_CHAR codes on both platforms: Backspace 8, Enter 13, Esc 27), `on_focus(is_focused)` (on macOS also when the panel's window stops or starts being the key window, such as switching to another app and back, as Windows does), `on_playback_starting(cmd, paused)`, `on_playback_new_track(handle)`, `on_playback_stop(reason)`, `on_playback_pause(state)`, `on_playback_time(time)`, `on_playback_seek(time)`, `on_playback_edited(handle)`, `on_playback_dynamic_info()`, `on_playback_dynamic_info_track()`, `on_volume_change(db)`, `on_playlist_switch()`, `on_playlists_changed()`, `on_playlist_items_added(p)`, `on_playlist_items_removed(p, new_count)`, `on_playlist_items_reordered(p)`, `on_playlist_items_selection_change()`, `on_item_focus_change(p, from, to)`, `on_playlist_item_ensure_visible(p, i)`, `on_playback_order_changed(order)`, `on_metadb_changed(handles, fromhook)`, `on_notify_data(name, info)`, `on_load_image_done(task_id, image, path)`, `on_selection_changed()`, `on_always_on_top_changed(state)`, `on_playlist_stop_after_current_changed(state)`, `on_cursor_follow_playback_changed(state)`, `on_playback_follow_cursor_changed(state)`, `on_replaygain_mode_changed(mode)`, `on_output_device_changed()`, `on_dsp_preset_changed()`, `on_main_menu(index)` (*View › JS Panel › Script commands › Script command 1–10*), `on_main_menu_dynamic(id)` (a command the panel added with `fb.RegisterMainMenuCommand`), `on_colours_changed()`, `on_font_changed()` (also when macOS switches between light and dark), `on_drag_enter / on_drag_over / on_drag_drop(action, x, y, mask)`, `on_drag_leave()` (`action`: `Effect` (1 copy, 2 move, 4 link; 0 refuses), `Playlist`, `Base`, `ToSelect`, `Text`; when `on_drag_drop` leaves an effect and a playlist, the dropped tracks or files are inserted there at `Base`; with `ToSelect` they're selected and that playlist becomes the active one, focused on the first of them), `on_script_unload()` |
| `gr` | `FillSolidRect`, `DrawRect`, `DrawLine`, `FillRoundRect(x, y, w, h, arc_w, arc_h, colour)` (arcs are radii), `FillEllipse`, `FillPolygon(colour, mode, points)`, `DrawEllipse`, `DrawRoundRect`, `DrawPolygon(colour, line_width, points)` (points as `[x0, y0, x1, y1, …]` or `[[x, y], …]`), `FillGradRect`, `DrawString` (StringFormat flags; wrapped text is centred or bottom-aligned too, as GDI+ does), `GdiDrawText` (`DT_*` flags; with `DT_CALCRECT` the box grows to the text, top, centre or bottom aligned, as SMP does; returns `[left, top, right, bottom, characters]`, the box it drew in), `CalcTextWidth`, `CalcTextHeight`, `MeasureString` → `{ X, Y, Width, Height, Lines, Chars }`, `EstimateLineWrap(text, font, width)` → `[line, width, …]`, `DrawImage(img, dx, dy, dw, dh, sx, sy, sw, sh, angle, alpha)`, `GdiDrawBitmap`, `GdiAlphaBlend`; `SetSmoothingMode`, `SetTextRenderingHint`, `SetInterpolationMode` are accepted. Colours with alpha work for every shape and `DrawString` (`GdiDrawText` ignores alpha, as in SMP). The `gr` from `on_paint` only works inside it; one from `GetGraphics` until `ReleaseGraphics` |
| `gdi` | `Font(name, pxSize, style)` → `Name`, `Size`, `Style`, `Height`; `Image(path)` (relative to the script's folder), `CreateImage(w, h)` (transparent), `LoadImageAsync(window_id, path)` → task id, then `on_load_image_done`; `LoadImageAsyncV2(window_id, path)` → Promise of the image |
| `GdiBitmap` | `Width`, `Height`, `GetGraphics()` / `ReleaseGraphics(gr)` (or `ReleaseGraphics()`, as in JScript Panel 3), `Clone(x, y, w, h)`, `Resize(w, h, mode)` (5 = nearest neighbour), `RotateFlip(mode)` (GDI+ `RotateFlipType`), `ApplyMask(mask)` (white = transparent, same size), `ApplyAlpha(alpha)`, `InvertColours()`, `StackBlur(radius)`, `GetColourScheme(count)`, `GetColourSchemeJSON(count)`, `CreateRawBitmap()`, `SaveAs(path)` (PNG), `Dispose()` |
| `utils` | `IsKeyPressed(vk)` (on macOS ⌘ counts as `VK_CONTROL`, and is also `VK_LWIN`/`VK_RWIN` (91/92), so `IsKeyPressed(17) && !IsKeyPressed(91)` is ⌃), `GetAlbumArtAsync(window.ID, handle, art_id)` (0 front, 1 back, 2 disc, 3 icon, 4 artist; the now-playing track's front cover comes from foobar2000's shared loader, so Navidrome tracks get theirs), `CheckComponent(name, is_dll = true)`, `CheckFont(name)` (whether the face draws as itself; on macOS the Windows UI faces count, see below), `FileTest(path, 'e' / 's' / 'd' / 'split')`, `IsFile`, `IsDirectory`, `FileExists`, `GetFileSize`, `ReadTextFile`, `WriteTextFile`, `ReadINI(path, section, key, default)` / `WriteINI(path, section, key, value)` (on every platform, same rules as Windows: case-insensitive names, quotes dropped, the file's line endings kept), `GetPackageInfo(id)` → `{ Version, Directories: { Root, Assets, Scripts, Storage } }` or `null` and `GetPackagePath(id)` (throws when missing) for Spider Monkey Panel 1.6 packages in `<profile>/foo_js_panel/packages/<id>/` or `<profile>/foo_spider_monkey_panel/packages/<id>/` (a package's `main.js` picked as the panel's script, or included by it, sets `window.ScriptInfo.PackageId`), `Glob(pattern, exc_mask, inc_mask)`, `SplitFilePath`, `FormatDuration`, `FormatFileSize`, `GetSystemMetrics(index)` (Windows' own values; on macOS the screen size for `SM_CXSCREEN`/`SM_CYSCREEN` and Windows' standard sizes for the rest: scroll bars 17, caption 23, icons 32/16), `GetSysColour(index)` (Windows `COLOR_*`; the matching system colours on macOS), `ColourPicker(window_id, default)` (the system colour dialog; Cancel, or closing the macOS panel without a change, keeps `default`), `DetectCharset(path)` (65001 UTF-8, 1200/1201 UTF-16, 1252 otherwise, 0 when the file is missing), `MapString(text, lcid, flags)` (`LCMAP_LOWERCASE`, `UPPERCASE`, `HIRAGANA`, `KATAKANA`, `HALFWIDTH`, `FULLWIDTH`; `SIMPLIFIED_CHINESE` and `TRADITIONAL_CHINESE` through the system's own conversion), `InputBox(window_id, prompt, caption, def, error_on_cancel)`, `GetAlbumArtV2(handle, art_id)` (synchronous), `GetAlbumArtAsyncV2(window_id, handle, art_id)` → Promise of `{ image, path }`, `GetWaveformAsync(handle, points = 2048, start = 0, duration = 0, on_progress)` → Promise of a `Float32Array` of `points` values from 0 to 1, as in JSplitter: each point is the average of the peaks of its (up to 8) windows, all channels, not normalised; `start`/`duration` in seconds pick a range (`duration` 0 = to the end, required when the track has no length; a `start` past the end gives zeros); `on_progress(values, start_index)` gets the points as they're decoded and returning `false` cancels (the Promise is rejected); the track is decoded on a background thread and the Promise is rejected when it can't be. `GetWaveformAsyncV2(…)` takes the same arguments and gives `{ peaks, rms }` (two `Float32Array`s: each point's highest peak and its RMS; `on_progress` gets the same shape), `GetClipboardText()` / `SetClipboardText(text)`, `CreateFolder(path)`, `RenamePath(from, to)`, `Version` (`"1.6.1"`, the SMP version scripts check), `ShowHtmlDialog(id, code_or_file_url, { width, height, x, y, center, resizable, scroll, context_menu, selection, data })`: a real HTML window, modal (Windows: the Internet Explorer engine SMP used; macOS: WebKit); the page reads `data` as `window.external.dialogArguments` (`.toArray()` works) and calling a function in it runs the script's callback; where no engine answers (Wine without Gecko), a dialog that only shows text and buttons becomes a native message box and its callback gets the same answer, and one with a form is answered Cancel (and logged); and the JSplitter extras regorxxx's scripts check for: `LoadFont(path)` (registers a font file for this foobar2000 session, relative to the script's folder, and returns its family names, or `null`), `MD5(text)`, `CRC32(text, encode_utf8 = true)`, `GetFolderSizeAsync(window_id, path)` → task id, then `on_get_folder_size_done(task_id, ok, bytes, error)`, `GetFolderSizeAsyncV2(path)` → Promise of the size in bytes (subfolders included, symbolic links not followed), `IsOS64Bit` |
| handles | `fb.GetNowPlaying()`, `fb.GetLibraryItems()`, `fb.CreateHandleList()`; `FbMetadbHandle`: `Path` (as shown, `C:\Music\a.flac`), `RawPath` (foobar2000's, `file://C:\Music\a.flac`), `Length`, `FileSize`, `Compare(h)`, `GetFileInfo()` → `MetaCount`, `MetaFind`, `MetaName`, `MetaValue`, `MetaValueCount`, `InfoCount`, `InfoFind`, `InfoName`, `InfoValue`; `FbMetadbHandleList`: `Count`, `Item(i)`, `Add`, `AddRange`, `Insert`, `InsertRange`, `Find`, `BSearch`, `Remove`, `RemoveById`, `RemoveRange`, `RemoveAll`, `MakeIntersection`, `MakeUnion`, `MakeDifference`, `OrderByFormat(tf, dir)`, `OrderByPath`, `OrderByRelativePath`, `Sort`, `GetLibraryRelativePaths`, `CalcTotalDuration`, `CalcTotalSize`, `Clone`, `Convert()` |
| `plman` | `PlaylistCount`, `ActivePlaylist` (get/set), `PlayingPlaylist`, `GetPlaylistName`, `FindOrCreatePlaylist(name, unlocked)`, `FindPlaylist(name)` (-1 when there's none), `ClearPlaylist`, `InsertPlaylistItems(p, base, handles, select)`, `AddLocations(p, paths, select)` (files, folders or URLs, added at the end once foobar2000 has read them), the playback queue: `AddItemToPlaybackQueue(handle)`, `AddPlaylistItemToPlaybackQueue(p, i)`, `GetPlaybackQueueHandles()`, `GetPlaybackQueueContents()` (`{ Handle, PlaylistIndex, PlaylistItemIndex }`, -1 for a track queued outside a playlist), `FindPlaybackQueueItemIndex(handle, p, i)`, `RemoveItemFromPlaybackQueue(index)`, `RemoveItemsFromPlaybackQueue(indices)`, `FlushPlaybackQueue()`, `ExecutePlaylistDefaultAction(p, i)`, `PlaylistItemCount`, `GetPlaylistItems`, `GetPlaylistSelectedItems`, `IsPlaylistItemSelected`, `SetPlaylistSelection(p, indexes, state)`, `SetPlaylistSelectionSingle`, `ClearPlaylistSelection`, `RemovePlaylistSelection(p, crop)`, `MovePlaylistSelection`, `GetPlaylistFocusItemIndex`, `SetPlaylistFocusItem`, `SetPlaylistFocusItemByHandle`, `EnsurePlaylistItemVisible`, `CreatePlaylist`, `DuplicatePlaylist`, `RemovePlaylist`, `RemovePlaylistSwitch`, `RenamePlaylist`, `MovePlaylist`, `IsAutoPlaylist`, `IsPlaylistLocked`, `GetPlaylistLockedActions(p)` / `SetPlaylistLockedActions(p, actions)` (`AddItems`, `RemoveItems`, `ReorderItems`, `ReplaceItems`, `RenamePlaylist`, `RemovePlaylist`, `ExecuteDefaultAction`; `[]` unlocks; a playlist another component locked can't be changed), `GetPlaylistLockName(p)`, `CreateAutoPlaylist`, `ShowAutoPlaylistUI`, `PlaybackOrder` (get/set), `GetPlayingItemLocation()`, `SortByFormat`, `SortByFormatV2(p, pattern, dir)`, `UndoBackup`, `AddItemToPlaybackQueue`, `AddPlaylistItemToPlaybackQueue`, `FlushPlaybackQueue`, `GetPlaybackQueueHandles` |
| `fb` | `TitleFormat(expr).Eval()` (now playing, else the focused track), `.EvalWithMetadb(h)`, `.EvalWithMetadbs(list)` (an array), `IsPlaying`, `IsPaused`, `PlaybackTime` (set it to seek), `PlaybackLength`, `Play`, `Pause`, `PlayOrPause`, `Stop`, `Next`, `Prev`, `Random`, `trace`, `ProfilePath`, `ComponentPath`, `FoobarPath`, `Version`, `Volume` (get/set, dB), `VolumeUp`, `VolumeDown`, `VolumeMute`, `StopAfterCurrent`, `CursorFollowPlayback`, `PlaybackFollowCursor`, `AlwaysOnTop` (get/set; on macOS, where foobar2000 has no such setting, it floats the main window), `ReplaygainMode` (get/set, 0 none, 1 track, 2 album, 3 by playback order), `GetOutputDevices()` / `GetDSPPresets()` (JSON, as in SMP), `SetOutputDevice(output_id, device_id)`, `SetDSPPreset(index)`, `ShowLibrarySearchUI(query)`, `DoDragDrop(window_id, handles, effects, options)` (drags the tracks to any panel or app that takes them and returns the effect the drop used, 0 when it was cancelled), `CopyHandleListToClipboard(handles)`, `CheckClipboardContents()`, `GetClipboardContents(window_id)` (tracks copied in foobar2000 or JS Panel, or files), `RunMainMenuCommand('Playback/Stop')` (also commands other components add to a menu on the fly), `RegisterMainMenuCommand(id, name, description)` / `UnregisterMainMenuCommand(id)` (adds the command to *View › JS Panel › Panel commands › <panel name>*, where it can also get a keyboard shortcut; choosing it calls `on_main_menu_dynamic(id)`; the list is the panel's own and goes with a reload, as in SMP 1.6), `IsMainMenuCommandChecked(path)`, `RunContextCommand(path)`, `RunContextCommandWithMetadb(path, handles)`, `ShowPopupMessage`, `AddFiles`, `AddDirectory`, `ClearPlaylist`, `LoadPlaylist`, `SavePlaylist`, `ShowConsole`, `ShowPreferences` (their main menu commands), `GetSelectionType()` (what the current selection is, as in SMP: 1 playlist selection, 2 active playlist, 3 playlist manager, 4 now playing, 5 keyboard shortcut list, 6 media library viewer, 0 otherwise), `AcquireUiSelectionHolder()` → `SetSelection(handles)`, `SetPlaylistSelectionTracking()`, `SetPlaylistTracking()`, `Dispose()`; `GetSelection()`, `GetSelections()`, `CreateContextMenuManager()` → `InitContext(handles)`, `InitContextPlaylist()`, `InitNowPlaying()`, `BuildMenu(menu, base_id, max_id)`, `ExecuteByID(id)`; `CreateMainMenuManager()` → `Init('File' / 'Edit' / 'View' / 'Playback' / 'Library' / 'Help')`, `BuildMenu(menu, base_id, count)`, `ExecuteByID(id)`; `GetFocusItem`, `GetQueryItems(handles, query)`, `IsMetadbInMediaLibrary`, `IsLibraryEnabled()` (true when foobar2000's media library has folders, or foo_navidrome feeds it), `GetLibraryRelativePath` (with `\` separators on macOS too; foo_navidrome tracks get `Album artist\Album\NN - Title`), `CreateProfiler`, `Exit` |
| `window` | `ID`, `Width`, `Height`, `Repaint`, `RepaintRect`, `SetInterval`, `SetTimeout`, `ClearInterval`, `ClearTimeout`, `GetProperty(name, default)` / `SetProperty(name, value)` (kept per script in `<profile>/foo_js_panel/properties/`), `NotifyOthers(name, info)` (every other JS Panel gets `on_notify_data`, `info` copied as JSON), `Reload`, `EditScript`, `ShowConfigure`, `DefineScript` / `DefinePanel`, `ScriptInfo` (`Name`, `Author`, `Version`, `PackageId`, and JSplitter's `Path`: the main script's file), `Parent` (`foo_js_panel`, also the name of the playlist locks `SetPlaylistLockedActions` sets, as SMP does with its own name), `Name` (the name given to `DefinePanel`), `DPI` (96 unless *Scale scripts with the display DPI* is on), `DrawMode` (always 0, GDI; writes are ignored), `InstanceType` (1, a Default UI element), `IsFocused` (whether the panel has the keyboard focus), `IsUnload` (true inside `on_script_unload`), `IsVisible` (false while the host hides the panel, as Panels UI does with panels outside the current view), `IsDark` (foobar2000's dark mode), `IsTransparent` (true for a Panels UI panel with `panel.<name>.transparent = 1` in the skin's `foo_ui_panels.ini`: the panel is then drawn over the skin beneath it instead of its dark background; with `panel.<name>.windowless = 1` too, Panels UI draws the panel into its own frame, so the skin beneath is the live one and the skin can draw over the panel; such a panel takes drag and drop through Panels UI's window, and its `SetPseudoCaption` area drags the window), `DlgCode`, `MinWidth` / `MinHeight` / `MaxWidth` / `MaxHeight`, `MemoryLimit`, `TotalMemoryUsage`, `JsMemoryStats`, `GetColourDUI` / `GetColourCUI` / `GetFontDUI` / `GetFontCUI` (the host's colours and fonts: Default UI's on Windows, the system's on macOS, following dark mode; the Columns UI kinds map to their Default UI equivalents; inside Panels UI the skin's `color.*` and `font.*` settings come first, and the panel's own **Font…** before them), `SetCursor(IDC_*)` (arrow, hand, I-beam, cross, sizing and "no" cursors map to their macOS equivalents), `CreatePopupMenu()` → `AppendMenuItem(flags, id, text)` (`MF_GRAYED`, `MF_CHECKED`, `MF_RADIOCHECK`, `MF_SEPARATOR`), `AppendMenuSeparator`, `AppendTo(parent, flags, text)`, `CheckMenuItem`, `CheckMenuRadioItem(first, last, selected)`, `EnableMenuItem`, `TrackPopupMenu(x, y)` → the picked id or 0 (on macOS a Windows `&` accelerator is dropped and `&&` shows as `&`); `CreateThemeManager('TREEVIEW')` draws the tree's expand glyphs; `CreateTooltip()` → `Text`, `Activate()`, `Deactivate()`, `SetMaxWidth(w)` (the system tooltip, shown while the pointer rests on the panel; `TrackPosition` and the delay times are accepted and ignored); `ShowProperties()` (the panel's properties as JSON in the editor window; applying checks the JSON, saves it and reloads the script) |
| global | `include(path, { always_evaluate })` (a relative path is looked for next to the file whose code calls it, then next to the file being run, then in the running package's `scripts` folder, then in the component folder (`fb.ComponentPath`), as in SMP; each file runs once unless `always_evaluate` is set; a missing file throws SMP's `include failed:\nPath does not point to a valid file: <path>`, which some scripts parse to find their own folder; Spider Monkey Panel's `docs/Flags.js`, `docs/Helpers.js` and `docs/Codepages.js` are built in, so `include(fb.ComponentPath + 'docs\\Flags.js')` works without the files), `console.log`, Promises, `setTimeout` / `setInterval` / `clearTimeout` / `clearInterval` (extra arguments are passed on; the callback's `this` is the global object, as in browsers and SMP), `new FbMetadbHandleList(handle \| list \| array)`, `new FbTitleFormat(expr)`, `new FbProfiler(name)`, a small `Intl` (`DateTimeFormat`, `NumberFormat`, `Collator` with `numeric`, each with `supportedLocalesOf`) since QuickJS has none, `fetch(url, { method, headers, body })` → Promise of a `Response` (`ok`, `status`, `url`, `headers`, `text()`, `json()`; HTTP errors resolve, a network error rejects with a `TypeError`) with `Headers`, through foobar2000's HTTP client (the response headers are the common ones: content type, length and encoding, dates, `etag`, caching, `location`, `set-cookie`, `retry-after`, rate limits; foobar2000 doesn't list them all); `utils.HTTPRequestAsync(type, url, headers_or_user_agent, body)` (0 GET, 1 POST; the JScript Panel 3 form with a window id first works too) → a task id, answered by `on_http_request_done(id, success, text, status, headers_json)`; ES modules: a script with a top-level `import` or `export` runs as a module, imports resolve relative to the importing file (and reload it when it changes), and the callbacks it `export`s (`export function on_paint(gr) {…}`) are the panel's callbacks; classic scripts can use `import('./x.js')`; `import { Scrollbar, Slider, Button, hit } from 'jsp:ui'` is a small built-in widget library: `Scrollbar` (`set(total, view)`, `layout(x, y, h)`, `offset`, `scrollTo`, `scrollBy`, `wheel(step, line)`, `paint(gr, colour)`, and `down`/`move`/`up(x, y)` that return whether they handled the mouse), `Slider` (`value` 0–1, `onChange`, `onCommit`, `paint(gr, back, fore)`) and `Button` (`text`, `onClick`, hover and pressed states); the Lyrics sample uses it |
| `ActiveXObject` | Stand-ins for what Windows themes create, on both platforms: `Scripting.FileSystemObject` (files, folders, text streams, `GetFolder(…).Files` / `.SubFolders` iterable with `for…of` and `.Count`, files' `OpenAsTextStream`, `Copy`, `Move` and `Delete`, wildcards in `DeleteFile`), `Microsoft.XMLHTTP` / `Msxml2.XMLHTTP` / `WinHttp.WinHttpRequest.5.1` (GET and POST through foobar2000's HTTP client, async with `onreadystatechange` or synchronous; `getResponseHeader` / `getAllResponseHeaders` answer the common headers), `WScript.Shell` (`Run` opens URLs and files, and on Windows runs commands; on macOS `shutdown.exe /s`, `/r` and `/h` shut down, restart and sleep the Mac; `cscript` of a download `.vbs` (XMLHTTP + `SaveToFile`, as Biography's `foo_lastfm_img.vbs`) downloads the URL into the file on both platforms; `RegRead` answers the Windows version and DPI keys themes read; `Popup` is a real message box), `htmlfile` (`parentWindow.clipboardData` and a small HTML DOM for scrapers: `createElement`, `innerHTML`, `getElementsByTagName` / `ClassName`, `className`, `innerText`, `href`, `src`, `getAttribute`, `parentNode`), `UIHacks` (`MainWindowState`, `FullScreen`, `MinSize` / `MaxSize` and `SetPseudoCaption` drive the main window: the caption area drags the window and a double-click maximizes; under Panels UI, `FrameStyle` 2 or 3 hides the window's title bar and 0 or 1 shows it; the other settings keep their defaults), `UIWizard` (Georgia-ReBORN's window control: `WindowState` 0/1/2 normal/maximized/full screen, `WindowX`/`Y`/`Width`/`Height`, `SetWindowSize`, `SetWindowPosition`, `SetWindowPositionInGrid('center'`, `'top-left'`…`)`, `SetWindowSizeLimits` with `WindowMinSize`/`WindowMaxSize`, `SetCaptionAreaSize`, `FrameStyle`, `ToggleMaximize`, `ExitMaximize`, `WindowMinimize`, `ToggleFullscreen`, `ExitFullscreen`; sizes are the window's content area, as with `UIHacks`; the other settings are kept but do nothing), `ESLyric` (accepts any call, does nothing), `AudioWizard` (Georgia-ReBORN's audio analysis: the real-time meters read what's playing: `PeakmeterAdjusted…` RMS and sample peaks with `PeakmeterOffset`, `LeftRMS`/`RightRMS`/`RMS`, sample peaks, `TruePeak` (the sample peak, not oversampled), `MomentaryLUFS` and `ShortTermLUFS` (ITU BS.1770 K-weighting), `PSR`, `PhaseCorrelation` and `RawAudioData`; `PLR`, `PureDynamics`, `StereoWidth` and the full-track analysis and waveforms answer 0 or nothing), `Shell.Application` (`NameSpace(10).MoveHere(path)` moves a file or folder to the Recycle Bin / Trash, as Library Tree and Biography do to empty their caches; `ShellExecute`), `ScriptControl` (VBScript's `MsgBox(…)` and `InputBox(…)`, the calls themes make through the common `vb.Function` helper; any other VBScript throws). Any other ProgID throws like JScript did |
| `panelsui` | With [Panels UI](https://github.com/santiagorod92/foo_ui_panels) as the interface: `IsAvailable`, `GetVariable(name, default)`, `SetVariable(name, value)` (the skin's persistent variables, `$getpvar(name)`; the skin repaints), `RunAction(action)` (a skin button action, such as `MINIMODE:TOGGLE` or `PVAR:TOGGLE:name`), `SetValue(name, value)` / `GetValue(name, default)` (a value the skin reads with `$getvalue(name)`, not saved, unlike `SetVariable`; the skin repaints only when it changes; an empty value removes it), `Eval(expr)` (titleformat run the way the skin runs it: `$getpvar`, `%_width%`, `%pui_mini_mode%`, `%pui_zoom%`…), `PanelName` (this panel's name in the skin, `$panel(<name>,JS Panel,…)`), `GetPanelRect([name])` → `{ X, Y, Width, Height }` in skin units, or `null` while it's hidden, `ShowPanel(name, [show])`, `TogglePanel(name)`, `MovePanel(name, x, y, w, h)` and `ResetPanel(name)` (hide, show or move a skin panel; `ResetPanel` puts it back where the skin's script places it; with no name they act on this panel). The skin talks back: a button with the action `JSPANEL:<name>[:<info>]` reaches every panel as `on_notify_data(name, info)` (`info` parsed as JSON when it is, else the text; no `;` in it, that separates actions), and every change of a skin variable (a `PVAR:` button, a setting, `SetVariable` from any panel) as `on_panelsui_variable_changed(name, value)`; entering or leaving mini mode calls `on_panelsui_mini_mode(on)`, a zoom change `on_panelsui_zoom(percent)`, and a skin panel that's shown, hidden or moved (by the skin's script or a `PANEL:` action) `on_panelsui_panel_changed(name, visible, x, y, w, h)`, in skin units like `GetPanelRect` (Panels UI 1.28 or later) |
| `navidrome` | With [foo_navidrome](https://github.com/santiagorod92/foo_navidrome): `IsAvailable`, `IsConfigured`, `GetAlbumsAsync()` → `[{ Id, Name, Artist, ArtistId, CoverArtId, Year, SongCount, Created }]`, `GetArtistsAsync()` → `[{ Id, Name, CoverArtId, AlbumCount, SongCount }]`, `GetArtistInfoAsync(name)` → `{ Id, Biography, ImageUrl, LastFmUrl }`, `SearchAsync(query)` → `{ Artists, Albums, Tracks }` (the server's search: artists and albums shaped as above, `Tracks` an `FbMetadbHandleList` of `navidrome://` tracks ready to play or add to a playlist; needs foo_navidrome 1.40 or later), `GetLyricsAsync(handle)` → `{ Synced, Lines: [{ Time, Text }] }` (the server's lyrics for a `navidrome://` track, `Time` in ms, -1 on every line when `Synced` is false; `null` for any other track or when the server has none) (all Promises, rejected with the error when the server can't be reached), `PlayAlbum(id, replace = true, play = true)`, `AddAlbum(id)`, `PlayArtist(id, replace, play)`, `AddArtist(id)` |

**Fonts on macOS:** Windows themes name Windows faces. Segoe UI and its Light, Semilight, Semibold,
Bold, Black and Italic variants, Tahoma, Verdana, Calibri and Bahnschrift draw with the system font at
that weight, and Consolas and Cascadia with the system's monospaced font. Marlett, the Windows font
of the caption buttons, draws its minimize, maximize, restore, close, arrow and check glyphs as
the matching symbols.

**Theme fonts:** the font files (`.ttf`, `.otf`, `.ttc`) in `<profile>/foo_js_panel/fonts/` are
loaded for foobar2000 alone when a panel starts, on macOS and Windows, so a theme's icon fonts
(FontAwesome, Guifx…) work without installing them in the system. Panels UI's *Import Columns UI
layout…* copies a theme's `fonts/` folder there; you can drop any font in it too (a panel that
starts later picks up a new file).

Colours are ARGB numbers as in Spider Monkey Panel (`0xffRRGGBB`); fills honour alpha. Paths written
with `\` (as Windows themes do, `fb.ProfilePath + 'themes\\eole\\js\\x.js'`) also work on macOS. Text files with a byte order mark are read as
UTF-8 or UTF-16 (Windows tools often save UTF-16), in `include`, `utils.ReadTextFile` and
`FileSystemObject` streams.

Callbacks that Spider Monkey Panel gets as posted window messages (playback, playlists,
notifications) never run inside the script's own code: one that arrives while the script is
running, such as `on_playback_starting` from its own `fb.RunMainMenuCommand('Playback/Play')`,
waits until the running code returns (inside a popup menu, dialog or `fb.DoDragDrop` they still
run at once).

A script error stops the script and the panel shows the message and stack; clicking it opens the
editor at the failing line, in the file that failed (also a file the script `include`s). A script that runs
for more than 5 s in one go is stopped (time spent in a popup menu or an input box doesn't count),
and one runtime is capped at 512 MB.

**Typings for code editors:** *View › JS Panel › Write API typings for code editors* writes
`jsp.d.ts` to `<profile>/foo_js_panel/typings/`, made from the running engine (every global object,
class and method, `jsp:ui` too; the types are `any`, the names and parameters are what JS Panel has),
and a `jsconfig.json` next to it that covers the `foo_js_panel` folder. Open that folder in VS Code,
or add `/// <reference path="…/jsp.d.ts" />` at the top of a script elsewhere, for autocompletion.

**Diagnostics:** *View › JS Panel › Verbose logging* and *Copy diagnostics* (also in the
Preferences page's **Diagnostics** tab). The log is
`foo_js_panel.log` in the foobar2000 profile folder. *Copy diagnostics* also lists each panel's
memory and its five most expensive callbacks since it loaded (calls, total, average and worst time;
timers count together as `timers`, and time spent in a menu or dialog the script opened doesn't count),
whether it runs as a JScript Panel 3 or WSH Panel Mod script, and the API names it used that JS
Panel doesn't have (`fb.SomeName`, `GdiGraphics.SomeMethod`; each is also logged once as a
warning), which is what to paste in an issue when a script doesn't work.

## Roadmap

1. **Phase 0 (this):** engine, panel on both platforms, first API slice, embedded in Panels UI.
2. **Phase 1, the Spider Monkey Panel core** (in progress, ordered by what Eole uses most): done:
   handles and lists, file info, `plman`, panel properties, `NotifyOthers`, `fb` paths, volume,
   menu commands and queries, `utils` files, the playlist and metadb callbacks, popup menus with
   the context and main menu managers, `utils.InputBox`, `window.SetCursor`, `on_key_up` /
   `on_char` / `on_focus` and the middle button, off-screen images (`gdi.CreateImage`,
   `GetGraphics`, `Resize`, `ApplyMask`, `StackBlur`, colour schemes), translucent shapes, async
   image loading, the global timers. Done: the 23 samples Spider Monkey Panel 1.6 ships (`basic`, JS Smooth, JSPlaylist) run unchanged (`make themes-check THEMES=smp-samples`).
3. **Phase 2, themes** (in progress): done: the `ActiveXObject` stand-ins above, and
   `make theme-check` to run every Spider Monkey Panel panel of a Columns UI layout export in the
   engine (with Eole's layout, 17 of its 18 panels load and paint offline; the last one needs a
   playing track), and Eole running as a Panels UI skin. Done since: any Columns UI layout
   imported from Panels UI's menu, Eole's patches applied in memory (no Python scripts any more,
   see [Running the Eole theme](#running-the-eole-theme)), font substitution on macOS, a samples
   gallery, per-panel scripts in the macOS layout, JScript Panel 3 scripts, WSH Panel Mod scripts,
   CaTRoX imported whole (Panel Stack Splitter's splitter layout, theme fonts without installing them).
4. **Panels UI bridge** (done: `panelsui` reads and writes Panels UI variables and runs its
   actions, and skins send messages and variable changes to scripts).
5. **More from foo_navidrome** (done: every track in `fb.GetLibraryItems()` and artist info with
   v3 of its library contract, the server's search with v4).
6. **JS drawn straight into Panels UI** (done: `panel.<name>.windowless = 1` in a skin draws the
   panel into Panels UI's own frame, with drag and drop and the pseudo-caption).
7. **Beyond Spider Monkey Panel** (done: waveforms read by JS Panel itself, the `jsp:ui` widgets,
   typings and completion for writing scripts, the Waveform seekbar and Lyrics samples, package
   `.zip` import and export, Spider Monkey Panel 1.6's dynamic main menu commands).
8. **Web UI** (done: foo_ui_webview2's `window.fb2k` and Gatefold's `window.gf` as a user
   interface on Windows (WebView2, x64, ARM64 and x86) and macOS, so Gatefold 1.x and 2.x run on both,
   a template installer, and the Web Panel element for Default UI, Columns UI and Panels UI layouts).

## Reporting a problem

Use the [issue forms](https://github.com/santiagorod92/foo_js_panel/issues/new/choose) and paste
the output of *Copy diagnostics*. It's redacted: your home folder becomes `~` and your user name
`<user>`.

## Building from source

| | Used for development | Notes |
|---|---|---|
| **foobar2000 SDK** | `SDK-2026-12-03-v2` from [reupen/foobar2000-sdk-unmodified](https://github.com/reupen/foobar2000-sdk-unmodified) | shared sibling checkout, like Panels UI and foo_navidrome |
| **foo_ui_panels** | sibling checkout `../foo_ui_panels` | its `src/gfx` + canvas backends are compiled in (`PANELS_UI_SRC`) |
| **JS engine** | QuickJS-ng 0.18.0, vendored in `third_party/quickjs` (MIT) | |
| **lodash** | 3.10.1, vendored in `third_party/lodash` (MIT), built in for JScript Panel 3 scripts | |
| **Spider Monkey Panel docs** | `Flags.js`, `Helpers.js`, `Codepages.js` from TheQwertiest/foo_spider_monkey_panel, vendored in `third_party/smp_docs` (MIT), built in for `include` | |
| **miniz** | 3.1.2, vendored in `third_party/miniz` (MIT), for package `.zip` import and export | |
| **C++ standard** | C++20 | |
| **Windows** | clang-cl / lld-link (LLVM 23) + xwin, cross-compiled on Linux or macOS | x64 + x86 static CRT, ARM64EC dynamic CRT |
| **macOS** | CMake + Ninja (Xcode tools), universal arm64 + x86_64, macOS 11+ | |

```
make hooks         # once per clone: git hooks running scripts/conventions-check.py (also CI's Conventions workflow)
make test          # unit tests (engine + API on a recording canvas), ASan/UBSan
make build-all     # Windows x64, ARM64EC, x86 + the macOS bundle
make mac-smoke     # smoke test in this Mac's foobar2000, hosted by Panels UI
make mac-vm-smoke  # the same in the macOS VM on this Mac (terminal-mac; also mac-vm-jsp3, mac-vm-wsh, mac-vm-reload, mac-vm-menus, mac-vm-layout)
make mac-demo TEMPLATE=library-js   # this Mac's foobar2000 with a Panels UI JS layout (albums-js, playlist-js, library-js)
make mac-restore   # undo mac-demo / mac-local (skin, settings, the components you had)
make render SCRIPT=x.js OUT=x.png ARGS='--size 600x56 --playing'   # one frame, offline (macOS)
make theme-check LAYOUT=theme.fcl PROFILE=dir   # every SMP and WSH Panel Mod panel of a Columns UI layout, offline (macOS)
make themes-check          # other authors' themes from tests/themes.tsv, offline and sandboxed (macOS); THEMES='a b' picks some
make jsp3-check JSP3=dir   # every JScript Panel 3 sample of an unzipped foo_jscript_panel3 component, offline (macOS)
make win11-arm-smoke ARCH=arm64ec   # same in the Windows 11 ARM VM (also x64, x86)
make win11-arm-menus ARCH=arm64ec   # a popup menu, an InputBox and keys in the VM, with screenshots
make win11-arm-images ARCH=arm64ec  # off-screen images and translucent shapes in the VM, with a screenshot
make mac-vm-features / make win11-arm-features ARCH=arm64ec   # SMP docs files, jsp:ui, a dynamic main menu command, GetWaveformAsync and the typings in a real foobar2000
make mac-vm-mcp / make win11-arm-mcp ARCH=arm64ec   # the MCP server: every tool through scripts/mcp-check.sh (curl), the panel's PNG in build/ui-test/
make mac-vm-webui  # the Web UI with tests/webui as its template: the window.fb2k bridge in the macOS VM, with a screenshot
make mac-vm-webui-gf  # the same with tests/webui-gf: window.gf calls, then a theme update and its rollback
make win11-arm-webui ARCH=arm64ec / make win11-arm-webui-gf ARCH=arm64ec   # both in the Windows 11 ARM VM (WebView2; also x64, x86)
make mac-vm-webpanel / make win11-arm-webpanel ARCH=arm64ec   # a Web Panel next to a JS Panel in a Panels UI skin, and the template's hot reload
make win11-arm-dragdrop ARCH=arm64ec  # a real mouse drag between two panels + the track clipboard in the VM
make win11-arm-dragdrop-windowless ARCH=arm64ec  # the same drag onto a windowless panel (Panels UI's drop target)
make mac-dragdrop  # the same in this Mac's foobar2000 (moves the pointer; needs Accessibility)
make mac-reload / make win11-arm-reload ARCH=arm64ec   # a script edited on disk reloads by itself
make win11-arm-editor ARCH=arm64ec   # clicking a broken script's error opens the editor on its line, with a screenshot
make mac-vm-editor-error  # the same in the macOS VM
make mac-vm-httpcache  # a repeated fetch is answered from JS Panel's HTTP cache, in the macOS VM
make mac-vm-windowless / make win11-arm-windowless ARCH=arm64ec   # a windowless JS Panel drawn by Panels UI, clicked and typed into
make mac-jsp3 / make win11-arm-jsp3 ARCH=arm64ec   # a JScript Panel 3 style script, with a screenshot in the VM
make mac-wsh / make win11-arm-wsh ARCH=arm64ec     # a WSH Panel Mod style script, with a screenshot in the VM
```

## Credits

- [QuickJS-ng](https://github.com/quickjs-ng/quickjs) (MIT), the JavaScript engine.
- The [Microsoft Edge WebView2 SDK](https://www.nuget.org/packages/Microsoft.Web.WebView2)
  (BSD-3-Clause, Copyright (C) Microsoft Corporation): its static loader is linked into the Windows
  DLLs for the Web UI.
- The API follows [Spider Monkey Panel](https://github.com/TheQwertiest/foo_spider_monkey_panel)
  by TheQwertiest, itself after WSH Panel Mod and JScript Panel. No code is taken from them.
- Thanks to [Ottodix](https://github.com/Ottodix), author of the
  [Eole](https://github.com/Ottodix/Eole-foobar-theme) theme, the target that drove much of this
  work, and to WilB for the Biography script that ships with it. Eole isn't redistributed here;
  [Running the Eole theme](#running-the-eole-theme) only imports and adapts your own copy.
- Thanks to [NereaFantasia](https://github.com/NereaFantasia), author of
  [foo_ui_webview2](https://github.com/NereaFantasia/foo_ui_webview2), whose `window.fb2k` API the
  [Web UI](#web-ui-gatefold-and-foo_ui_webview2-themes) speaks. It's reimplemented from its
  documentation; no code is taken from it.
- Thanks to [DEVIROYrus](https://github.com/DEVIROYrus), author of
  [Gatefold](https://github.com/DEVIROYrus/gatefold-foobar2000), the theme the Web UI was built to run
  on macOS; its `window.gf` API is followed from the theme's own code. Gatefold isn't redistributed
  here: you install your own copy from its releases.

## Support

JS Panel is free and open source, and I build it in my spare time. If it's useful to you,
you can buy me a coffee on [Ko-fi](https://ko-fi.com/santirod): it helps me keep testing on every
platform, follow foobar2000 SDK updates and add what the community asks for.

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/santirod)

## License

MIT, see [LICENSE](LICENSE).
