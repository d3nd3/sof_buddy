#include "feature_config.h"

#if FEATURE_SCALED_HUD

#include "util.h"
#include "generated_detours.h"
#include "../../scaled_ui_base/shared.h"
#include "../../scaled_ui_base/ref_gl_state.h"
#include <string.h>

LayoutAnchorMode g_layoutAnchorX = LayoutAnchorMode::Start;
LayoutAnchorMode g_layoutAnchorY = LayoutAnchorMode::Start;

static bool s_layoutParsing = false;
static int s_layoutSkipArgs = 0;

static void resetLayoutAnchorState(void) {
    g_layoutAnchorX = LayoutAnchorMode::Start;
    g_layoutAnchorY = LayoutAnchorMode::Start;
    s_layoutSkipArgs = 0;
}

static int layoutTokenArgCount(const char* token) {
    if (strcmp(token, "xl") == 0 || strcmp(token, "xr") == 0 ||
        strcmp(token, "xv") == 0 || strcmp(token, "yt") == 0 ||
        strcmp(token, "yb") == 0 || strcmp(token, "yv") == 0 ||
        strcmp(token, "picn") == 0 || strcmp(token, "string") == 0 ||
        strcmp(token, "altstring") == 0 || strcmp(token, "tc") == 0 ||
        strcmp(token, "ac") == 0) {
        return 1;
    }
    if (strcmp(token, "client_sb") == 0) return 6;
    if (strcmp(token, "client_ctf_sb") == 0) return 7;
    if (strcmp(token, "spect_sb") == 0) return 5;
    if (strcmp(token, "team_sb") == 0) return 4;
    if (strcmp(token, "client_conq_sb") == 0) return 4;
    if (strcmp(token, "ctf_team_sb") == 0) return 5;
    if (strcmp(token, "control_team_sb") == 0) return 5;
    return 0;
}

static bool layoutTokenSetsCenteredPanel(const char* token) {
    return strcmp(token, "client_sb") == 0 ||
           strcmp(token, "client_ctf_sb") == 0 ||
           strcmp(token, "spect_sb") == 0 ||
           strcmp(token, "team_sb") == 0 ||
           strcmp(token, "client_conq_sb") == 0 ||
           strcmp(token, "ctf_team_sb") == 0 ||
           strcmp(token, "control_team_sb") == 0;
}

char* scaled_hud_com_parse_post(char* result, char** data_p) {
    (void)data_p;
    if (!s_layoutParsing || !result) return result;

    if (s_layoutSkipArgs > 0) {
        --s_layoutSkipArgs;
        return result;
    }

    if (strcmp(result, "xl") == 0) {
        g_layoutAnchorX = LayoutAnchorMode::Start;
    } else if (strcmp(result, "xr") == 0) {
        g_layoutAnchorX = LayoutAnchorMode::End;
    } else if (strcmp(result, "xv") == 0) {
        g_layoutAnchorX = LayoutAnchorMode::Center;
    } else if (strcmp(result, "yt") == 0) {
        g_layoutAnchorY = LayoutAnchorMode::Start;
    } else if (strcmp(result, "yb") == 0) {
        g_layoutAnchorY = LayoutAnchorMode::End;
    } else if (strcmp(result, "yv") == 0) {
        g_layoutAnchorY = LayoutAnchorMode::Center;
    } else if (layoutTokenSetsCenteredPanel(result)) {
        g_layoutAnchorX = LayoutAnchorMode::Center;
        g_layoutAnchorY = LayoutAnchorMode::Center;
    }

    s_layoutSkipArgs = layoutTokenArgCount(result);
    return result;
}

void hkSCR_ExecuteLayoutString(char * text, detour_SCR_ExecuteLayoutString::tSCR_ExecuteLayoutString original) {
    SOFBUDDY_ASSERT(original != nullptr);

    resetGlVertexQuadState();
    ref_gl_cache_disable_blend();
    ref_gl_cache_sync();
    g_activeRenderType = uiRenderType::Scoreboard;
    resetLayoutAnchorState();
    s_layoutParsing = true;
    original(text);
    s_layoutParsing = false;
    resetLayoutAnchorState();
    g_activeRenderType = uiRenderType::None;
    resetGlVertexQuadState();
}

#endif // FEATURE_SCALED_HUD
