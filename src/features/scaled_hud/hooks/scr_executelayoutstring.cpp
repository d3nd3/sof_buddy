#include "feature_config.h"

#if FEATURE_SCALED_HUD

#include "util.h"
#include "generated_detours.h"
#include "../../scaled_ui_base/shared.h"
#include "../../scaled_ui_base/ref_gl_state.h"
#include <stdlib.h>
#include <string.h>

LayoutAnchorMode g_layoutAnchorX = LayoutAnchorMode::Start;
LayoutAnchorMode g_layoutAnchorY = LayoutAnchorMode::Start;

bool g_layoutItemTransformActive = false;
float g_layoutItemScale = 1.0f;
float g_layoutItemOffsetX = 0.0f;
float g_layoutItemOffsetY = 0.0f;

static bool s_layoutParsing = false;
static int s_layoutSkipArgs = 0;
static int s_pendingArgIndex = 0;
static int s_parseX = 0;
static int s_parseY = 0;

enum class LayoutPendingKind : unsigned char {
    None = 0,
    XAnchor,
    YAnchor,
    StringToken,
    AltStringToken,
    PicnToken,
    CenteredSbToken,
    Other
};

static LayoutPendingKind s_pendingKind = LayoutPendingKind::None;
static char s_pendingAnchorToken[4] = {0, 0, 0, 0};

static constexpr int kMaxLayoutItems = 512;

struct LayoutItemPlan {
    float scale;
    float offX;
    float offY;
};

struct LayoutPrepItem {
    float x, y, w, h;
};

static LayoutItemPlan s_itemPlans[kMaxLayoutItems];
static LayoutPrepItem s_prepItems[kMaxLayoutItems];
static int s_itemPlanCount = 0;
static bool s_useItemPlans = false;
static bool s_layoutVanillaAnchored = false;
static int s_liveItemIndex = 0;

static float layoutScreenW(void) {
    return current_vid_w > 0 ? static_cast<float>(current_vid_w) : 640.0f;
}
static float layoutScreenH(void) {
    return current_vid_h > 0 ? static_cast<float>(current_vid_h) : 480.0f;
}

static void resetLayoutAnchorState(void) {
    g_layoutAnchorX = LayoutAnchorMode::Start;
    g_layoutAnchorY = LayoutAnchorMode::Start;
    s_layoutSkipArgs = 0;
    s_pendingArgIndex = 0;
    s_parseX = 0;
    s_parseY = 0;
    s_pendingKind = LayoutPendingKind::None;
    s_pendingAnchorToken[0] = '\0';
}

static void resetLayoutItemTransform(void) {
    g_layoutItemTransformActive = false;
    g_layoutItemScale = 1.0f;
    g_layoutItemOffsetX = 0.0f;
    g_layoutItemOffsetY = 0.0f;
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

static void layoutTextExtent(const char* text, bool altString, float& outW, float& outH) {
    int chars = 0;
    if (text) {
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
            // Layout strings draw through Draw_String_Color: bytes below 0x20 are
            // palette control codes and consume no glyph/advance. altstring draws
            // one byte per column and advances x for every byte.
            if (altString || *p >= 0x20) ++chars;
        }
    }
    outW = static_cast<float>(chars * 8);
    outH = 8.0f;
}

static float layoutNearestPivot(float pos, float size, float extent) {
    const float center = pos + size * 0.5f;
    const float mid = extent * 0.5f;
    if (center < mid - 0.5f) return 0.0f;
    if (center > mid + 0.5f) return extent;
    return mid;
}

static LayoutItemPlan layoutBuildCenterPlan(float minX, float minY, float maxX, float maxY) {
    const float W = layoutScreenW();
    const float H = layoutScreenH();
    const float bw = maxX - minX;
    const float bh = maxY - minY;
    float eff = (hudScale > 0.0f) ? hudScale : 1.0f;
    if (bw > 0.5f) {
        const float fit = W / bw;
        if (fit < eff) eff = fit;
    }
    if (bh > 0.5f) {
        const float fit = H / bh;
        if (fit < eff) eff = fit;
    }
    if (eff < 1.0f) eff = 1.0f;

    LayoutItemPlan plan{eff, 0.0f, 0.0f};
    if (eff <= 1.0001f) return plan;

    const float cx = (minX + maxX) * 0.5f;
    const float cy = (minY + maxY) * 0.5f;
    float offX = cx * (1.0f - eff);
    float offY = cy * (1.0f - eff);

    // Keep the scaled item on-screen with the smallest possible shift.
    float sl = minX * eff + offX;
    float sr = maxX * eff + offX;
    if (sl < 0.0f) offX -= sl;
    sl = minX * eff + offX;
    sr = maxX * eff + offX;
    if (sr > W) offX -= (sr - W);

    float st = minY * eff + offY;
    float sb = maxY * eff + offY;
    if (st < 0.0f) offY -= st;
    st = minY * eff + offY;
    sb = maxY * eff + offY;
    if (sb > H) offY -= (sb - H);

    plan.scale = eff;
    plan.offX = offX;
    plan.offY = offY;
    return plan;
}

static void layoutSetItemBounds(float x, float y, float w, float h) {
    const float iw = (w > 0.5f) ? w : 0.0f;
    const float ih = (h > 0.5f) ? h : 0.0f;
    if (!hud_layout_mode_is_grouped()) {
        const LayoutItemPlan plan = layoutBuildCenterPlan(x, y, x + iw, y + ih);
        if (plan.scale > 1.0001f) {
            g_layoutItemScale = plan.scale;
            g_layoutItemOffsetX = plan.offX;
            g_layoutItemOffsetY = plan.offY;
            g_layoutItemTransformActive = true;
        } else {
            resetLayoutItemTransform();
        }
        return;
    }

    const float W = layoutScreenW();
    const float H = layoutScreenH();
    float eff = (hudScale > 0.0f) ? hudScale : 1.0f;

    if (w > 0.5f) {
        const float fit = W / w;
        if (fit < eff) eff = fit;
    }
    if (h > 0.5f) {
        const float fit = H / h;
        if (fit < eff) eff = fit;
    }
    if (eff < 1.0f) eff = 1.0f;
    if (eff <= 1.0001f) {
        resetLayoutItemTransform();
        return;
    }

    auto axisFits = [eff](float pos, float size, float off, float extent) {
        const float a = pos * eff + off;
        if (size > 0.5f)
            return a >= -0.5f && a + size * eff <= extent + 0.5f;
        return a >= -0.5f && a <= extent + 0.5f;
    };
    auto pivotForAnchor = [](LayoutAnchorMode mode, float extent) {
        switch (mode) {
            case LayoutAnchorMode::Start: return 0.0f;
            case LayoutAnchorMode::Center: return extent * 0.5f;
            case LayoutAnchorMode::End: return extent;
        }
        return 0.0f;
    };

    const float pivotX = pivotForAnchor(g_layoutAnchorX, W);
    const float pivotY = pivotForAnchor(g_layoutAnchorY, H);

    float offX = pivotX * (1.0f - eff);
    float offY = pivotY * (1.0f - eff);

    // If the chosen anchor would leave the scaled item off-screen, try the
    // item's own nearest side, then the center, before clamping.
    if (!axisFits(x, iw, offX, W)) {
        const float cand[2] = { layoutNearestPivot(x, iw, W), W * 0.5f };
        for (int i = 0; i < 2; ++i) {
            const float o = cand[i] * (1.0f - eff);
            if (axisFits(x, iw, o, W)) { offX = o; break; }
        }
    }
    if (!axisFits(y, ih, offY, H)) {
        const float cand[2] = { layoutNearestPivot(y, ih, H), H * 0.5f };
        for (int i = 0; i < 2; ++i) {
            const float o = cand[i] * (1.0f - eff);
            if (axisFits(y, ih, o, H)) { offY = o; break; }
        }
    }

    if (!axisFits(x, iw, offX, W)) {
        float targetX = x;
        if (iw > 0.0f) {
            float maxLeft = W - iw * eff;
            if (maxLeft < 0.0f) maxLeft = 0.0f;
            if (targetX > maxLeft) targetX = maxLeft;
        } else if (targetX > W) {
            targetX = W;
        }
        if (targetX < 0.0f) targetX = 0.0f;
        offX = targetX - x * eff;
    }
    if (!axisFits(y, ih, offY, H)) {
        float targetY = y;
        if (ih > 0.0f) {
            float maxTop = H - ih * eff;
            if (maxTop < 0.0f) maxTop = 0.0f;
            if (targetY > maxTop) targetY = maxTop;
        } else if (targetY > H) {
            targetY = H;
        }
        if (targetY < 0.0f) targetY = 0.0f;
        offY = targetY - y * eff;
    }

    g_layoutItemScale = eff;
    g_layoutItemOffsetX = offX;
    g_layoutItemOffsetY = offY;
    g_layoutItemTransformActive = true;
}

static void layoutApplyItemPlan(int x, int y, float w, float h) {
    if (s_layoutVanillaAnchored) {
        // Vanilla engine-placed layout panels keep the anchor/center-screen
        // scaling path instead of the mod Inplace/Grouped item modes.
        ++s_liveItemIndex;
        resetLayoutItemTransform();
        return;
    }
    if (s_useItemPlans && s_liveItemIndex >= 0 && s_liveItemIndex < s_itemPlanCount) {
        const LayoutItemPlan& plan = s_itemPlans[s_liveItemIndex];
        ++s_liveItemIndex;
        if (plan.scale > 1.0001f) {
            g_layoutItemScale = plan.scale;
            g_layoutItemOffsetX = plan.offX;
            g_layoutItemOffsetY = plan.offY;
            g_layoutItemTransformActive = true;
        } else {
            resetLayoutItemTransform();
        }
        return;
    }
    ++s_liveItemIndex;
    layoutSetItemBounds(static_cast<float>(x), static_cast<float>(y), w, h);
}

static void layoutPrepareTextItem(float x, float y, const char* text, bool altString) {
    if (!s_layoutParsing) return;
    float w = 0.0f, h = 0.0f;
    layoutTextExtent(text, altString, w, h);
    layoutApplyItemPlan(static_cast<int>(x), static_cast<int>(y), w, h);
}

static void layoutPicExtent(const char* name, float& outW, float& outH) {
    outW = 0.0f;
    outH = 0.0f;
    if (!name || !*name) return;
    void* image = scaled_ui_find_image(name);
    if (!image) return;
    const short iw = *reinterpret_cast<short*>(static_cast<char*>(image) + 0x44);
    const short ih = *reinterpret_cast<short*>(static_cast<char*>(image) + 0x46);
    if (iw > 0) outW = static_cast<float>(iw);
    if (ih > 0) outH = static_cast<float>(ih);
}

void layoutPreparePicItem(float x, float y, const char* name) {
    if (!s_layoutParsing) return;
    float w = 0.0f, h = 0.0f;
    layoutPicExtent(name, w, h);
    layoutApplyItemPlan(static_cast<int>(x), static_cast<int>(y), w, h);
}

static void layoutHandleArg(const char* arg) {
    if (!arg) arg = "";
    switch (s_pendingKind) {
        case LayoutPendingKind::XAnchor: {
            const int v = atoi(arg);
            const float W = layoutScreenW();
            if (strcmp(s_pendingAnchorToken, "xl") == 0) {
                s_parseX = v;
            } else if (strcmp(s_pendingAnchorToken, "xr") == 0) {
                s_parseX = static_cast<int>(W) + v;
            } else if (strcmp(s_pendingAnchorToken, "xv") == 0) {
                s_parseX = static_cast<int>(W * 0.5f) + v - 160;
            }
            break;
        }
        case LayoutPendingKind::YAnchor: {
            const int v = atoi(arg);
            const float H = layoutScreenH();
            if (strcmp(s_pendingAnchorToken, "yt") == 0) {
                s_parseY = v;
            } else if (strcmp(s_pendingAnchorToken, "yb") == 0) {
                s_parseY = static_cast<int>(H) + v;
            } else if (strcmp(s_pendingAnchorToken, "yv") == 0) {
                s_parseY = static_cast<int>(H * 0.5f) + v - 120;
            }
            break;
        }
        case LayoutPendingKind::CenteredSbToken: {
            const int v = atoi(arg);
            if (s_pendingArgIndex == 0) {
                s_parseX = static_cast<int>(layoutScreenW() * 0.5f) + v - 160;
            } else if (s_pendingArgIndex == 1) {
                s_parseY = static_cast<int>(layoutScreenH() * 0.5f) + v - 120;
                layoutApplyItemPlan(s_parseX, s_parseY, 160.0f, 32.0f);
            }
            break;
        }
        case LayoutPendingKind::StringToken:
            layoutPrepareTextItem(static_cast<float>(s_parseX), static_cast<float>(s_parseY), arg, false);
            break;
        case LayoutPendingKind::AltStringToken:
            layoutPrepareTextItem(static_cast<float>(s_parseX), static_cast<float>(s_parseY), arg, true);
            // The engine advances its layout x by 8 for every altstring byte.
            s_parseX += static_cast<int>(strlen(arg)) * 8;
            break;
        case LayoutPendingKind::PicnToken:
            layoutPreparePicItem(static_cast<float>(s_parseX), static_cast<float>(s_parseY), arg);
            break;
        default:
            break;
    }
}

char* scaled_hud_com_parse_post(char* result, char** data_p) {
    (void)data_p;
    if (!s_layoutParsing || !result) return result;

    if (s_layoutSkipArgs > 0) {
        layoutHandleArg(result);
        ++s_pendingArgIndex;
        --s_layoutSkipArgs;
        return result;
    }

    resetLayoutItemTransform();
    s_pendingKind = LayoutPendingKind::None;
    s_pendingArgIndex = 0;
    s_pendingAnchorToken[0] = '\0';

    const int argc = layoutTokenArgCount(result);
    if (strcmp(result, "xl") == 0 || strcmp(result, "xr") == 0 || strcmp(result, "xv") == 0) {
        if (strcmp(result, "xl") == 0) g_layoutAnchorX = LayoutAnchorMode::Start;
        else if (strcmp(result, "xr") == 0) g_layoutAnchorX = LayoutAnchorMode::End;
        else g_layoutAnchorX = LayoutAnchorMode::Center;
        s_pendingKind = LayoutPendingKind::XAnchor;
        strncpy(s_pendingAnchorToken, result, sizeof(s_pendingAnchorToken) - 1);
        s_pendingAnchorToken[sizeof(s_pendingAnchorToken) - 1] = '\0';
    } else if (strcmp(result, "yt") == 0 || strcmp(result, "yb") == 0 || strcmp(result, "yv") == 0) {
        if (strcmp(result, "yt") == 0) g_layoutAnchorY = LayoutAnchorMode::Start;
        else if (strcmp(result, "yb") == 0) g_layoutAnchorY = LayoutAnchorMode::End;
        else g_layoutAnchorY = LayoutAnchorMode::Center;
        s_pendingKind = LayoutPendingKind::YAnchor;
        strncpy(s_pendingAnchorToken, result, sizeof(s_pendingAnchorToken) - 1);
        s_pendingAnchorToken[sizeof(s_pendingAnchorToken) - 1] = '\0';
    } else if (strcmp(result, "string") == 0) {
        s_pendingKind = LayoutPendingKind::StringToken;
    } else if (strcmp(result, "altstring") == 0) {
        s_pendingKind = LayoutPendingKind::AltStringToken;
    } else if (strcmp(result, "picn") == 0) {
        s_pendingKind = LayoutPendingKind::PicnToken;
    } else if (layoutTokenSetsCenteredPanel(result)) {
        g_layoutAnchorX = LayoutAnchorMode::Center;
        g_layoutAnchorY = LayoutAnchorMode::Center;
        s_pendingKind = LayoutPendingKind::CenteredSbToken;
    } else {
        s_pendingKind = LayoutPendingKind::Other;
    }

    s_layoutSkipArgs = argc;
    return result;
}

static bool layoutBuildItemPlans(const char* text) {
    s_useItemPlans = false;
    s_layoutVanillaAnchored = false;
    s_itemPlanCount = 0;
    if (!text || !text[0] || !detour_COM_Parse::oCOM_Parse) return false;
    if (hudScale <= 1.0001f) return false;

    const size_t n = strlen(text);
    if (n >= 4095) return false;
    char copy[4096];
    memcpy(copy, text, n + 1);

    const float W = layoutScreenW();
    const float H = layoutScreenH();
    int px = 0;
    int py = 0;
    bool usesEdgeAnchor = false;
    bool usesCenterAnchor = false;
    char* p = copy;

    auto addItem = [](float x, float y, float w, float h) {
        if (s_itemPlanCount >= kMaxLayoutItems) return false;
        s_prepItems[s_itemPlanCount++].x = x;
        s_prepItems[s_itemPlanCount - 1].y = y;
        s_prepItems[s_itemPlanCount - 1].w = w;
        s_prepItems[s_itemPlanCount - 1].h = h;
        return true;
    };

    while (p && *p) {
        char* tok = detour_COM_Parse::oCOM_Parse(&p);
        if (!tok || !*tok) {
            if (!p) break;
            continue;
        }
        if (strcmp(tok, "xl") == 0) {
            char* a = detour_COM_Parse::oCOM_Parse(&p);
            px = atoi(a ? a : "0");
            usesEdgeAnchor = true;
        } else if (strcmp(tok, "xr") == 0) {
            char* a = detour_COM_Parse::oCOM_Parse(&p);
            px = static_cast<int>(W) + atoi(a ? a : "0");
            usesEdgeAnchor = true;
        } else if (strcmp(tok, "xv") == 0) {
            char* a = detour_COM_Parse::oCOM_Parse(&p);
            px = static_cast<int>(W * 0.5f) + atoi(a ? a : "0") - 160;
            usesCenterAnchor = true;
        } else if (strcmp(tok, "yt") == 0) {
            char* a = detour_COM_Parse::oCOM_Parse(&p);
            py = atoi(a ? a : "0");
            usesEdgeAnchor = true;
        } else if (strcmp(tok, "yb") == 0) {
            char* a = detour_COM_Parse::oCOM_Parse(&p);
            py = static_cast<int>(H) + atoi(a ? a : "0");
            usesEdgeAnchor = true;
        } else if (strcmp(tok, "yv") == 0) {
            char* a = detour_COM_Parse::oCOM_Parse(&p);
            py = static_cast<int>(H * 0.5f) + atoi(a ? a : "0") - 120;
            usesCenterAnchor = true;
        } else if (layoutTokenSetsCenteredPanel(tok)) {
            // Vanilla engine-placed scoreboard panels (client_sb, spect_sb, ...)
            // are positioned/scaled by the engine; leave them on the existing
            // anchor/center-screen path instead of mod Inplace/Grouped modes.
            s_layoutVanillaAnchored = true;
            return false;
        } else if (strcmp(tok, "string") == 0 || strcmp(tok, "altstring") == 0) {
            char* textArg = detour_COM_Parse::oCOM_Parse(&p);
            const bool isAlt = strcmp(tok, "altstring") == 0;
            const char* s = textArg ? textArg : "";
            float w = 0.0f, h = 0.0f;
            layoutTextExtent(s, isAlt, w, h);
            if (!addItem(static_cast<float>(px), static_cast<float>(py), w, h))
                return false;
            if (isAlt)
                px += static_cast<int>(strlen(s)) * 8;
        } else if (strcmp(tok, "picn") == 0) {
            char* picArg = detour_COM_Parse::oCOM_Parse(&p);
            float w = 0.0f, h = 0.0f;
            layoutPicExtent(picArg ? picArg : "", w, h);
            if (!addItem(static_cast<float>(px), static_cast<float>(py), w, h))
                return false;
        } else if (strcmp(tok, "tc") == 0 || strcmp(tok, "ac") == 0) {
            (void)detour_COM_Parse::oCOM_Parse(&p);
        }
    }

    if (!usesEdgeAnchor && usesCenterAnchor) {
        // Purely center-anchored layouts (vanilla scoreboard/help and other
        // engine-placed center-screen content) keep the basic center multiplier
        // path instead of the mod Inplace/Grouped modes.
        s_layoutVanillaAnchored = true;
        return false;
    }

    const int count = s_itemPlanCount;
    if (count <= 0) return false;

    if (!hud_layout_mode_is_grouped()) {
        // Inplace mode trusts the server's layout coordinates and scales each
        // item around its own center without clustering.
        for (int i = 0; i < count; ++i) {
            const float x0 = s_prepItems[i].x;
            const float y0 = s_prepItems[i].y;
            const float x1 = x0 + ((s_prepItems[i].w > 0.5f) ? s_prepItems[i].w : 0.0f);
            const float y1 = y0 + ((s_prepItems[i].h > 0.5f) ? s_prepItems[i].h : 0.0f);
            s_itemPlans[i] = layoutBuildCenterPlan(x0, y0, x1, y1);
        }
        s_useItemPlans = true;
        return true;
    }

    int parent[kMaxLayoutItems];
    for (int i = 0; i < count; ++i) parent[i] = i;
    auto find = [&parent](int a) {
        while (parent[a] != a) {
            parent[a] = parent[parent[a]];
            a = parent[a];
        }
        return a;
    };
    auto unite = [&parent, &find](int a, int b) {
        int ra = find(a), rb = find(b);
        if (ra != rb) parent[rb] = ra;
    };

    // Group nearby items (rows, background tiles, text over bars) so they
    // share one scale/offset transform and keep their internal alignment.
    constexpr float kGroupTolerance = 32.0f;
    for (int i = 0; i < count; ++i) {
        const float ax0 = s_prepItems[i].x;
        const float ay0 = s_prepItems[i].y;
        const float ax1 = ax0 + ((s_prepItems[i].w > 0.5f) ? s_prepItems[i].w : 1.0f);
        const float ay1 = ay0 + ((s_prepItems[i].h > 0.5f) ? s_prepItems[i].h : 1.0f);
        for (int j = i + 1; j < count; ++j) {
            const float bx0 = s_prepItems[j].x;
            const float by0 = s_prepItems[j].y;
            const float bx1 = bx0 + ((s_prepItems[j].w > 0.5f) ? s_prepItems[j].w : 1.0f);
            const float by1 = by0 + ((s_prepItems[j].h > 0.5f) ? s_prepItems[j].h : 1.0f);
            const float gapX = (ax0 > bx0 ? ax0 : bx0) - (ax1 < bx1 ? ax1 : bx1);
            const float gapY = (ay0 > by0 ? ay0 : by0) - (ay1 < by1 ? ay1 : by1);
            if (gapX <= kGroupTolerance && gapY <= kGroupTolerance)
                unite(i, j);
        }
    }

    float minXArr[kMaxLayoutItems];
    float minYArr[kMaxLayoutItems];
    float maxXArr[kMaxLayoutItems];
    float maxYArr[kMaxLayoutItems];
    float effArr[kMaxLayoutItems];
    float offXArr[kMaxLayoutItems];
    float offYArr[kMaxLayoutItems];
    bool hasArr[kMaxLayoutItems];

    for (;;) {
        for (int i = 0; i < count; ++i) hasArr[i] = false;

        for (int i = 0; i < count; ++i) {
            const int root = find(i);
            const float x0 = s_prepItems[i].x;
            const float y0 = s_prepItems[i].y;
            const float x1 = x0 + ((s_prepItems[i].w > 0.5f) ? s_prepItems[i].w : 0.0f);
            const float y1 = y0 + ((s_prepItems[i].h > 0.5f) ? s_prepItems[i].h : 0.0f);
            if (!hasArr[root]) {
                hasArr[root] = true;
                minXArr[root] = x0; minYArr[root] = y0;
                maxXArr[root] = x1; maxYArr[root] = y1;
            } else {
                if (x0 < minXArr[root]) minXArr[root] = x0;
                if (y0 < minYArr[root]) minYArr[root] = y0;
                if (x1 > maxXArr[root]) maxXArr[root] = x1;
                if (y1 > maxYArr[root]) maxYArr[root] = y1;
            }
        }

        for (int r = 0; r < count; ++r) {
            if (!hasArr[r]) continue;
            const float minX = minXArr[r], minY = minYArr[r];
            const float maxX = maxXArr[r], maxY = maxYArr[r];
            const float bw = maxX - minX;
            const float bh = maxY - minY;
            float eff = hudScale;
            if (bw > 0.5f) {
                const float fit = W / bw;
                if (fit < eff) eff = fit;
            }
            if (bh > 0.5f) {
                const float fit = H / bh;
                if (fit < eff) eff = fit;
            }
            if (eff < 1.0f) eff = 1.0f;

            const float cx = (minX + maxX) * 0.5f;
            const float cy = (minY + maxY) * 0.5f;
            float offX = cx * (1.0f - eff);
            float offY = cy * (1.0f - eff);

            // Keep the scaled group on-screen with the smallest possible shift.
            float sl = minX * eff + offX;
            float sr = maxX * eff + offX;
            if (sl < 0.0f) offX -= sl;
            sl = minX * eff + offX;
            sr = maxX * eff + offX;
            if (sr > W) offX -= (sr - W);

            float st = minY * eff + offY;
            float sb = maxY * eff + offY;
            if (st < 0.0f) offY -= st;
            st = minY * eff + offY;
            sb = maxY * eff + offY;
            if (sb > H) offY -= (sb - H);

            effArr[r] = eff;
            offXArr[r] = offX;
            offYArr[r] = offY;
        }

        // If two separately anchored groups would overlap after scaling,
        // merge them so relative positions between them scale together too.
        int mergeA = -1, mergeB = -1;
        for (int a = 0; a < count && mergeA < 0; ++a) {
            if (!hasArr[a]) continue;
            const float al = minXArr[a] * effArr[a] + offXArr[a];
            const float ar = maxXArr[a] * effArr[a] + offXArr[a];
            const float at = minYArr[a] * effArr[a] + offYArr[a];
            const float ab = maxYArr[a] * effArr[a] + offYArr[a];
            for (int b = a + 1; b < count; ++b) {
                if (!hasArr[b]) continue;
                const float bl = minXArr[b] * effArr[b] + offXArr[b];
                const float br = maxXArr[b] * effArr[b] + offXArr[b];
                const float bt = minYArr[b] * effArr[b] + offYArr[b];
                const float bb = maxYArr[b] * effArr[b] + offYArr[b];
                const float overlapX = ((ar < br) ? ar : br) - ((al > bl) ? al : bl);
                const float overlapY = ((ab < bb) ? ab : bb) - ((at > bt) ? at : bt);
                if (overlapX > 0.5f && overlapY > 0.5f) {
                    mergeA = a;
                    mergeB = b;
                    break;
                }
            }
        }

        if (mergeA < 0) {
            for (int i = 0; i < count; ++i) {
                const int root = find(i);
                s_itemPlans[i].scale = effArr[root];
                s_itemPlans[i].offX = offXArr[root];
                s_itemPlans[i].offY = offYArr[root];
            }
            break;
        }
        unite(mergeA, mergeB);
    }

    s_useItemPlans = true;
    return true;
}

void hkSCR_ExecuteLayoutString(char * text, detour_SCR_ExecuteLayoutString::tSCR_ExecuteLayoutString original) {
    SOFBUDDY_ASSERT(original != nullptr);

    resetGlVertexQuadState();
    ref_gl_cache_disable_blend();
    ref_gl_cache_sync();
    g_activeRenderType = uiRenderType::Scoreboard;
    resetLayoutAnchorState();
    resetLayoutItemTransform();
    s_liveItemIndex = 0;
    s_layoutVanillaAnchored = false;
    s_useItemPlans = layoutBuildItemPlans(text);
    s_layoutParsing = true;
    original(text);
    s_layoutParsing = false;
    s_useItemPlans = false;
    s_layoutVanillaAnchored = false;
    s_itemPlanCount = 0;
    resetLayoutAnchorState();
    resetLayoutItemTransform();
    g_activeRenderType = uiRenderType::None;
    resetGlVertexQuadState();
}

#endif // FEATURE_SCALED_HUD
