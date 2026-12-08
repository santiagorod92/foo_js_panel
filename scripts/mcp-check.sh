#!/usr/bin/env bash
usage() {
  cat <<'USAGE'
Usage: scripts/mcp-check.sh URL TOKEN [PNG] [SCRIPT]
Drives JS Panel's MCP server (View > JS Panel > MCP server) with curl, as an AI client would:
refuses a request without the token, initialize, tools/list, list_panels, evaluate, check_script,
set_panel_script (a script that paints and logs, then one with a syntax error, which must not be applied),
send_mouse (a click the script logs), with SCRIPT (the panel's script file) read_file, search_files,
edit_file (a colour, which reloads both panels; then a syntax error, refused) and a write outside the
allowed folders (refused), get_console, screenshot_panel (written to PNG), read_log and
get_api_reference. MCP_CHECK_VERBOSE=1 prints each answer. Uses panel 0; set_panel_script overwrites that panel's script file, so point it at
a panel running a throwaway copy. Prints one line per step and exits non-zero on the first failure.
USAGE
}
case "${1:-}" in -h|--help|'') usage; exit 0 ;; esac

set -euo pipefail
URL="$1" TOKEN="${2:?TOKEN}" PNG="${3:-}" SCRIPT_FILE="${4:-}"
ID=0

post() {
  curl -sS -m 40 -H "Authorization: Bearer $TOKEN" -H 'Content-Type: application/json' -H 'Accept: application/json, text/event-stream' --data-binary "$1" "$URL"
}
call() {
  ID=$((ID + 1))
  post "{\"jsonrpc\":\"2.0\",\"id\":$ID,\"method\":\"tools/call\",\"params\":{\"name\":\"$1\",\"arguments\":$2}}"
}
expect() {
  local what="$1" out="$2" re="$3"
  [ "${MCP_CHECK_VERBOSE:-0}" = 1 ] && printf '  <<   %s\n' "$(head -c 600 <<<"$out")"
  if grep -aEq "$re" <<<"$out"; then echo "  ok   mcp $what"; else echo "  FAIL mcp $what: $(head -c 400 <<<"$out")"; exit 1; fi
}

status="$(curl -s -o /dev/null -w '%{http_code}' -m 10 -H 'Content-Type: application/json' --data-binary '{"jsonrpc":"2.0","id":0,"method":"ping"}' "$URL")"
expect "refuses no token" "$status" '^401$'
expect initialize "$(post '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"mcp-check","version":"1"}}}')" '"protocolVersion":"2025-06-18".*"name":"foo_js_panel"'
expect "notification" "$(curl -s -o /dev/null -w '%{http_code}' -m 10 -H "Authorization: Bearer $TOKEN" --data-binary '{"jsonrpc":"2.0","method":"notifications/initialized"}' "$URL")" '^202$'
expect tools/list "$(post '{"jsonrpc":"2.0","id":2,"method":"tools/list"}')" '"name":"screenshot_panel".*"name":"get_diagnostics"'
expect list_panels "$(call list_panels '{}')" '\\"id\\":0.*\\"status\\":\\"running\\"'
expect evaluate "$(call evaluate '{"panel":0,"code":"6 * 7"}')" '"text":"42"'
expect check_script "$(call check_script '{"code":"function ("}')" '"isError":true'
SCRIPT="var clicks = 0; function on_paint(gr) { gr.FillSolidRect(0, 0, window.Width, window.Height, 0xFF2266AA); gr.FillSolidRect(10, 10, 40, 40, 0xFFFFCC00); } function on_mouse_lbtn_up(x, y) { clicks++; console.log('mcp: click ' + x + ',' + y + ' n=' + clicks); } console.log('mcp: applied');"
BODY="{\"panel\":0,\"code\":\"$SCRIPT\"}"
expect set_panel_script "$(call set_panel_script "$BODY")" 'Applied.*mcp: applied.*"isError":false'
expect "set_panel_script refuses a syntax error" "$(call set_panel_script '{"panel":0,"code":"function on_paint( {"}')" 'Not applied, syntax error.*"isError":true'
expect "still running" "$(call evaluate '{"panel":0,"code":"typeof on_mouse_lbtn_up"}')" '"text":"\\"function\\""'
expect send_mouse "$(call send_mouse '{"panel":0,"action":"click","x":20,"y":20}')" 'mcp: click 20,20 n=1'
if [ -n "$SCRIPT_FILE" ]; then
  P="$(printf '%s' "$SCRIPT_FILE" | sed 's/\\/\\\\/g')"
  D="$(printf '%s' "${SCRIPT_FILE%[/\\]*}" | sed 's/\\/\\\\/g')"
  BODY="{\"path\":\"$P\"}"
  expect read_file "$(call read_file "$BODY")" 'var clicks = 0'
  BODY="{\"query\":\"on_mouse_lbtn_up\",\"dir\":\"$D\",\"pattern\":\"mcp*.js\"}"
  expect search_files "$(call search_files "$BODY")" 'mcp[.]js:1: '
  BODY="{\"path\":\"$P\",\"old_text\":\"0xFFFFCC00\",\"new_text\":\"0xFF00CC66\"}"
  expect edit_file "$(call edit_file "$BODY")" 'replaced 1 occurrence.*panel 0 .*reloaded.*status: running.*panel 1 .*reloaded.*"isError":false'
  BODY="{\"path\":\"$P\",\"old_text\":\"var clicks = 0;\",\"new_text\":\"var clicks = ;\"}"
  expect "edit_file refuses a syntax error" "$(call edit_file "$BODY")" 'Not written: .*SyntaxError.*"isError":true'
  expect "write_file refuses a path outside" "$(call write_file '{"path":"../../../../../../../../../../mcp-outside.txt","content":"x"}')" 'outside the folders.*"isError":true'
fi
expect get_console "$(call get_console '{"panel":0}')" 'status: running.*next_since: [0-9]+'
shot="$(call screenshot_panel '{"panel":0}')"
expect screenshot_panel "$shot" '"type":"image","data":"iVBOR[^"]+","mimeType":"image/png".*[0-9]+x[0-9]+'
if [ -n "$PNG" ]; then
  sed -E 's/.*"data":"([^"]+)".*/\1/' <<<"$shot" | base64 --decode > "$PNG"
  echo "  ok   mcp screenshot written to $PNG"
fi
expect read_log "$(call read_log '{"lines":20}')" 'log: .*foo_js_panel'
expect get_api_reference "$(call get_api_reference '{"topic":"guide"}')" 'on_paint\(gr\)'
expect "unknown panel" "$(call evaluate '{"panel":"no such panel","code":"1"}')" 'No panel named.*"isError":true'
echo "mcp: all checks passed"
