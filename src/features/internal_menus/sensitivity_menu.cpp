#include "feature_config.h"

#if FEATURE_INTERNAL_MENUS

#include "shared.h"
#include "sensitivity_menu.h"
#include "sof_compat.h"
#include "util.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

cvar_t* g_mouse_dpi = nullptr;
cvar_t* g_target_cm360 = nullptr;
cvar_t* g_target_inch360 = nullptr;
cvar_t* g_preset = nullptr;
cvar_t* g_m_yaw = nullptr;
cvar_t* g_m_pitch = nullptr;
cvar_t* g_m_sensitivity_x = nullptr;
cvar_t* g_m_sensitivity_y = nullptr;
cvar_t* g_sp_fov = nullptr;
cvar_t* g_slot_cvars[3] = {nullptr, nullptr, nullptr};
cvar_t* g_slot_selected = nullptr;
bool g_sensitivity_ready = false;

const char* const kSlotCvarNames[3] = {
    "_sofbuddy_sens_slot1",
    "_sofbuddy_sens_slot2",
    "_sofbuddy_sens_slot3",
};
const char* const kSlotStatusNames[3] = {
    "_sofbuddy_sens_slot1_status",
    "_sofbuddy_sens_slot2_status",
    "_sofbuddy_sens_slot3_status",
};

void format_slot_status(int index, char* out, size_t out_size);

bool parse_positive(const char* text, float& out) {
    if (!text || !text[0]) {
        return false;
    }
    char* end = nullptr;
    const double value = std::strtod(text, &end);
    if (end == text) {
        return false;
    }
    while (end && (*end == ' ' || *end == '\t')) {
        ++end;
    }
    if (end && *end) {
        return false;
    }
    if (!std::isfinite(value) || value <= 0.0) {
        return false;
    }
    out = static_cast<float>(value);
    return true;
}

bool sanitize_component(const char* src, char* dst, size_t dst_size) {
    if (!src || !dst || dst_size == 0) {
        return false;
    }
    while (*src == ' ' || *src == '\t') {
        ++src;
    }
    size_t len = std::strlen(src);
    while (len > 0 && (src[len - 1] == ' ' || src[len - 1] == '\t')) {
        --len;
    }
    if (len == 0 || len >= dst_size || std::memchr(src, ',', len)) {
        return false;
    }
    std::memcpy(dst, src, len);
    dst[len] = '\0';
    return true;
}

bool split_slot_string(const char* text, char parts[4][64]) {
    if (!text || !text[0]) {
        return false;
    }
    int part = 0;
    size_t pos = 0;
    for (const char* p = text;; ++p) {
        if (*p == ',' || *p == '\0') {
            if (part >= 4 || pos == 0) {
                return false;
            }
            parts[part][pos] = '\0';
            while (pos > 0 && (parts[part][pos - 1] == ' ' || parts[part][pos - 1] == '\t')) {
                parts[part][--pos] = '\0';
            }
            size_t start = 0;
            while (parts[part][start] == ' ' || parts[part][start] == '\t') {
                ++start;
            }
            if (start > 0) {
                std::memmove(parts[part], parts[part] + start, std::strlen(parts[part] + start) + 1);
            }
            if (!parts[part][0]) {
                return false;
            }
            ++part;
            pos = 0;
            if (*p == '\0') {
                break;
            }
        } else {
            if (pos >= 63) {
                return false;
            }
            parts[part][pos++] = *p;
        }
    }
    return part == 4;
}

int selected_slot_index() {
    if (!g_slot_selected || !g_slot_selected->string) {
        return 0;
    }
    const int index = std::atoi(g_slot_selected->string);
    if (index < 0 || index > 2) {
        return 0;
    }
    return index;
}

/*
    SoF factors horizontal FOV into mouse look:
        (fov * (fov + 85)) / (95 * 180)
    which is exactly 1.0 at the stock 95 degree FOV. Read the live value so
    cm/360 stays correct when the player changes FOV.
*/
float current_fov_factor() {
    float fov = 95.0f;
    bool have_fov = false;

    const int* client_state = reinterpret_cast<const int*>(
        rvaToAbsExe(reinterpret_cast<void*>(0x001C1F00)));
    const bool in_game = client_state && *client_state == 8; // ca_active

    // In a map the engine's live refdef FOV is authoritative. Outside a map
    // the Gameplay FOV row's _sp_cl_vid_fov value is the best available
    // (0/1 mean the stock H95/V79 modes).
    if (in_game) {
        const float* live_fov = reinterpret_cast<const float*>(
            rvaToAbsExe(reinterpret_cast<void*>(0x001E8FE8)));
        if (live_fov) {
            const float value = *live_fov;
            if (std::isfinite(value) && value >= 60.0f && value <= 140.0f) {
                fov = value;
                have_fov = true;
            }
        }
    }

    if (!have_fov && g_sp_fov && std::isfinite(g_sp_fov->value) &&
        g_sp_fov->value >= 60.0f && g_sp_fov->value <= 140.0f) {
        fov = g_sp_fov->value;
        have_fov = true;
    }

    if (!have_fov) {
        const float* live_fov = reinterpret_cast<const float*>(
            rvaToAbsExe(reinterpret_cast<void*>(0x001E8FE8)));
        if (live_fov) {
            const float value = *live_fov;
            if (std::isfinite(value) && value >= 60.0f && value <= 140.0f) {
                fov = value;
            }
        }
    }

    return (fov * (fov + 85.0f)) / (95.0f * 180.0f);
}

/*
    cm/360 uses the horizontal chain the engine actually applies:
        degrees per count = m_yaw * m_sensitivity_x * fov_factor
    The raw input path and Windows 6/11 pointer speed both report one count
    per mouse count, so DPI can be used directly.
*/
bool compute_distance_for(const char* yaw_text, const char* sens_x_text,
                          float& cm_out, float& inch_out) {
    float dpi = 0.0f;
    float yaw = 0.0f;
    float sens_x = 0.0f;
    if (!g_mouse_dpi) {
        return false;
    }
    if (!parse_positive(g_mouse_dpi->string, dpi) ||
        !parse_positive(yaw_text, yaw) ||
        !parse_positive(sens_x_text, sens_x)) {
        return false;
    }

    const double fov_factor = current_fov_factor();
    const double counts_per_360 =
        360.0 / (static_cast<double>(yaw) * static_cast<double>(sens_x) * fov_factor);
    const double inches = counts_per_360 / static_cast<double>(dpi);
    const double cm = inches * 2.54;
    if (!std::isfinite(cm) || cm <= 0.0 || cm > 100000.0) {
        return false;
    }
    cm_out = static_cast<float>(cm);
    inch_out = static_cast<float>(inches);
    return true;
}

bool compute_360_distance(float& cm_out, float& inch_out) {
    if (!g_m_yaw || !g_m_sensitivity_x) {
        return false;
    }
    return compute_distance_for(g_m_yaw->string, g_m_sensitivity_x->string, cm_out, inch_out);
}

int preset_index_for_cm(float cm) {
    if (!(cm > 0.0f)) {
        return 0;
    }
    if (cm <= 10.0f) return 1;   // Aping
    if (cm <= 20.0f) return 2;   // Very Fast
    if (cm <= 30.0f) return 3;   // Fast
    if (cm <= 40.0f) return 4;   // Medium
    if (cm <= 50.0f) return 5;   // Slow
    if (cm <= 60.0f) return 6;   // Very Slow
    if (cm <= 70.0f) return 7;   // Tortoise
    if (cm <= 80.0f) return 8;   // Sloth
    if (cm <= 90.0f) return 9;   // Snail
    return 10;                   // Minigod
}

float preset_midpoint_cm(int index) {
    if (index >= 1 && index <= 9) {
        return 5.0f + static_cast<float>(index - 1) * 10.0f;
    }
    if (index == 10) {
        return 95.0f;
    }
    return 0.0f;
}

void set_runtime_string(const char* name, const char* value) {
    if (!detour_Cvar_Set2::oCvar_Set2 || !name || !value) {
        return;
    }
    detour_Cvar_Set2::oCvar_Set2(const_cast<char*>(name), const_cast<char*>(value), true);
}

void update_readouts() {
    if (!g_sensitivity_ready) {
        return;
    }

    char cm_text[32] = "-";
    char inch_text[32] = "-";
    char preset_text[8] = "0";
    float cm = 0.0f;
    float inches = 0.0f;
    if (compute_360_distance(cm, inches)) {
        std::snprintf(cm_text, sizeof(cm_text), "%.2f", cm);
        std::snprintf(inch_text, sizeof(inch_text), "%.2f", inches);
        // Keep the band label aligned with the two-decimal value shown above.
        const float rounded_cm = std::round(cm * 100.0f) / 100.0f;
        std::snprintf(preset_text, sizeof(preset_text), "%d", preset_index_for_cm(rounded_cm));
    }
    set_runtime_string("_sofbuddy_sens_cm360", cm_text);
    set_runtime_string("_sofbuddy_sens_inch360", inch_text);
    set_runtime_string("_sofbuddy_sens_preset", preset_text);

    for (int i = 0; i < 3; ++i) {
        char status[192];
        format_slot_status(i, status, sizeof(status));
        set_runtime_string(kSlotStatusNames[i], status);
    }
}

void apply_360_distance(bool inches) {
    if (!g_sensitivity_ready) {
        return;
    }

    cvar_t* target_cvar = inches ? g_target_inch360 : g_target_cm360;
    float dpi = 0.0f;
    float target = 0.0f;
    float sens_x = 0.0f;
    float sens_y = 0.0f;
    if (!target_cvar || !parse_positive(target_cvar->string, target)) {
        PrintOut(PRINT_BAD, "Sensitivity: enter a positive 360 distance first\n");
        return;
    }
    if (!parse_positive(g_mouse_dpi ? g_mouse_dpi->string : nullptr, dpi)) {
        PrintOut(PRINT_BAD, "Sensitivity: enter your mouse DPI first\n");
        return;
    }
    if (!parse_positive(g_m_sensitivity_x ? g_m_sensitivity_x->string : nullptr, sens_x) ||
        !parse_positive(g_m_sensitivity_y ? g_m_sensitivity_y->string : nullptr, sens_y)) {
        PrintOut(PRINT_BAD, "Sensitivity: m_sensitivity_x/y must be greater than zero\n");
        return;
    }

    const double target_cm = inches ? static_cast<double>(target) * 2.54 : static_cast<double>(target);
    const double fov_factor = current_fov_factor();
    const double denom_x =
        target_cm * static_cast<double>(dpi) * static_cast<double>(sens_x) * fov_factor;
    const double denom_y =
        target_cm * static_cast<double>(dpi) * static_cast<double>(sens_y) * fov_factor;
    const double yaw = (360.0 * 2.54) / denom_x;
    const double pitch = (360.0 * 2.54) / denom_y;
    if (!std::isfinite(yaw) || !std::isfinite(pitch) ||
        yaw <= 0.0 || pitch <= 0.0 || yaw >= 10.0 || pitch >= 10.0) {
        PrintOut(PRINT_BAD, "Sensitivity: 360 distance/DPI produced an invalid sensitivity\n");
        return;
    }

    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.6f", yaw);
    set_runtime_string("m_yaw", buffer);
    std::snprintf(buffer, sizeof(buffer), "%.6f", pitch);
    set_runtime_string("m_pitch", buffer);
    update_readouts();
}

void apply_preset(void) {
    if (!g_sensitivity_ready || !g_preset) {
        return;
    }
    const int index = std::atoi(g_preset->string);
    const float midpoint = preset_midpoint_cm(index);
    if (midpoint <= 0.0f) {
        return;
    }

    char cm_text[32];
    char inch_text[32];
    std::snprintf(cm_text, sizeof(cm_text), "%.2f", midpoint);
    std::snprintf(inch_text, sizeof(inch_text), "%.2f", midpoint / 2.54f);
    set_runtime_string("_sofbuddy_sens_target_cm360", cm_text);
    set_runtime_string("_sofbuddy_sens_target_inch360", inch_text);
    apply_360_distance(false);
}

bool save_slot(int index) {
    if (index < 0 || index >= 3 || !g_sensitivity_ready || !g_slot_cvars[index]) {
        return false;
    }
    char parts[4][64];
    if (!sanitize_component(g_m_yaw->string, parts[0], sizeof(parts[0])) ||
        !sanitize_component(g_m_pitch->string, parts[1], sizeof(parts[1])) ||
        !sanitize_component(g_m_sensitivity_x->string, parts[2], sizeof(parts[2])) ||
        !sanitize_component(g_m_sensitivity_y->string, parts[3], sizeof(parts[3]))) {
        PrintOut(PRINT_BAD, "Sensitivity: cannot save invalid/empty sensitivity values\n");
        return false;
    }

    float yaw = 0.0f;
    float pitch = 0.0f;
    float sens_x = 0.0f;
    float sens_y = 0.0f;
    if (!parse_positive(parts[0], yaw) || !parse_positive(parts[1], pitch) ||
        !parse_positive(parts[2], sens_x) || !parse_positive(parts[3], sens_y)) {
        PrintOut(PRINT_BAD, "Sensitivity: cannot save invalid/empty sensitivity values\n");
        return false;
    }

    char payload[256];
    std::snprintf(payload, sizeof(payload), "%s,%s,%s,%s",
                  parts[0], parts[1], parts[2], parts[3]);
    set_runtime_string(kSlotCvarNames[index], payload);
    update_readouts();
    PrintOut(PRINT_LOG, "Sensitivity: saved slot %d\n", index + 1);
    return true;
}

bool load_slot(int index) {
    if (index < 0 || index >= 3 || !g_slot_cvars[index]) {
        return false;
    }
    const char* stored = g_slot_cvars[index]->string;
    if (!stored || !stored[0]) {
        PrintOut(PRINT_BAD, "Sensitivity: slot %d is empty\n", index + 1);
        return false;
    }

    char parts[4][64];
    if (!split_slot_string(stored, parts)) {
        PrintOut(PRINT_BAD, "Sensitivity: slot %d is invalid\n", index + 1);
        return false;
    }
    float yaw = 0.0f;
    float pitch = 0.0f;
    float sens_x = 0.0f;
    float sens_y = 0.0f;
    if (!parse_positive(parts[0], yaw) || !parse_positive(parts[1], pitch) ||
        !parse_positive(parts[2], sens_x) || !parse_positive(parts[3], sens_y)) {
        PrintOut(PRINT_BAD, "Sensitivity: slot %d is invalid\n", index + 1);
        return false;
    }

    set_runtime_string("m_yaw", parts[0]);
    set_runtime_string("m_pitch", parts[1]);
    set_runtime_string("m_sensitivity_x", parts[2]);
    set_runtime_string("m_sensitivity_y", parts[3]);
    update_readouts();
    PrintOut(PRINT_LOG, "Sensitivity: loaded slot %d\n", index + 1);
    return true;
}

void format_slot_status(int index, char* out, size_t out_size) {
    if (!out || out_size == 0) {
        return;
    }
    if (index < 0 || index >= 3 || !g_slot_cvars[index] ||
        !g_slot_cvars[index]->string || !g_slot_cvars[index]->string[0]) {
        std::snprintf(out, out_size, "Empty");
        return;
    }

    char parts[4][64];
    if (!split_slot_string(g_slot_cvars[index]->string, parts)) {
        std::snprintf(out, out_size, "Invalid");
        return;
    }
    float yaw = 0.0f;
    float pitch = 0.0f;
    float sens_x = 0.0f;
    float sens_y = 0.0f;
    if (!parse_positive(parts[0], yaw) || !parse_positive(parts[1], pitch) ||
        !parse_positive(parts[2], sens_x) || !parse_positive(parts[3], sens_y)) {
        std::snprintf(out, out_size, "Invalid");
        return;
    }

    char distance_text[40] = "";
    float cm = 0.0f;
    float inches = 0.0f;
    if (compute_distance_for(parts[0], parts[2], cm, inches)) {
        std::snprintf(distance_text, sizeof(distance_text), "  (%.2f cm)", cm);
    }
    std::snprintf(out, out_size, "%.6g / %.6g / %.6g / %.6g%s",
                  yaw, pitch, sens_x, sens_y, distance_text);
}

void Cmd_SoFBuddy_Sensitivity_Slot_f(void) {
    if (!detour_Cmd_Argc::oCmd_Argc || !detour_Cmd_Argv::oCmd_Argv) {
        return;
    }
    if (detour_Cmd_Argc::oCmd_Argc() < 2) {
        PrintOut(PRINT_BAD, "Usage: sofbuddy_sens_slot save|load [slot 1-3]\n");
        return;
    }
    const char* action = detour_Cmd_Argv::oCmd_Argv(1);
    int index = selected_slot_index();
    if (detour_Cmd_Argc::oCmd_Argc() >= 3) {
        index = std::atoi(detour_Cmd_Argv::oCmd_Argv(2)) - 1;
        if (index < 0 || index > 2) {
            PrintOut(PRINT_BAD, "Sensitivity: slot must be 1-3\n");
            return;
        }
    }

    if (std::strcmp(action, "save") == 0) {
        save_slot(index);
    } else if (std::strcmp(action, "load") == 0) {
        load_slot(index);
    } else {
        PrintOut(PRINT_BAD, "Usage: sofbuddy_sens_slot save|load [slot 1-3]\n");
    }
}

void Cmd_SoFBuddy_Sensitivity_Apply_Cm_f(void) {
    apply_360_distance(false);
}

void Cmd_SoFBuddy_Sensitivity_Apply_Inch_f(void) {
    apply_360_distance(true);
}

void Cmd_SoFBuddy_Sensitivity_Apply_Preset_f(void) {
    apply_preset();
}

} // namespace

void sensitivity_menu_init(void) {
    if (!detour_Cvar_Get::oCvar_Get) {
        return;
    }

    g_mouse_dpi = detour_Cvar_Get::oCvar_Get(
        "_sofbuddy_mouse_dpi", "", CVAR_SOFBUDDY_ARCHIVE, nullptr);
    g_target_cm360 = detour_Cvar_Get::oCvar_Get(
        "_sofbuddy_sens_target_cm360", "", CVAR_SOFBUDDY_ARCHIVE, nullptr);
    g_target_inch360 = detour_Cvar_Get::oCvar_Get(
        "_sofbuddy_sens_target_inch360", "", CVAR_SOFBUDDY_ARCHIVE, nullptr);
    g_preset = detour_Cvar_Get::oCvar_Get("_sofbuddy_sens_preset", "0", 0, nullptr);
    for (int i = 0; i < 3; ++i) {
        g_slot_cvars[i] = detour_Cvar_Get::oCvar_Get(
            kSlotCvarNames[i], "", CVAR_SOFBUDDY_ARCHIVE, nullptr);
        detour_Cvar_Get::oCvar_Get(kSlotStatusNames[i], "Empty", 0, nullptr);
    }
    g_slot_selected = detour_Cvar_Get::oCvar_Get(
        "_sofbuddy_sens_slot_selected", "0", CVAR_SOFBUDDY_ARCHIVE, nullptr);

    detour_Cvar_Get::oCvar_Get("_sofbuddy_sens_cm360", "-", 0, nullptr);
    detour_Cvar_Get::oCvar_Get("_sofbuddy_sens_inch360", "-", 0, nullptr);

    g_m_yaw = detour_Cvar_Get::oCvar_Get("m_yaw", "0.022", CVAR_ARCHIVE, nullptr);
    g_m_pitch = detour_Cvar_Get::oCvar_Get("m_pitch", "0.022", CVAR_ARCHIVE, nullptr);
    g_m_sensitivity_x = detour_Cvar_Get::oCvar_Get(
        "m_sensitivity_x", "6", CVAR_ARCHIVE, nullptr);
    g_m_sensitivity_y = detour_Cvar_Get::oCvar_Get(
        "m_sensitivity_y", "6", CVAR_ARCHIVE, nullptr);
    g_sp_fov = detour_Cvar_Get::oCvar_Get("_sp_cl_vid_fov", "1", CVAR_ARCHIVE, nullptr);

    g_sensitivity_ready = g_mouse_dpi && g_target_cm360 && g_target_inch360 &&
                          g_preset && g_slot_cvars[0] && g_slot_cvars[1] &&
                          g_slot_cvars[2] && g_slot_selected &&
                          g_m_yaw && g_m_pitch &&
                          g_m_sensitivity_x && g_m_sensitivity_y;

    if (detour_Cmd_AddCommand::oCmd_AddCommand) {
        detour_Cmd_AddCommand::oCmd_AddCommand(
            const_cast<char*>("sofbuddy_sens_apply_cm"),
            Cmd_SoFBuddy_Sensitivity_Apply_Cm_f);
        detour_Cmd_AddCommand::oCmd_AddCommand(
            const_cast<char*>("sofbuddy_sens_apply_inch"),
            Cmd_SoFBuddy_Sensitivity_Apply_Inch_f);
        detour_Cmd_AddCommand::oCmd_AddCommand(
            const_cast<char*>("sofbuddy_sens_preset_apply"),
            Cmd_SoFBuddy_Sensitivity_Apply_Preset_f);
        detour_Cmd_AddCommand::oCmd_AddCommand(
            const_cast<char*>("sofbuddy_sens_slot"),
            Cmd_SoFBuddy_Sensitivity_Slot_f);
    }

    update_readouts();
}

void sensitivity_menu_tick(void) {
    update_readouts();
}

#endif
