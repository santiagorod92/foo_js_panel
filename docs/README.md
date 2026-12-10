# Customizing your foobar2000 look

Three kinds of things can be changed, each with its own guide:

| You want to change… | It is made of | Guide |
|---|---|---|
| A scripted panel: a now-playing card, buttons, a cover, a playlist drawn by a script (Eole, CaTRoX, the JS layouts of Panels UI) | JavaScript run by **JS Panel** | [JS Panel scripts](js-panel-scripts.md) |
| A whole player made as a web page (Gatefold, foo_ui_webview2 themes) | HTML, CSS and JavaScript run by JS Panel's **Web UI** | [Web UI templates](web-ui-templates.md) |
| The window layout of a Panels UI skin: where the playlist, cover and seek bar go, the colours of the built-in panels, skin buttons | Panels UI's skin script (`.txt`) and `foo_ui_panels.ini` | [Panels UI skins](https://github.com/santiagorod92/foo_ui_panels/blob/main/docs/customizing-skins.md) |

Many themes mix them: an Eole or CaTRoX skin is a Panels UI skin whose panels are JS Panels.

## Where to edit

You don't need any other program:

- **Preferences › Display › JS Panel › Code** lists the Web UI template's files and every open JS
  Panel's script, with the files it `include`s. Pick one, edit it, press **Save** (⌘S on macOS,
  **Apply** on Windows). JavaScript is checked before it's written, and the Web UI or the panels
  using the file reload right away.
- **Right-click a JS Panel › Edit script…** opens that panel's script in an editor with colours, a
  syntax check and a console that runs code in the live panel.
- **Preferences › Display › Panels UI (reborn) › Script** edits a Panels UI skin's main script.

Any text editor works too (VS Code, Notepad++, TextEdit): JS Panel reloads a panel within a second
when one of its files is saved (*View › JS Panel › Reload scripts when their files change*), and
Panels UI picks up skin edits live.

## Before you start

- The first time JS Panel's Code tab saves a file, it keeps the original in
  `foo_js_panel/backups/` in the foobar2000 profile folder, so you can always go back. For other
  editors, copy the theme's folder first.
- A theme's updater can replace its files (Gatefold's *Update* does; the previous version is kept
  as `.gatefold.old` in `webview-ui`). Keep your changes in a file of your own where the guides
  show how, so an update doesn't undo them.
- An AI assistant can make the changes for you: turn on the MCP server in the **MCP** tab of either
  Preferences page and paste the command it copies into Claude Code, Codex, Gemini CLI, Cursor or
  VS Code.
