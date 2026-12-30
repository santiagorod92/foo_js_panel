# JS Panel user guide

Adding a JS Panel, its right-click menu, the script editor and console, the built-in samples, Preferences and updates.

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
  tracks in the library, and the default font and size in points (blank = foobar2000's: Segoe UI
  9 pt on Windows, the system font on macOS). Scripts get it from `window.GetFontDUI`/`GetFontCUI`
  when neither the panel's **Font…** nor Panels UI's skin sets one.
- **Web UI:** the template the Web UI loads (automatic = the first one installed), another folder,
  installing one from its `.zip`, and opening its folder. Below them, a preview of the template: its
  own `preview.png` (or `screenshot.png`, `.jpg` too), else a capture JS Panel takes the first time
  the template is shown.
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
