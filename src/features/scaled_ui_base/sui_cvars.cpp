/*
	Scaled UI - CVars
	
	This file contains all cvar declarations and registration for the scaled_ui feature.
	
	CVars:
	- _sofbuddy_font_scale: Manual font scale; values above the resolution max use max (default: 1.0)
	- _sofbuddy_console_size: Console size as fraction of screen (default: 0.5)
	- _sofbuddy_hud_scale: Manual HUD scale; values above the resolution max use max (default: 1.0)
	- _sofbuddy_mods_ui_scale_mode: Mod HUD layout scale mode 0=Inplace (center anchored per item), 1=Grouped (default: 0)
	- _sofbuddy_menu_scale: Manual menu scale; values above the resolution max use max (default: 1.0)
	- _sofbuddy_crossh_scale: Scale factor for crosshair textures (default: 1.0)
- _sofbuddy_icons_autoscale: Scale team icons + playernames with HUD scale (default: 0)
	- _sofbuddy_scale_round_auto: Snap cinematic image scale to round steps (default: 0)
	- _sofbuddy_scale_round_ratio: Round step for scale values (default: 0.25)
	- _sofbuddy_menu_tip_appear: milliseconds before a menu tooltip appears (default: 3750 = engine tip_duration 15000 / 4)
	- _sofbuddy_menu_font_size_style: F12 menu text preset 0=Small, 1=Normal, 2=Large, 3=Extra Large (default: 0)
*/

#include "feature_config.h"

#if FEATURE_SCALED_CON || FEATURE_SCALED_HUD || FEATURE_SCALED_MENU

#include "sof_buddy.h"
#include "sof_compat.h"
#include "generated_detours.h"
#include "runtime_features.h"
#include "sofbuddy_cfg.h"
#include "shared.h"
#include <cmath>
#include <cstdio>
#include <cstring>

cvar_t * _sofbuddy_scale_mode = NULL;

#if FEATURE_SCALED_CON
cvar_t * _sofbuddy_font_scale_pct = NULL;
cvar_t * _sofbuddy_font_scale = NULL;
cvar_t * _sofbuddy_console_size = NULL;
#endif
#if FEATURE_SCALED_MENU
cvar_t* _sofbuddy_menu_scale_pct = nullptr;
cvar_t* _sofbuddy_menu_scale = nullptr;
cvar_t* _sofbuddy_menu_tip_appear = nullptr;
cvar_t* _sofbuddy_menu_font_size_style = nullptr;
#endif
#if FEATURE_SCALED_HUD
cvar_t * _sofbuddy_hud_scale_pct = NULL;
cvar_t * _sofbuddy_hud_scale = NULL;
    cvar_t * _sofbuddy_mods_ui_scale_mode = NULL;
cvar_t * _sofbuddy_crossh_scale = NULL;
cvar_t * _sofbuddy_crossh_scale_auto = NULL;
cvar_t * _sofbuddy_scale_cinematic_pics = NULL;
cvar_t * _sofbuddy_icons_autoscale = NULL;
#endif
#if FEATURE_SCALED_CON || FEATURE_SCALED_HUD || FEATURE_SCALED_MENU
cvar_t * _sofbuddy_font_pack = NULL;
#endif

bool g_applyingScalePercent = false;
constexpr int kCvarInteger = 0x20;

static void refresh_scaled_cvar_ptrs(void) {
    if (cvar_t* cv = findCvar(const_cast<char*>("_sofbuddy_scale_mode"))) _sofbuddy_scale_mode = cv;
#if FEATURE_SCALED_CON
    if (cvar_t* cv = findCvar(const_cast<char*>("_sofbuddy_font_scale_pct"))) _sofbuddy_font_scale_pct = cv;
    if (cvar_t* cv = findCvar(const_cast<char*>("_sofbuddy_font_scale"))) _sofbuddy_font_scale = cv;
#endif
#if FEATURE_SCALED_HUD
    if (cvar_t* cv = findCvar(const_cast<char*>("_sofbuddy_hud_scale_pct"))) _sofbuddy_hud_scale_pct = cv;
    if (cvar_t* cv = findCvar(const_cast<char*>("_sofbuddy_hud_scale"))) _sofbuddy_hud_scale = cv;
    if (cvar_t* cv = findCvar(const_cast<char*>("_sofbuddy_mods_ui_scale_mode"))) _sofbuddy_mods_ui_scale_mode = cv;
#endif
#if FEATURE_SCALED_MENU
    if (cvar_t* cv = findCvar(const_cast<char*>("_sofbuddy_menu_scale_pct"))) _sofbuddy_menu_scale_pct = cv;
    if (cvar_t* cv = findCvar(const_cast<char*>("_sofbuddy_menu_scale"))) _sofbuddy_menu_scale = cv;
#endif
}

#if FEATURE_SCALED_CON
extern void fontscale_change(cvar_t * cvar);
extern void consolesize_change(cvar_t * cvar);
#endif
#if FEATURE_SCALED_MENU
extern void menuscale_change(cvar_t* cvar);
#endif
#if FEATURE_SCALED_HUD
extern void hudscale_change(cvar_t * cvar);
extern void crosshairscale_change(cvar_t * cvar);
extern void crosshair_scale_auto_change(cvar_t * cvar);
extern bool g_scaleCinematicPics;
static void scalecinematicpics_change(cvar_t * cvar) {
    g_scaleCinematicPics = cvar && cvar->value != 0.0f;
}
extern void apply_auto_crosshair_scale(void);
extern bool g_iconsAutoscale;
static void iconsautoscale_change(cvar_t * cvar) {
    g_iconsAutoscale = cvar && cvar->value != 0.0f;
}
#endif
extern void scale_round_auto_change(cvar_t * cvar);
extern void scale_round_ratio_change(cvar_t * cvar);
extern float auto_scale_resolution_ratio(void);
extern float auto_scale_resolution_ratio_font(void);
extern float auto_scale_resolution_ratio_hud(void);
extern float round_scale_value(float v);

static bool scale_mode_is_smooth_cvar(const cvar_t* cvar) {
	if (!cvar) return true;
	const char* text = cvar->string;
	if (text && text[0]) {
		if (!std::strcmp(text, "Smooth")) return true;
		if (!std::strcmp(text, "Integer")) return false;
		return std::atof(text) >= 0.5;
	}
	return cvar->value >= 0.5f;
}

bool scale_mode_is_smooth(void) {
	cvar_t* mode = findCvar(const_cast<char*>("_sofbuddy_scale_mode"));
	return scale_mode_is_smooth_cvar(mode ? mode : _sofbuddy_scale_mode);
}

#if FEATURE_SCALED_HUD
bool hud_layout_mode_is_grouped(void) {
	cvar_t* mode = findCvar(const_cast<char*>("_sofbuddy_mods_ui_scale_mode"));
	if (!mode) mode = _sofbuddy_mods_ui_scale_mode;
	if (!mode) return false;
	const char* text = mode->string;
	if (text && text[0]) {
		if (text[0] == 'g' || text[0] == 'G') return true;
		if (text[0] == 'i' || text[0] == 'I') return false;
		return std::atof(text) >= 0.5;
	}
	return mode->value >= 0.5f;
}
#endif

float scale_mode_apply(float scale) {
	if (g_applyingScalePercent)
		return scale;
	if (scale_mode_is_smooth())
		return scale;
	const float floored = std::floor(scale);
	return (floored < 1.0f) ? 1.0f : floored;
}

static float scale_smooth_value(float pct, float max_scale) {
	if (max_scale <= 1.0f || pct <= 0.0f)
		return 1.0f;
	if (max_scale < 2.0f)
		return 1.0f;
	if (pct >= 100.0f)
		return max_scale;
	const float raw = 1.0f + (max_scale - 1.0f) * (pct / 100.0f);
	if (raw < 2.0f)
		return std::round(raw);
	return raw;
}

static float scale_from_percent(float pct, float max_scale) {
	if (max_scale < 1.0f) max_scale = 1.0f;
	if (pct < 0.0f) pct = 0.0f;
	if (pct > 100.0f) pct = 100.0f;
	return scale_mode_apply(scale_smooth_value(pct, max_scale));
}

static void apply_percent_to_scale(cvar_t* pct, cvar_t* scale, float max_scale) {
	if (!pct || !scale || !detour_Cvar_Set2::oCvar_Set2) return;
	if (cvar_t* cv = findCvar(pct->name)) pct = cv;
	if (cvar_t* cv = findCvar(scale->name)) scale = cv;
	// In Integer mode the absolute scale cvar is authoritative; the percentage is
	// ignored. This callback still runs from Cvar_Get while the scale cvars are being
	// registered at startup, before the real video mode is known (max = 1x). It used to
	// recompute the absolute scale as 1x there and wipe a saved 2x/4x. Also skip while
	// the maximum is unknown; the effective scale is capped by the change callbacks.
	if (!scale_mode_is_smooth()) return;
	if (!std::isfinite(max_scale) || max_scale <= 1.0f) return;
	scale->flags &= ~kCvarInteger;
	char buf[32];
	std::snprintf(buf, sizeof(buf), "%.6g", scale_from_percent(pct->value, max_scale));
	g_applyingScalePercent = true;
	detour_Cvar_Set2::oCvar_Set2(scale->name, buf, true);
	g_applyingScalePercent = false;
}

static void font_scale_pct_change(cvar_t* cvar) {
	apply_percent_to_scale(cvar, _sofbuddy_font_scale, auto_scale_resolution_ratio_font());
}

static void hud_scale_pct_change(cvar_t* cvar) {
	apply_percent_to_scale(cvar, _sofbuddy_hud_scale, auto_scale_resolution_ratio_hud());
}

static void menu_scale_pct_change(cvar_t* cvar) {
	apply_percent_to_scale(cvar, _sofbuddy_menu_scale, auto_scale_resolution_ratio());
}

static void apply_integer_scale(cvar_t* scale, float max_scale) {
	if (!scale || !detour_Cvar_Set2::oCvar_Set2) return;
	if (cvar_t* cv = findCvar(scale->name)) scale = cv;
	float value = std::floor(scale->value);
	if (value < 1.0f) value = 1.0f;
	// Only clamp against a confidently known, at-least-2x video mode. During startup
	// and vid_restarts screen_y_scale passes through low/intermediate values (640x480,
	// 800x600, ...). Clamping there destroyed a saved 2x/4x preference (reset 2x at
	// 1080p, quit, restart -> 1x). The low mode's *effective* scale is still capped by
	// menuscale_change/fontscale_change/hudscale_change; the stored preference is left
	// intact so it survives a temporary mode switch. At >= 960p, clamp to the integer
	// maximum so switching from a higher resolution cannot leave an unreachable value.
	if (max_scale >= 2.0f) {
		const float int_max = std::floor(max_scale);
		if (int_max >= 1.0f && value > int_max) value = int_max;
	}
	char buf[32];
	std::snprintf(buf, sizeof(buf), "%.0f", value);
	if (std::strcmp(scale->string ? scale->string : "", buf) != 0)
		detour_Cvar_Set2::oCvar_Set2(scale->name, buf, true);
}

static void reapply_scale_percentages_for_mode(bool integer_mode) {
	refresh_scaled_cvar_ptrs();
#if FEATURE_SCALED_CON
	if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_CON)) {
		if (integer_mode)
			apply_integer_scale(_sofbuddy_font_scale, auto_scale_resolution_ratio_font());
		else if (_sofbuddy_font_scale_pct)
			font_scale_pct_change(_sofbuddy_font_scale_pct);
	}
#endif
#if FEATURE_SCALED_HUD
	if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_HUD)) {
		if (integer_mode)
			apply_integer_scale(_sofbuddy_hud_scale, auto_scale_resolution_ratio_hud());
		else if (_sofbuddy_hud_scale_pct)
			hud_scale_pct_change(_sofbuddy_hud_scale_pct);
		apply_auto_crosshair_scale();
	}
#endif
#if FEATURE_SCALED_MENU
	if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_MENU)) {
		if (integer_mode)
			apply_integer_scale(_sofbuddy_menu_scale, auto_scale_resolution_ratio());
		else if (_sofbuddy_menu_scale_pct)
			menu_scale_pct_change(_sofbuddy_menu_scale_pct);
	}
#endif
}

void reapply_scale_percentages(void) {
	reapply_scale_percentages_for_mode(!scale_mode_is_smooth());
}

static void scale_reset_default(cvar_t* pct, cvar_t* scale, float max_scale, bool integer_mode) {
	if (!detour_Cvar_Set2::oCvar_Set2) return;
	// Store the default percentage in both modes. In Smooth mode it drives the
	// absolute scale; in Integer mode it is only used after switching back to
	// Smooth. Leaving it untouched in Integer mode made a later Integer ->
	// Smooth switch resurrect the old scale after a reset.
	if (pct)
		detour_Cvar_Set2::oCvar_Set2(pct->name, const_cast<char*>("75"), true);
	if (integer_mode) {
		float value = std::round(1.0f + (max_scale - 1.0f) * 0.75f);
		if (value < 1.0f) value = 1.0f;
		if (max_scale >= 1.0f && value > max_scale) value = max_scale;
		char buf[32];
		std::snprintf(buf, sizeof(buf), "%.0f", value);
		if (scale)
			detour_Cvar_Set2::oCvar_Set2(scale->name, buf, true);
	} else {
		// Cvar_Set2 may not run the pct callback when the value is already 75,
		// so apply the default explicitly as well. This also corrects a stale
		// absolute scale left behind by an older Restore Scaling Defaults.
		apply_percent_to_scale(pct, scale, max_scale);
	}
}

static void Cmd_SoFBuddy_ScaleReset_f(void) {
	if (!detour_Cmd_Argc::oCmd_Argc || !detour_Cmd_Argv::oCmd_Argv) return;
	if (detour_Cmd_Argc::oCmd_Argc() < 2) return;
	// The reset handler saves the config immediately, and the save path flushes any
	// queued slider write first. Drop a stale queued value so it cannot overwrite the
	// reset default before it is written to disk.
	scaled_ui_slider_defer_cancel();
	const char* target = detour_Cmd_Argv::oCmd_Argv(1);
	if (!target) return;
	const bool integer_mode = !scale_mode_is_smooth();
	const bool all = std::strcmp(target, "all") == 0;
	bool matched = false;
#if FEATURE_SCALED_CON
	if (all || std::strcmp(target, "font") == 0) {
		scale_reset_default(_sofbuddy_font_scale_pct, _sofbuddy_font_scale, auto_scale_resolution_ratio_font(), integer_mode);
		matched = true;
		if (!all) {
			sofbuddy_cfg_save_now();
			return;
		}
	}
#endif
#if FEATURE_SCALED_HUD
	if (all || std::strcmp(target, "hud") == 0) {
		scale_reset_default(_sofbuddy_hud_scale_pct, _sofbuddy_hud_scale, auto_scale_resolution_ratio_hud(), integer_mode);
		matched = true;
		if (!all) {
			sofbuddy_cfg_save_now();
			return;
		}
	}
#endif
#if FEATURE_SCALED_MENU
	if (all || std::strcmp(target, "menu") == 0) {
		scale_reset_default(_sofbuddy_menu_scale_pct, _sofbuddy_menu_scale, auto_scale_resolution_ratio(), integer_mode);
		matched = true;
		if (!all) {
			sofbuddy_cfg_save_now();
			return;
		}
	}
#endif
	if (matched) sofbuddy_cfg_save_now();
}

static void scale_mode_change(cvar_t* cvar) {
	// A queued slider write from the previous mode must not land after the reapply.
	scaled_ui_slider_defer_cancel();
	if (cvar) _sofbuddy_scale_mode = cvar;
	refresh_scaled_cvar_ptrs();
	reapply_scale_percentages_for_mode(!scale_mode_is_smooth_cvar(cvar));
	scaled_ui_request_scale_reapply();
#if FEATURE_SCALED_MENU
	scaled_ui_request_menu_reload();
#endif
#if FEATURE_SCALED_HUD
	if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_HUD))
		apply_auto_crosshair_scale();
#endif
}

static void font_pack_change(cvar_t*) {
    if (detour_Cmd_ExecuteString::oCmd_ExecuteString)
        detour_Cmd_ExecuteString::oCmd_ExecuteString("vid_restart");
}

static void migrate_legacy_negative_scale(cvar_t* scale) {
	if (!scale || !detour_Cvar_Set2::oCvar_Set2) return;
	if (scale->value < 0.0f)
		detour_Cvar_Set2::oCvar_Set2(scale->name, const_cast<char*>("1"), true);
}

void create_scaled_ui_cvars(void) {
    _sofbuddy_scale_mode = detour_Cvar_Get::oCvar_Get("_sofbuddy_scale_mode", "1", CVAR_SOFBUDDY_ARCHIVE, scale_mode_change);
    if (detour_Cmd_AddCommand::oCmd_AddCommand)
        detour_Cmd_AddCommand::oCmd_AddCommand(const_cast<char*>("sofbuddy_scale_reset"), Cmd_SoFBuddy_ScaleReset_f);
#if FEATURE_SCALED_CON
    if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_CON)) {
    _sofbuddy_font_scale_pct = detour_Cvar_Get::oCvar_Get("_sofbuddy_font_scale_pct", "75", CVAR_SOFBUDDY_ARCHIVE, font_scale_pct_change);
    _sofbuddy_font_scale = detour_Cvar_Get::oCvar_Get("_sofbuddy_font_scale", "1", CVAR_SOFBUDDY_ARCHIVE, fontscale_change);
    migrate_legacy_negative_scale(_sofbuddy_font_scale);
    if (_sofbuddy_font_scale) _sofbuddy_font_scale->flags &= ~kCvarInteger;
    fontscale_change(_sofbuddy_font_scale);
    _sofbuddy_console_size = detour_Cvar_Get::oCvar_Get("_sofbuddy_console_size", "0.5", CVAR_SOFBUDDY_ARCHIVE, consolesize_change);
    detour_Cvar_Get::oCvar_Get("_sb_internal_font_scale_rounded", "1", 0, nullptr);
    }
#endif
#if FEATURE_SCALED_HUD
    if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_HUD)) {
    _sofbuddy_hud_scale_pct = detour_Cvar_Get::oCvar_Get("_sofbuddy_hud_scale_pct", "75", CVAR_SOFBUDDY_ARCHIVE, hud_scale_pct_change);
    _sofbuddy_hud_scale = detour_Cvar_Get::oCvar_Get("_sofbuddy_hud_scale", "1", CVAR_SOFBUDDY_ARCHIVE, hudscale_change);
    _sofbuddy_mods_ui_scale_mode = detour_Cvar_Get::oCvar_Get("_sofbuddy_mods_ui_scale_mode", "0", CVAR_SOFBUDDY_ARCHIVE, nullptr);
    migrate_legacy_negative_scale(_sofbuddy_hud_scale);
    if (_sofbuddy_hud_scale) _sofbuddy_hud_scale->flags &= ~kCvarInteger;
    hudscale_change(_sofbuddy_hud_scale);
    _sofbuddy_crossh_scale_auto = detour_Cvar_Get::oCvar_Get("_sofbuddy_crossh_scale_auto", "0", CVAR_SOFBUDDY_ARCHIVE, crosshair_scale_auto_change);
    crosshair_scale_auto_change(_sofbuddy_crossh_scale_auto);
    _sofbuddy_crossh_scale = detour_Cvar_Get::oCvar_Get("_sofbuddy_crossh_scale", "1", CVAR_SOFBUDDY_ARCHIVE, crosshairscale_change);
    crosshairscale_change(_sofbuddy_crossh_scale);
    _sofbuddy_scale_cinematic_pics = detour_Cvar_Get::oCvar_Get("_sofbuddy_scale_cinematic_pics", "1", CVAR_SOFBUDDY_ARCHIVE, scalecinematicpics_change);
    scalecinematicpics_change(_sofbuddy_scale_cinematic_pics);
    _sofbuddy_icons_autoscale = detour_Cvar_Get::oCvar_Get("_sofbuddy_icons_autoscale", "1", CVAR_SOFBUDDY_ARCHIVE, iconsautoscale_change);
    iconsautoscale_change(_sofbuddy_icons_autoscale);
    detour_Cvar_Get::oCvar_Get("_sb_internal_hud_scale_rounded", "1", 0, nullptr);
    }
#endif
#if FEATURE_SCALED_MENU
    if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_MENU)) {
    _sofbuddy_menu_scale_pct = detour_Cvar_Get::oCvar_Get("_sofbuddy_menu_scale_pct", "75", CVAR_SOFBUDDY_ARCHIVE, menu_scale_pct_change);
    _sofbuddy_menu_scale = detour_Cvar_Get::oCvar_Get("_sofbuddy_menu_scale", "1", CVAR_SOFBUDDY_ARCHIVE, menuscale_change);
    _sofbuddy_menu_tip_appear = detour_Cvar_Get::oCvar_Get("_sofbuddy_menu_tip_appear", "3750", CVAR_SOFBUDDY_ARCHIVE, nullptr);
    // SoF's stock tip_duration is 2500 ms and a tip becomes visible at duration/4.
    // Buddy sets tip_duration to 15000 ms, so the engine's own spawn gate is
    // 15000 / 4 = 3750 ms. The old Buddy defaults were 250/750/625; move 750 to
    // the 625 vanilla value once (guarded), then move 625 to the current 3750 ms
    // default once (guarded separately so a later deliberate 625 is kept).
    cvar_t* tip_appear_migrated = detour_Cvar_Get::oCvar_Get(
        "_sb_internal_tip_appear_vanilla_migrated", "0", CVAR_SOFBUDDY_ARCHIVE, nullptr);
    const bool tip_appear_vanilla_guard_unset =
        tip_appear_migrated && tip_appear_migrated->value == 0.0f;
    if (tip_appear_vanilla_guard_unset && detour_Cvar_Set2::oCvar_Set2) {
        if (_sofbuddy_menu_tip_appear && _sofbuddy_menu_tip_appear->value == 750.0f)
            detour_Cvar_Set2::oCvar_Set2(const_cast<char*>("_sofbuddy_menu_tip_appear"),
                                         const_cast<char*>("625"), true);
        detour_Cvar_Set2::oCvar_Set2(
            const_cast<char*>("_sb_internal_tip_appear_vanilla_migrated"),
            const_cast<char*>("1"), true);
    }
    cvar_t* tip_spawn_migrated = detour_Cvar_Get::oCvar_Get(
        "_sb_internal_tip_appear_spawn_migrated", "0", CVAR_SOFBUDDY_ARCHIVE, nullptr);
    if (tip_spawn_migrated && tip_spawn_migrated->value == 0.0f &&
        detour_Cvar_Set2::oCvar_Set2) {
        if (_sofbuddy_menu_tip_appear && _sofbuddy_menu_tip_appear->value == 625.0f)
            detour_Cvar_Set2::oCvar_Set2(const_cast<char*>("_sofbuddy_menu_tip_appear"),
                                         const_cast<char*>("3750"), true);
        detour_Cvar_Set2::oCvar_Set2(
            const_cast<char*>("_sb_internal_tip_appear_spawn_migrated"),
            const_cast<char*>("1"), true);
    }
    _sofbuddy_menu_font_size_style = detour_Cvar_Get::oCvar_Get("_sofbuddy_menu_font_size_style", "0", CVAR_SOFBUDDY_ARCHIVE, nullptr);
    migrate_legacy_negative_scale(_sofbuddy_menu_scale);
    if (_sofbuddy_menu_scale) _sofbuddy_menu_scale->flags &= ~kCvarInteger;
    menuscale_change(_sofbuddy_menu_scale);
    detour_Cvar_Get::oCvar_Get("_sb_internal_menu_scale_rounded", "1", 0, nullptr);
    }
#endif
#if FEATURE_SCALED_CON || FEATURE_SCALED_HUD || FEATURE_SCALED_MENU
    if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_CON) ||
        RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_HUD)) {
        _sofbuddy_font_pack = detour_Cvar_Get::oCvar_Get("_sofbuddy_font_pack", "0", CVAR_SOFBUDDY_ARCHIVE, nullptr);
        if (_sofbuddy_font_pack) _sofbuddy_font_pack->command = font_pack_change;
        detour_Cvar_Get::oCvar_Get("_sofbuddy_scale_round_ratio", "0.25", CVAR_SOFBUDDY_ARCHIVE, scale_round_ratio_change);
        detour_Cvar_Get::oCvar_Get("_sofbuddy_scale_round_auto", "0", CVAR_SOFBUDDY_ARCHIVE, scale_round_auto_change);
    }
#endif
    refresh_scaled_cvar_ptrs();
    reapply_scale_percentages();
}

#endif // FEATURE_SCALED_CON || FEATURE_SCALED_HUD || FEATURE_SCALED_MENU
