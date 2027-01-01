#include "feature_config.h"

#if FEATURE_SCALED_CON || FEATURE_SCALED_HUD || FEATURE_SCALED_MENU || FEATURE_SCALED_UI_BASE

#include "sof_compat.h"
#include "util.h"
#include "../../scaled_ui_base/shared.h"
#include "runtime_features.h"
#if FEATURE_SCALED_MENU
#include "../../scaled_menu/shared.h"
#endif
#if FEATURE_MORE_CROSSHAIRS
#include "features/more_crosshairs/shared.h"
#endif

extern void(__stdcall * orig_glVertex2f)(float one, float two);

// Cinematic text/pics fall back to the intro-scaler scale when scaled menu claims them.
#if FEATURE_SCALED_MENU
static inline bool menuUniformActive(void) {
	return RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_MENU) &&
	       scaled_menu_uniform_actual_active();
}
#else
static inline bool menuUniformActive(void) {
	return false;
}
#endif

static int g_quadVertexIndex = 1;
static float g_quadXMidOffset;
static float g_quadYMidOffset;
static float g_quadXFirst;
static float g_quadYFirst;

static int g_tiledBgVertexIndex = 1;
static int g_tiledBgStartX;
static int g_tiledBgStartY;

static int g_cineVertexIndex = 1;
static float g_cineAnchorX;
static float g_cineAnchorY;

extern int g_croppedPicVertexIndex;

void resetGlVertexQuadState() {
    g_quadVertexIndex = 1;
    g_tiledBgVertexIndex = 1;
    g_cineVertexIndex = 1;
#if FEATURE_SCALED_HUD
    g_croppedPicVertexIndex = 1;
#endif
}

static inline void scaleVertexFromScreenCenter(float& x, float& y, float scale) {
    SOFBUDDY_ASSERT(orig_glVertex2f != nullptr);
    SOFBUDDY_ASSERT(scale > 0.0f);
    SOFBUDDY_ASSERT(current_vid_w > 0);
    SOFBUDDY_ASSERT(current_vid_h > 0);

    if (g_quadVertexIndex == 1) {
        g_quadXMidOffset = current_vid_w * 0.5f - x;
        g_quadYMidOffset = current_vid_h * 0.5f - y;
        g_quadXFirst = x;
        g_quadYFirst = y;
    }
    float final_x = x * scale - g_quadXFirst * (scale - 1) - g_quadXMidOffset * (scale - 1);
    float final_y = y * scale - g_quadYFirst * (scale - 1) - g_quadYMidOffset * (scale - 1);
    orig_glVertex2f(final_x, final_y);
    g_quadVertexIndex++;
    if (g_quadVertexIndex > 4) g_quadVertexIndex = 1;
}

#if FEATURE_SCALED_HUD
static inline void scaleLayoutAnchoredVertex(float& x, float& y, float scale) {
    SOFBUDDY_ASSERT(orig_glVertex2f != nullptr);
    SOFBUDDY_ASSERT(scale > 0.0f);
    SOFBUDDY_ASSERT(current_vid_w > 0);
    SOFBUDDY_ASSERT(current_vid_h > 0);

    if (g_layoutItemTransformActive) {
        const float itemScale = (g_layoutItemScale > 0.0f) ? g_layoutItemScale : scale;
        orig_glVertex2f(x * itemScale + g_layoutItemOffsetX,
                        y * itemScale + g_layoutItemOffsetY);
        return;
    }

    float pivotX = 0.0f;
    switch (g_layoutAnchorX) {
        case LayoutAnchorMode::Start:  pivotX = 0.0f; break;
        case LayoutAnchorMode::Center: pivotX = current_vid_w * 0.5f; break;
        case LayoutAnchorMode::End:    pivotX = static_cast<float>(current_vid_w); break;
    }

    float pivotY = 0.0f;
    switch (g_layoutAnchorY) {
        case LayoutAnchorMode::Start:  pivotY = 0.0f; break;
        case LayoutAnchorMode::Center: pivotY = current_vid_h * 0.5f; break;
        case LayoutAnchorMode::End:    pivotY = static_cast<float>(current_vid_h); break;
    }

    orig_glVertex2f(pivotX + (x - pivotX) * scale,
                    pivotY + (y - pivotY) * scale);
}

static inline bool tryScoreboardVertex(float& x, float& y) {
    if (g_activeRenderType == uiRenderType::Scoreboard) {
        scaleLayoutAnchoredVertex(x, y, hudScale);
        return true;
    }
    return false;
}
#endif

#if FEATURE_SCALED_HUD || FEATURE_SCALED_MENU
static inline void scaleCinematicVertex(float x, float y) {
    const int glyphPx = realFontSizes[REALFONT_MEDIUM];
    const float s = snap_font_scale_to_glyph_grid(fontScale, glyphPx);
    if (s == 1.0f) {
        orig_glVertex2f(x, y);
        return;
    }
    if (g_cineVertexIndex == 1) {
        g_cineAnchorX = x;
        g_cineAnchorY = y;
    }
    orig_glVertex2f(
        g_cineAnchorX + (x - g_cineAnchorX) * s,
        g_cineAnchorY + (y - g_cineAnchorY) * s);
    if (++g_cineVertexIndex > 4) g_cineVertexIndex = 1;
}
#endif

#if FEATURE_SCALED_CON
static void handleDrawCharVertex(float x, float y) {
    SOFBUDDY_ASSERT(orig_glVertex2f != nullptr);
#if FEATURE_SCALED_HUD
    if (tryScoreboardVertex(x, y)) return;
#endif
#if FEATURE_SCALED_HUD || FEATURE_SCALED_MENU
    // TYPEAMATIC: hkDraw_CharExtra scales char positions; scale the 8px quads too.
    if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_HUD) &&
        g_activeRenderType == uiRenderType::Cinematic) {
        scaleCinematicVertex(x, y);
        return;
    }
#endif
    if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_CON) &&
        g_activeRenderType == uiRenderType::Console &&
        g_activeDrawCall != DrawRoutineType::StretchPic) {
        SOFBUDDY_ASSERT(fontScale > 0.0f);
        const float s = console_font_scale(fontScale);
        orig_glVertex2f(x * s, y * s);
        return;
    }
    orig_glVertex2f(x, y);
}

void __stdcall my_glVertex2f_DrawChar_1(float x, float y) { handleDrawCharVertex(x, y); }
void __stdcall my_glVertex2f_DrawChar_2(float x, float y) { handleDrawCharVertex(x, y); }
void __stdcall my_glVertex2f_DrawChar_3(float x, float y) { handleDrawCharVertex(x, y); }
void __stdcall my_glVertex2f_DrawChar_4(float x, float y) { handleDrawCharVertex(x, y); }
#endif

#if FEATURE_SCALED_HUD || FEATURE_SCALED_MENU
static void handleStretchPicVertex(float x, float y) {
    SOFBUDDY_ASSERT(orig_glVertex2f != nullptr);
#if FEATURE_SCALED_HUD
    if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_HUD) &&
        g_activeRenderType == uiRenderType::Scoreboard) {
        scaleLayoutAnchoredVertex(x, y, hudScale);
        return;
    }
#endif
    if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_HUD) &&
        g_activeRenderType == uiRenderType::Cinematic) {
        scaleCinematicVertex(x, y);
        return;
    }
    orig_glVertex2f(x, y);
}

void __stdcall my_glVertex2f_StretchPic_1(float x, float y) { handleStretchPicVertex(x, y); }
void __stdcall my_glVertex2f_StretchPic_2(float x, float y) { handleStretchPicVertex(x, y); }
void __stdcall my_glVertex2f_StretchPic_3(float x, float y) { handleStretchPicVertex(x, y); }
void __stdcall my_glVertex2f_StretchPic_4(float x, float y) { handleStretchPicVertex(x, y); }

static void handleDrawPicVertex(float x, float y) {
    SOFBUDDY_ASSERT(orig_glVertex2f != nullptr);
#if FEATURE_SCALED_HUD
    if (tryScoreboardVertex(x, y)) return;
#endif
    if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_HUD) &&
        g_activeRenderType == uiRenderType::Cinematic) {
        scaleCinematicVertex(x, y);
        return;
    }
#if FEATURE_SCALED_MENU
    // <selection>'s Draw() emits each inventory icon through Draw_Pic at the stock
    // pitch and 1:1 size. Scale the quad around the selection origin so the icons
    // grow with the grid and stay inside the scaled column count.
    if (g_scaledMenuSelectionDrawActive && g_activeDrawCall == DrawRoutineType::Pic &&
        menuUniformActive()) {
        const float s = g_scaledMenuSelectionScale;
        if (s > 1.001f) {
            const float ox = static_cast<float>(g_scaledMenuSelectionOriginX);
            const float oy = static_cast<float>(g_scaledMenuSelectionOriginY);
            orig_glVertex2f(ox + (x - ox) * s, oy + (y - oy) * s);
            return;
        }
    }
#endif
    switch (g_currentPicCaller) {
#if FEATURE_SCALED_HUD
        case PicCaller::SCR_DrawCrosshair:
#if FEATURE_MORE_CROSSHAIRS
            if (g_quadVertexIndex == 1) more_crosshairs_apply_stock_tint_gl();
#endif
            if (RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_HUD)) {
                scaleVertexFromScreenCenter(x, y, crosshairScale);
                return;
            }
            break;
        case PicCaller::SCR_DrawCinemaScope: {
            if (!RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_HUD))
                break;
            const float s = effective_auto_scale(screen_y_scale);
            if (g_scaleCinematicPics && s != 1.0f && DrawPicWidth > 0 && DrawPicHeight > 0) {
                if (g_quadVertexIndex == 1) {
                    g_quadXFirst = x;
                    g_quadYFirst = y;
                    const float freeW = current_vid_w - (float)DrawPicWidth;
                    const float freeH = current_vid_h - (float)DrawPicHeight;
                    const float fx = freeW > 0.0f ? x / freeW : 0.5f;
                    const float fy = freeH > 0.0f ? y / freeH : 0.5f;
                    g_quadXMidOffset = fx * (current_vid_w - DrawPicWidth * s);
                    g_quadYMidOffset = fy * (current_vid_h - DrawPicHeight * s);
                }
                orig_glVertex2f(
                    g_quadXMidOffset + (x - g_quadXFirst) * s,
                    g_quadYMidOffset + (y - g_quadYFirst) * s);
                if (++g_quadVertexIndex > 4) g_quadVertexIndex = 1;
                return;
            }
            break;
        }
#endif
        default:
            if ((mainMenuBgTiled || g_tiledBackdropDrawing) &&
                RuntimeFeatures::Enabled(RuntimeFeatures::Feature::RUNTIME_FEATURE_SCALED_MENU)) {
                if (g_tiledBgVertexIndex == 1) {
                    g_tiledBgStartX = x;
                    g_tiledBgStartY = y;
                }
                if (g_tiledBgVertexIndex > 1 && g_tiledBgVertexIndex < 4)
                    x = g_tiledBgStartX + DrawPicWidth;
                if (g_tiledBgVertexIndex > 2)
                    y = g_tiledBgStartY + DrawPicHeight;
                orig_glVertex2f(x, y);
                g_tiledBgVertexIndex++;
                if (g_tiledBgVertexIndex > 4) {
                    g_tiledBgVertexIndex = 1;
                    DrawPicWidth = 0;
                    DrawPicHeight = 0;
                }
                return;
            }
            break;
    }
    orig_glVertex2f(x, y);
}

void __stdcall my_glVertex2f_DrawPic_1(float x, float y) { handleDrawPicVertex(x, y); }
void __stdcall my_glVertex2f_DrawPic_2(float x, float y) { handleDrawPicVertex(x, y); }
void __stdcall my_glVertex2f_DrawPic_3(float x, float y) { handleDrawPicVertex(x, y); }
void __stdcall my_glVertex2f_DrawPic_4(float x, float y) { handleDrawPicVertex(x, y); }
#endif

#if FEATURE_SCALED_HUD
static void handleDrawPicOptionsVertex(float x, float y) {
    SOFBUDDY_ASSERT(orig_glVertex2f != nullptr);
    if (tryScoreboardVertex(x, y)) return;
    if (g_currentPicOptionsCaller == PicOptionsCaller::SCR_DrawCrosshair) {
#if FEATURE_MORE_CROSSHAIRS
        if (g_quadVertexIndex == 1) more_crosshairs_apply_stock_tint_gl();
#endif
        scaleVertexFromScreenCenter(x, y, crosshairScale);
        return;
    }
    orig_glVertex2f(x, y);
}

void __stdcall my_glVertex2f_PicOptions_1(float x, float y) { handleDrawPicOptionsVertex(x, y); }
void __stdcall my_glVertex2f_PicOptions_2(float x, float y) { handleDrawPicOptionsVertex(x, y); }
void __stdcall my_glVertex2f_PicOptions_3(float x, float y) { handleDrawPicOptionsVertex(x, y); }
void __stdcall my_glVertex2f_PicOptions_4(float x, float y) { handleDrawPicOptionsVertex(x, y); }
#endif

#endif // FEATURE_SCALED_CON || FEATURE_SCALED_HUD || FEATURE_SCALED_MENU || FEATURE_SCALED_UI_BASE
