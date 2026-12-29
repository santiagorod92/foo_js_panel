---
paths:
  - "src/mcp/**"
  - "scripts/mcp-check.sh"
---

# MCP server

- **MCP server:** embedded, not a separate package (the reference foo_ui_webview2 one is Node over CDP; JS
  Panel has no CDP, so only the component can reach live panels). The core is foo_ui_panels' `src/mcp/`
  (Shared conventions › MCP servers): `Json`, HTTP/1.1 parsing, JSON-RPC (Streamable HTTP, plain JSON
  replies, no SSE: GET is 405, a notification is 202), a `Listener` (one thread, `select` + one
  connection at a time, Winsock/POSIX in one file, `SO_NOSIGPIPE`/`MSG_NOSIGNAL`) and the file tools. Every request needs `Authorization: Bearer <token>`, a
  local Host name (any port, so an ssh tunnel works) and no foreign Origin (DNS rebinding); it binds
  127.0.0.1 only, port 41750 or the next nine. `src/mcp/mcp_tools.cpp` is the fb2k glue: the tools run on the
  main thread (`mcp::on_thread` over `fb2k::inMainThread`, a 30 s wait that gives up when foobar2000 quits), off by default
  (`cfg_var.6D3B1F84-…`), token in `cfg_var.0E8C4A17-…`, menu *View › JS Panel › MCP server*.
  `get_api_reference` serves `docs/api.md` (embedded as `bundled_js("api")`; the Web UI reference is `docs/web-ui.md`, `bundled_js("webui")`)
  and `api_typings()`, so the docs never drift. `screenshot_panel` paints through `pixels_canvas` and
  `img::encode_png` (miniz). `set_panel_script` refuses a syntax error and keeps the first original in
  `backups/`. The file tools are rooted at the profile and the folders of the open panels' source files;
  a `.js` write is syntax-checked first and reloads the panels whose `source_files()` include it. A panel's console lines carry a running count (`console_since`), so the editor and the MCP
  don't take lines from each other. `make mac-vm-mcp` / `win11-arm-mcp` drive every tool with
  `scripts/mcp-check.sh` (curl; win11-arm through an ssh tunnel). The guest's `/bin/bash` is 3.2, which
  mangles `\"` inside a nested `"$(…)"` (and this Mac's bash brace-expands a JSON with commas there): build
  JSON bodies in a variable first. The Web UI's tools are `src/mcp/mcp_web.cpp`: `list_web_windows`, `web_console`
  (`console_push`/`console_since` in `bridge.cpp`, fed by `log_page`, 500 lines) and `web_reload` run like the
  others; `web_evaluate`, `web_screenshot` and `web_call` answer later on the main thread, so they skip
  `on_thread` and wait on the listener thread themselves (`waiting`, same 30 s). `web_evaluate` is
  `eval_script` run in the page (host-injected, so a template's CSP doesn't block it) and answered through
  `__fb2kInvoke('__mcp.result')`; the code is an expression when QuickJS compiles it inside
  `async () => (…)`, else statements. `web_screenshot` is `WebWindow::capture` (WKWebView `takeSnapshot`,
  WebView2 `CapturePreview`). The template folder is a file root and a write under it reloads the web windows.
  The `webui` scenarios turn the server on and run `MCP_CHECK_WEB=1 mcp-check.sh` against `tests/webui`.
