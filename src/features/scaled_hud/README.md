# Scaled HUD

## Purpose
Scales HUD elements (health, armor, ammo, inventory, scoreboard, CTF flag) to be readable on modern high-resolution displays. Provides independent scaling for different HUD components.

## Callbacks
- **RefDllLoaded** (Post, Priority: 60)
  - `scaledHud_RefDllLoaded()` - Installs custom detours for cropped pic vertex manipulation

## Hooks
None (screen dimensions are updated by scaled_ui_base's VID_CheckChanges Post hook).

## OverrideHooks
- **Draw_PicOptions** (SoF.exe)
  - `hkDraw_PicOptions()` - Scales HUD elements drawn with Draw_PicOptions (crosshair, etc.)
- **Draw_CroppedPicOptions** (SoF.exe)
  - `hkDraw_CroppedPicOptions()` - Scales cropped HUD elements (health, armor, ammo, inventory)
- **cInventory2_And_cGunAmmo2_Draw** (SoF.exe)
  - `hkcInventory2_And_cGunAmmo2_Draw()` - Scales inventory and ammo display
- **cHealthArmor2_Draw** (SoF.exe)
  - `hkcHealthArmor2_Draw()` - Scales health and armor display
- **cCountdown_Draw** (SoF.exe)
  - `hkcCountdown_Draw()` - Scales the countdown timer text with the HUD scale
- **cDMRanking_Draw** (SoF.exe)
  - `hkcDMRanking_Draw()` - Scales deathmatch ranking display
- **cCtfFlag_Draw** (SoF.exe)
  - `hkcCtfFlag_Draw()` - Sets render type for CTF flag scaling
- **SCR_ExecuteLayoutString** (SoF.exe)
  - `hkSCR_ExecuteLayoutString()` - Scales scoreboard elements

## CustomDetours
- **CroppedPic vertex functions** (ref.dll)
  - `my_glVertex2f_CroppedPic_1/2/3/4()` - Custom vertex scaling for cropped pic elements
  - Installed at runtime in `scaledHud_RefDllLoaded()`
  - Addresses: `ref.dll + 0x0000239E, 0x000023CC, 0x000023F6, 0x0000240E`

## Configuration CVars
- `_sofbuddy_hud_scale` - HUD element scaling factor (default: 1.0)
- `_sofbuddy_mods_ui_scale_mode` - Mod HUD layout scaling mode: `0` Inplace (center anchored per item, default), `1` Grouped
- `_sofbuddy_crossh_scale` - Crosshair scaling factor (default: 1.0)

## Dependencies
- **scaled_ui_base** - Uses shared Draw_StretchPic hook for CTF flag scaling
- Uses shared `glVertex2f` hook for vertex scaling
- Uses shared `g_activeDrawCall` and `g_activeRenderType` state for context tracking

## Technical Details

### HUD Component Scaling
Different HUD components use different scaling mechanisms:
- **Health/Armor/Ammo/Inventory**: Cropped pic vertex manipulation via custom ref.dll detours
- **Scoreboard / HUD layout strings**: Layout string scaling via `SCR_ExecuteLayoutString` hook
- **CTF Flag**: StretchPic scaling via shared `Draw_StretchPic` hook
- **Crosshair**: PicOptions scaling via `Draw_PicOptions` hook

### Layout String Scaling
`SCR_ExecuteLayoutString` measures layout items using their real text/image bounds (including `picn` image dimensions). The `_sofbuddy_mods_ui_scale_mode` cvar selects how they are scaled (default `0` = Inplace):

- **Inplace (`0`)** scales each layout item around its own center using its bounds and trusts the server's resolution-aware layout positions. No clustering or merging is applied.
- **Grouped (`1`)** clusters nearby items so adjacent tiles, backgrounds, and overlaid text share one transform.
- **Vanilla engine-placed / center-anchored layout** (`client_sb`, `spect_sb`, `team_sb`, `client_ctf_sb`, `*_team_sb` panels, and purely center-anchored layouts using only `xv`/`yv`) is exempt: it stays on the existing center-screen anchor multiplier path rather than using the mod Inplace/Grouped modes.

- Layouts are pre-scanned before drawing:
  - In Inplace mode each item keeps its center and is fitted/clamped on-screen independently.
  - In Grouped mode nearby items are clustered together so `picn`/`string` alignment stays intact.
  - Each cluster scales around its own center, keeping its position stable instead of drifting away from a screen edge.
  - If a scaled cluster would leave the screen, its scale is capped to fit and its offset is adjusted by only the minimum amount needed to keep it visible.
  - If two separately scaled clusters would overlap, they are merged and rescaled as one group so relative positions between them scale together.
- The `COM_Parse` post hook tracks layout coordinates, `altstring` x-advance, anchors, and item order; the vertex hooks apply the per-item transform while the engine parser runs.
- This is generic for all `svc_layout` content, including centered menus and scoreboards, without hard-coded scoreboard coordinate detection.

### Inventory Switch Animation
Weapon/item names use the same animated Y coordinate as the moving `frame_top` switch panel, preserving vanilla's fixed inset. Because `R_DrawFont` accepts integer coordinates, the fractional HUD-scale residual is carried into the font vertex hooks; otherwise Smooth scales quantize the text into alternating whole-pixel steps while the panel moves continuously.

### Render Type Tracking
The feature sets `g_activeRenderType` to identify which HUD component is being rendered:
- `HudCtfFlag` - CTF flag display
- `HudDmRanking` - Deathmatch ranking
- `HudInventory` - Inventory display
- `HudHealthArmor` - Health/armor display
- `Scoreboard` - Scoreboard display

This allows the shared `glVertex2f` hook to apply appropriate scaling based on context.

