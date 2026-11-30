# internal_menus

`internal_menus` embeds RMF files in the DLL and routes menu opens through `M_PushMenu`.

**The main mechanism: `FS_LoadFile` is intercepted on every menu file load. The path and filename of the requested `.rmf` are normalized and looked up in the embedded menu map; internal menus take priority over the filesystem—if the path matches an embedded menu, we serve it from memory and never call the original `FS_LoadFile`.**

The feature stays event-driven:
- `sofbuddy_menu <name>` pushes menus directly (no queue/retry loop).
- Loading/status/layout cvars are updated on events (not per-frame polling in this feature).

## Architecture

### 1) Embedded menu library
`menu_data.cpp` is generated from:

```text
src/features/internal_menus/menu_library/<menu_name>/*.rmf
```

At runtime `internal_menus_load_library()` fills:

```cpp
g_menu_internal_files[menu_name][filename]
```

### 2) `sofbuddy_menu` command path
Internal menus can be opened without `sofbuddy_menu` (e.g. SCR_BeginLoadingPlaque or `loading_show_ui()` push `loading/loading` via `M_PushMenu`; the FS_LoadFile override serves them from memory either way). The `sofbuddy_menu` command is a convenience that adds behavior the engine's `menu` command does not provide:

- **Layout cvars synced before open** — `scaled_menu_sync_scale_from_engine()` then `update_layout_cvars(false)`, so the tab prefix/centering are correct even when F12 is the first menu opened (no stock main menu first).
- **Validation and resolution** — Name is sanitized and resolved against the embedded menu set only (`g_menu_internal_files`); invalid or missing paths are rejected. Converts to `<menu>/<page_stem>` (e.g. `sof_buddy/main`, `loading/loading`) with fallback to `main.rmf` for menu roots.
- **Replace top page for non-sofbuddy** — For targets other than `sof_buddy/*`, runs `killmenu` first so the new menu replaces the current one and ESC behavior is predictable.
- **Close the whole stack** — `sofbuddy_close_menu` calls `killmenu` until the menu system is gone. The engine's `killmenu` pops only one page (`menu_system_c::KillPage` returns true while a parent remains), so a single call can leave an older F12 page behind a live panel. The live Lighting pages and their Back/Close buttons use this command.
- **F12 toggle** — `sofbuddy_f12_menu` closes all pages when the current top page is a SoF Buddy page; otherwise it opens the saved Buddy page. Repeated F12 presses no longer stack menus.
- **Loading lock** — For `loading/*`, uses `_sofbuddy_loading_lock_input` for lock behavior. The loading current map name (`_sb_internal_loading_current`) is set to `"resolving..."` only in the loading reset state (http_maps `http_maps_clear_loading_cvars`), not here.

`sof_buddy/*` targets rely on `<stm nopush>` in wrapper pages, so tab changes do not grow the stack. Page rebuilds that must re-parse cinclude rows use `sofbuddy_close_menu;reloadall;sofbuddy_menu ...` so the rebuilt page replaces the old one instead of stacking on top. Use `sofbuddy_menu` for Buddy tab/page navigation so layout is re-synced and paths stay correct.

Direct sub-page form is supported:

```text
sofbuddy_menu <menu>/<page>
```

### 4) Serving embedded menus (`FS_LoadFile` override)
**Internal menus have priority over the filesystem:** the override intercepts the path and filename of the requested `.rmf`, normalizes them, and looks up `menu_name`/`filename` in `g_menu_internal_files`. On a match, the hook serves the in-memory content (via engine `Z_Malloc`) and does not call the original; otherwise it falls through to the original `FS_LoadFile`.

When SoFPlus selects an `_ss` wrapper (via `_spf_cl_video_shortscreen`) for a whitelisted menu, the fall-through path replaces the outer wrapper's `<exinclude _spf_cl_video_shortscreen ss ns>` with:

```
<frame 16_9_center 0 0>
<frame 16_9_left <side> 0 page 16_9_l cut 16_9_center>
<frame ss_content <main> 0 page <ns> cut 16_9_center>
<frame 16_9_right <side> 0 page 16_9_r cut 16_9_center>
```

`main = ((vid_h * 4/3) / vid_w) * 640` (480 at 16:9) and `side = (640 - main) / 2` (80 at 16:9). The `16_9_l` / `16_9_r` page content is rewritten on load to `<backdrop bgcolor clear>` so the side columns stay transparent even if the installed SoFPlus pages carry a different backdrop. The scaled-menu clip hook anchors `<stm global>` backdrop pages at the menu origin, so the centre background (`backdrop/web_bg` etc.) spans the full screen and shows through those clear sides instead of stopping at the `ss_content` left edge. The real `_ns` page is loaded into `ss_content` and is not chrome-injected. `16_9_center` is full-screen (`0 0`); the side frames and `ss_content` are cut to it and laid out as side/main/side. There is no `16_9_bottom`. Because page frames without a `cut` link to the menu's default frame, the FS hook also adds `cut ss_content` to the matching `_ns` page's uncut frames. The `_ns` page's frames receive the global vertical frame shrink, and their widths are scaled by the same ratio so the 4:3 layout fits the centre. Its `<tab>` column grid is scaled by that ratio too (SoFPlus's `_ss` pages used the same grid at 0.75), keeping server-box columns inside the shrunk page. `_ss` paths are also rewritten to `_ns` as a fallback for non-whitelisted loads that bypass the `toke_c` hooks. `bghoul` `xoff`/`yoff`/`scale` are adjusted on every `_ns` menu by the vertical-vs-canvas ratio. Menus outside the whitelist (for example `armoryticker_ns`) are left unchanged. These RMF transforms live in `hooks/menu_rmf_transform.cpp`.

### 5) Loading and menu-disclaimer (start) hooks
**SCR_BeginLoadingPlaque**: At EarlyStartup we NOP 5 bytes at exe 0x13AC7 (engine’s menu push) and 5 at 0x13ACE (SCR_UpdateScreen call), so the original does not show its own loading UI. **SCR_BeginLoadingPlaque** Post (`internal_menus_SCR_BeginLoadingPlaque_post`): when `!noPlaque`, we run killmenu, `oM_PushMenu("loading/loading", "", lock_input)`, then `SCR_UpdateScreen(true)` (exe 0x15FA0). Loading is only pushed by us (this hook and `loading_show_ui()` from http_maps). The `"resolving..."` label is set in the loading reset state (http_maps), not here.

**M_PushMenu** Pre (`internal_menus_M_PushMenu_pre`): Normalizes menu name; only handles menu-disclaimer/update-prompt: when the engine pushes the menu disclaimer (root `start`) and the updater queued a startup prompt, rewrites to `sof_buddy/update_prompt`. No loading-signal detection or rewrite.

**M_PushMenu** Post (`internal_menus_M_PushMenu_post`): Watches menu disclaimer (root `start`) pushes; if updater queued a startup update prompt, opens `sof_buddy/update_prompt` on top once. Tracks whether a SoF Buddy menu is current so disabled-feature prompts only appear from F12.

The loading page splits its own layout: `loading/loading_header` is owned by the
full-screen `header_content` clip, while `loading/loading_bot` wraps
`loading/loading_files` in the engine's `bottom` frame. Scaled Menu bottom-aligns
that footer to `menuScale`, so the Disconnect button keeps the stock bottom
margin at every aspect ratio without moving with the header cut (see
`scaled_menu/README.md`).

**M_ForceMenuOff** Post (`internal_menus_M_ForceMenuOff_post`): clears the feature-prompt state when the menu system closes or the prompt is dismissed.

### 6) Loading UI cvar updates
Loading UI is fed by direct helpers:
- `loading_set_current(...)`

### 6.5) Cvar naming: user-facing vs `_sb_internal_`
- `_sofbuddy_*` = user-facing settings. Every one of them appears on **F12 → Cvars** (`cvars_content.rmf`) with live value, default and description, and is mirrored in the root `README.md` cvar table. `_sofbuddy_feature_*` toggles persist separately in `base/sofbuddy_features.cfg`; all other user settings persist in `base/sofbuddy.cfg`.
- `_sb_internal_*` = sof_buddy's own bookkeeping: layout math, migration guards, runtime status read-outs. These are hidden from the Cvars page because editing them has no lasting effect (they are recomputed on launch). See the internal table in the root `README.md`.
- RMF pages may still *read* internal cvars (`<ctext _sb_internal_update_status ...>`, `<includecvar _sb_internal_update_release_list_rmf>`), so the rename must be applied to both C++ and `menu_library/*.rmf`.

### 6.6) Disabled-feature prompt
The `Cvar_Set2` core override calls `internal_menus_feature_prompt_handle_cvar()` before applying a write while a SoF Buddy menu is current. If the cvar belongs to a feature that is disabled, the write is suppressed and `sof_buddy/feature_prompt` is queued for the next `SCR_UpdateScreen` frame. The prompt names the feature and setting, tells the player to enable it on **Features** and restart SoF, and offers `Y` to jump to the Features tab. The mapping covers user-facing `_sofbuddy_*` cvars for scaled UI/menu/HUD, HTTP maps, texture mapping, lighting blend, raw mouse, media timers, entity visualizer, and more-crosshairs. Shared scale-round and font-pack cvars only prompt when every owning scaled feature is disabled. No menu-name/SPM-specific filters are used.

### 7) Dynamic layout cvars (SoF Buddy tabs/centering)
Created in `PostCvarInit` and recomputed on vid changes:
- `_sb_internal_menu_vid_w`, `_sb_internal_menu_vid_h`
- `_sb_internal_center_panel_px`
- `_sb_internal_tabs_wide` (`1` = 6×2 wide-screen layout, `0` = 3×4 4:3 layout)
- `_sb_internal_tabs_row1_prefix_px`, `_sb_internal_tabs_row2_prefix_px` (wide prefix)
- `_sb_internal_tabs_row1_prefix_rmf`, `_sb_internal_tabs_row2_prefix_rmf` (`<blank N 1>`)
- `_sb_internal_tabs_row1_prefix_narrow_rmf` (narrow 4-column prefix, `<blank N 1>`)
- `_sofbuddy_loading_lock_input` (`CVAR_SOFBUDDY_ARCHIVE`, default `0`)
- The bonus menu key uses the native RMF `<setkey "sofbuddy_menu sof_buddy" ...>` widget; F12 remains the default shortcut through a separate internal binding, so it is not shown as the bonus key.
- `_sofbuddy_perf_profile` (`CVAR_SOFBUDDY_ARCHIVE`, default `0`, used by the CPU profile list; the CPU page selects `Custom/Current` when the adjusted cvars do not match a preset)
- `_sofbuddy_menu_tip_font` (`CVAR_SOFBUDDY_ARCHIVE`, default `0` = Small; `1` = Medium, `2` = Title); `{tipfont}` is expanded into F12 `<defaults>` at load and applies after reopening F12.
- `_sofbuddy_snd_quiet_alt_tab` (`CVAR_SOFBUDDY_ARCHIVE`, default `1`): filters DirectSound `Com_Printf` buffer messages (`Creating DS buffers`, `...using secondary sound buffer`, `Destroying DS buffers`) when enabled. This is console output only; `sound_alt_tab_fix` handles sounds queued while the window is inactive.
- `_sofbuddy_menu_font_size_style` (`CVAR_SOFBUDDY_ARCHIVE`, default `0` = Small; `1` = Normal, `2` = Large, `3` = Extra Large); selects the F12 font-tier template at RMF load and requires reopening F12.

The tab bar is **adaptive**: wide aspects (`vid_w * 3 > vid_h * 4`, i.e. 16:9/16:10/ultrawide) use **6×2**; 4:3 and 5:4 use **3×4**. All layouts use 12 medium-font tabs, `width 90`, `border 2 1`, `blank 4` gaps. Wide labels are Version, General, Cpu, UI Scale, Graphics, Gameplay / Lighting, Network, Features, Cvars, Profile, WebLinks; narrow rows are Version, General, Cpu, UI Scale / Graphics, Gameplay, Lighting, Network / Features, Cvars, Profile, WebLinks.

Each `tabs/<page>.rmf` is a selector:
```rmf
<cinclude _sb_internal_tabs_wide sof_buddy/tabs/<page>_wide>
<cninclude _sb_internal_tabs_wide sof_buddy/tabs/<page>_narrow>
```
The wide files use `{tabs_row_prefix}`, the narrow files use `{tabs_row_prefix_narrow}`; both prefixes are recomputed at runtime so the rows stay centred. When the tab files are served, every tab `<text>` tag gets `talign center` injected; Scaled Menu centres the label at draw time with the engine's measured text width instead of padding the string with spaces. The `content_inset` / `content_inset_tall` macros use a dynamic 4:3 content width: at 1920×1080 the content is 1440 px wide with 240 px side spacers; at 4:3 the spacers are zero. The unit conversion back to authored 640×480 coordinates uses the current menu scale. Both macros emit a one-pixel-high blank: the side spacers are horizontal margins and must not contribute to the page's scrollable content height. Internal `sof_buddy/*` frames stay on the stock frame canvas; only their content uses `menuScale`. Only the active tab tint changes between pages.

Each F12 wrapper now has two sibling page frames:
```rmf
<cinclude _sb_internal_tabs_wide sof_buddy/nav_frame_<page>_wide>
<cninclude _sb_internal_tabs_wide sof_buddy/nav_frame_<page>_narrow>
<frame center_panel 640 0 page sof_buddy/<page>_content border 0 0 clear backfill clear>
```
The nav frame snippet is 42 px high for the wide 6×2 layout and 56 px for the narrow 3×4 layout; both are in stock frame-canvas units. `nav_<page>.rmf` is a small `<stm>` containing the tab include and a `sb_bg` backdrop. The nav is fixed; the content frame below owns the `vbar` and scrolls independently, so changing tabs never requires scrolling back to the top.

When video size changes, `update_layout_cvars(true)` recomputes runtime layout cvars used by tab-prefix `includecvar` blocks.

The Graphics **Video** section is generated by `internal_menus_refresh_vid_mode_list_rmf()` when `sof_buddy/texture` opens. It lists the active `_sp_cl_info_vid_mode` and a staged resolution list built from `_sp_cl_vid_mode_3..9` — the only `gl_mode` values SoF.exe accepts — falling back to `_sp_cl_info_vid_modes` when the per-mode cvars are unavailable. Cycling the list only updates `_sb_internal_vid_mode_pending`; **Apply Resolution** (`sofbuddy_apply_vid_mode`) copies it to `gl_mode`, runs `vid_restart`, and reopens the page. The live `gl_mode` is not changed while browsing, so a click cannot apply an unintended mode or reset the list mid-cycle.

When `vid_fullscreen` is on, the list is filtered to resolutions reported by `EnumDisplaySettings` for the current monitor, so legacy SoF entries such as 960×720 cannot make the renderer fall back to a window. Windowed mode keeps the full SoF list, and if the driver reports no usable modes the unfiltered list is used instead. The active mode is always appended as `(current)` when filtering would otherwise remove it. `_sb_internal_vid_mode_filter_note` shows the active list policy above the picker.

## Hooks/callbacks used

From `hooks/hooks.json`:
- `FS_LoadFile` (override): serve embedded RMF from `g_menu_internal_files` when path matches menu_library; otherwise fall through to original, injecting the 16:9 chrome into `_ns` wrappers on wide screens. It also serves `pics/menus/cursor/cursor.m32` from `_sofbuddy_cursor_style` (`0` vanilla from the numbered paks, `1` SoFPlus from `sofplus.pak` or the bundled copy). The default is SoFPlus when the SoFPlus DLL is loaded, otherwise Vanilla.
- `M_PushMenu` Pre: menu-disclaimer/update-prompt only (rewrite `start` to `sof_buddy/update_prompt` when updater queued); no loading signals.
- `M_PushMenu` Post: on menu disclaimer (`start`) push, consume queued startup-update prompt request and open prompt once; track current SoF Buddy menu for disabled-feature prompts.
- `M_ForceMenuOff` Post: clear the feature-prompt state when the menu system closes.
- `SCR_BeginLoadingPlaque` Post: when `!noPlaque`, push `loading/loading` and call `SCR_UpdateScreen(true)` (engine’s own push/update are NOP’d at 0x13AC7 / 0x13ACE).

From `callbacks/callbacks.json`:
- `EarlyStartup` (Post): load embedded library; NOP exe 0x13AC7 and 0x13ACE; resolve SCR_UpdateScreen at 0x15FA0.
- `PreCvarInit` (Post): install the default F12 binding before saved key bindings are loaded.
- `PostCvarInit` (Post): register runtime cvars and `sofbuddy_menu` / profile apply commands.

Cross-feature integration:
- `scaled_ui_base` calls `internal_menus_OnVidChanged()` from `vid_checkchanges_post()` so layout cvars stay in sync with current vid mode.

## Usage

```text
sofbuddy_menu loading
sofbuddy_menu sof_buddy
sofbuddy_menu sof_buddy/cpu
sofbuddy_menu sof_buddy/network
```

## Menu library

**CPU tab** (`cpu_content.rmf`) holds the frame-pacing controls: a **Framerate** section with a
`cl_maxfps` `<list>` (`Auto` + `ceil(1000/n)` for `n = 1…16, 20, 25, 30, 40, 100ms`, plus the engine default `30`, `cvar` + `match`), with no
display-refresh-specific FPS presets, plus a `gl_swapinterval` VSync `Off`/`On` list,
and `cl_maxfps 30` / `gl_swapinterval 0` folded into "Restore Perf Defaults". Below VSync, a live `Display` readout refreshed on every CPU-page open by `vsync_toggle`
shows a request picker generated from the modes the driver reports for the current
resolution (`Requested Display Refresh Rate`, `Auto`/`0` first; selecting a rate runs
`vid_restart`),
then the measured system truth (`Actual Display Refresh Rate`, theme-accent readout tint since it
is display-only); a static
`Fullscreen` row (`vid_fullscreen`); a sofplus-only `Window Border` row (`_sp_cl_vid_border`,
generated only when `findCvar` proves the cvar exists *and* the game is windowed — bible
`<cinclude>` tests values, not existence, so it can't do this job); and a mismatch warning (orange, via RMF `<cinclude>` on a
`_sb_internal_fps_cap_mismatch` flag) that appears only when VSync is on and the display could
deliver more than the cap allows. `Auto` is match value `923`.
With `list_match_fix` on (default), off-list values are preserved for general
cvar lists: the row shows the live cvar string, left-click goes to the
next-highest match entry, right-click to the next-lowest (numeric
leading-double order, else case-insensitive lex; wrap at the ends).
`cl_maxfps` is the exception while Exact FPS is off: `cl_maxfps_change`
normalizes every off-list write immediately to the largest listed legacy cap
not above it (e.g. `150` -> `143`, because `167` would use a 6ms budget and run
faster), so the row normally only sees listed values. This runs on
startup/config restore, console writes, and menu changes, not only when the CPU
page opens. Exact FPS keeps integer values in the `10`–`360` range.
Without the fix, off-list values resolved to fallback index 0, the widget
wrote `"923"`, and `cl_maxfps_change` rounded the pre-reset value (still in
`previous_cl_maxfps`) down to the largest listed whole-ms cap not above it,
so `923` could never be held; opening `sof_buddy/cpu` also pre-quantized
eagerly via `sofbuddy_quantize_cl_maxfps()` before parse so first paint
showed the settled value instead of the fallback label (still the path when
the fix is runtime-disabled). Every entry is at or above the `10` floor.
Deliberately no `<slider>` (decimals), no `<input>` (writes every keystroke), no menu
path to `0`. `cl_maxfps` is registered by `media_timers`, so picking a cap also retargets
the sleep/busy-wait budget.
RMF reference used here is the community RMF bible: `list` + `match` (parallel value list) + `cvar`
("associates a cvar with this area") is the correct form for a multi-valued cvar — with two hard
constraints, both verified against the engine's `list_c` methods *and* against live `sbtest_*`
experiments in `User/menus/`:
- `cvari` must only be combined with `match` when values stay inside `0 … labelCount-1`. The
  resolver returns the raw integer for `cvari` rows, but the normalize step still indexes
  `match[]` with it — the v8.9 `cvari cl_maxfps` row read `match[30]` of 11 entries and crashed
  the CPU tab. (`cvari` *without* `match` is safe: it falls into a clamped path. `cvar` +
  `match` is safe: bounded `strcmp` scan, fallback index 0 without the fix, `-1`
  (preserved, shown, no `Cvar_Set`) with `list_match_fix`. Both proven by the sbtest pages.)
- Without `list_match_fix`, a `<list>` must only wrap a cvar whose value domain is
  confined to its `match` set: the normalize step runs `Cvar_Set(name, match[index])`
  on layout, so opening the page can reset off-list values to `match[0]`
  (`cl_maxfps` was pre-quantized to a listed whole-ms cap before the page parsed
  for exactly this reason). With the fix, off-list `cvar`/`cvari` + `match`
  values are preserved (`GetMatchedValue` → `-1`, `SetValue` skips,
  `Draw` shows the live string, `Handle` goes to next-highest/lowest).
  (Entry count itself is irrelevant: the scan is count-bounded, and 16-entry `cl_showfps` /
  32-entry Crosshair ship.) See `src/features/list_match_fix/README.md`.

Menus under `menu_library/<name>/` are embedded and served directly from memory via the filesystem hooks.

| Menu | Purpose |
|------|---------|
| **loading** | Shown via SCR_BeginLoadingPlaque (engine loading plaque) and `loading_show_ui()` (e.g. http_maps). Pages `loading`, `loading_header`, `loading_files` kept slim: classic loading flow/progress, optional HTTP zip progress, and disconnect action. |
| **sof_buddy** | Main SoF Buddy menu set with tabbed top navigation and per-page content files named by tab (e.g. `main`, `cpu`, `network`, `social`, `sofbuddy`, `cvars` + `*_content`). **Cvars** tab (`cvars_content.rmf`) is a scrollable raw editor for every user-facing `_sofbuddy_*` cvar (value via `<ctext>`/`<input>`, default + description below each row); internal layout/status cvars are hidden. **Buddy** tab (`sofbuddy_content.rmf`) for loading-screen options (`_sofbuddy_loading_lock_input`, `_sofbuddy_loading_show_mapname`, `_sofbuddy_loading_show_download`), menu theme/hotkey/tooltips, and startup update-check toggle (`_sofbuddy_update_check_startup`). **Network** tab for HTTP provider mode selection and direct URL editing via RMF `<input>` fields for `_sofbuddy_http_maps_dl_*` / `_sofbuddy_http_maps_crc_*` plus updater feed URLs (`_sofbuddy_update_api_url`, `_sofbuddy_update_releases_url`); provider inputs can be collapsed via `_sofbuddy_http_show_providers`; includes startup update requester (`update_prompt`) when a newer release is found; plus `margin_backdrop.rmf` for margin/background composition. |

**Gameplay tab:** the Sensitivity area (`misc_content.rmf`) exposes editable `<input>` rows for `m_yaw`, `m_pitch`, `m_sensitivity_x` and `m_sensitivity_y`, plus `_sofbuddy_mouse_dpi`. The readout is computed in `sensitivity_menu.cpp` and refreshed from the `SCR_UpdateScreen` post hook while the menu is open. SoF scales mouse look by the current horizontal FOV:

```
degrees per count = m_yaw * m_sensitivity_x * (fov * (fov + 85)) / (95 * 180)
cm/360            = 360 * 2.54 / (m_yaw * m_sensitivity_x * fovFactor * DPI)
```

The `fovFactor` is 1.0 at the stock 95° FOV; `_sp_cl_vid_fov` (or the live `cl_refdef_fov_x`) supplies custom FOV. Raw mouse input and Windows 6/11 pointer speed both report one count per mouse count, so DPI is used directly. **Apply cm/360** (`sofbuddy_sens_apply_cm`) and **Apply inch/360** (`sofbuddy_sens_apply_inch`) solve the same equation for `m_yaw` and `m_pitch`, using `m_sensitivity_x` and `m_sensitivity_y` respectively so both axes match the entered distance.

The **Preset** list (`_sofbuddy_sens_preset`) auto-labels the current cm/360 band: `0` Unknown, then Aping ≤10, Very Fast ≤20, Fast ≤30, Medium ≤40, Slow ≤50, Very Slow ≤60, Tortoise ≤70, Sloth ≤80, Snail ≤90, and Minigod >90 cm. Clicking the list runs `sofbuddy_sens_preset_apply`, writes the band midpoint (5, 15, … 85, 95 cm) into both target fields, and applies it immediately. The band is chosen from the two-decimal cm/360 value so the label matches the readout. `list_match_fix` re-resolves this one list's cached index from its cvar before each draw, so the label follows live DPI/sensitivity/FOV changes while the page remains open; when the value cannot be calculated the list shows **Unknown**.

Three **save slots** (`_sofbuddy_sens_slot1` … `slot3`, `CVAR_SOFBUDDY_ARCHIVE`) preserve `m_yaw,m_pitch,m_sensitivity_x,m_sensitivity_y` before experimenting with presets. The selected slot is `_sofbuddy_sens_slot_selected` (0-2). `Save current` and `Load selected` run `sofbuddy_sens_slot save|load`; an explicit 1-based slot can be passed for console use (`sofbuddy_sens_slot load 2`). Slot status rows are runtime cvars that show the stored values and their cm/360 at the current DPI/FOV. DPI is intentionally global, not part of a slot.

**Version tab:** the page is split into a version/channel panel (`main_content.rmf`) and a separate release-list frame (`release_list_content.rmf`) with its own `<vbar>`. The list includes `_sb_internal_update_release_list_rmf`, generated clickable `<text>` rows for the **Stable** (master) and **Unstable** (unstable branch prerelease) channels plus release tags. Each row sets `_sofbuddy_update_target_tag` via `sofbuddy_update_target`; the current value is echoed live above. `Show older releases` is applied on the next **Refresh release list**, and the list is capped at 12 recent rows.

The Network tab also exposes a known-host list for `_sp_cl_master_gamespy`
when `master_server_fallback` is enabled. The selected host is passed directly
to SoFPlus and persists through its settings file; SoF Buddy does not probe or
rotate masters automatically.

## Editing menus

1. Edit files under `menu_library/<menu_name>/`.
2. Build (`make debug` or `make BUILD=release`).
3. `menu_data.cpp` is regenerated automatically by `tools/generate_menu_embed.py`.

## Notes

- Frame-loaded page files should include `<stm> ... </stm>`.
- `</vbar>` is not a valid closing token in this RMF dialect.
- `<list>` value mapping: `cvari` uses the cvar's integer value **directly as the label index**,
  so it is only safe when values stay inside `0 … labelCount-1` (all shipped `cvari` rows are
  `Off`/`On` pairs, `0`/`1`, or `0`…`3`). Anything sparse (`cl_maxfps` values `0,30,60,…,300`;
  `_sp_cl_vid_fov` values `0,1,90,…,111`) must use `cvar` + `match` instead, which looks the
  cvar string up in the match list. Using `cvari` for a sparse cvar reads out of bounds and
  crashes the page on open (this exact bug shipped once on the CPU tab's Framerate row).
