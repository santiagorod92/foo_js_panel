---
paths:
  - "src/core/prefs_model.*"
  - "src/core/prefs_store.*"
  - "src/platform/win/win_preferences.cpp"
  - "src/platform/mac/mac_preferences.mm"
  - "tests/test_prefs_model.cpp"
---

# Preferences page

- **Preferences page:** *Display › JS Panel* (`prefs_page_guid`, opened by *View › JS Panel › Preferences...*),
  shaped like Panels UI's: an SDK-free `PrefsModel` (`prefs_model.cpp`, tested in `tests/test_prefs_model.cpp`) over a
  `PrefsBackend` (`prefs_store.cpp`: the `cfg_var`s, `web::` templates, `Panel::live()` files), and a native page per
  platform (`win_preferences.cpp` with Panels UI's `dark_mode.cpp`, `mac_preferences.mm`). Windows applies through the
  page's Apply; macOS commits each control at once (no Apply button), so the Code tab's unsaved edits are asked about
  on `NSWindowWillCloseNotification` (the host doesn't send `viewWillDisappear` when the window closes). The Code tab
  lists the Web UI template's text files (`template_files`: hidden folders and `node_modules` skipped, 1000 files, depth 8)
  and each live panel's `source_files()`; edits are kept per file until saved, normalised to LF in the editor and written
  back with the file's own line endings and UTF-8 BOM, `.js`/`.mjs` refused on a `check_syntax` error. A save goes
  through `keep_original` (the same `backups/<name>.<fnv1a>.orig` the MCP keeps) and reloads `Panel::using_file` plus
  `web::reload_windows_for`, the MCP's `after_write` path. `web::template_root` only caches a found template, so one
  copied in by hand appears without a restart.
