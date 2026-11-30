#include "feature_config.h"

#if FEATURE_LIST_MATCH_FIX

#include "generated_detours.h"
#include "util.h"
#include "../shared.h"

#include <cstring>

// Draw override: unmatched rows (-1) show the live cvar string instead of
// label[0]. We temporarily graft the cvar string onto display element 0
// (char* at +4, length at +8/+12 to cover both Len/Res orders), set index 0,
// run the original draw, then restore. Matched rows run the original.
void list_match_fix_draw(void* self,
                         detour_List_Draw::tList_Draw original) {
    if (!self || !original) return;
    using namespace list_match_fix;

    // The Gameplay sensitivity preset row is updated from code every frame,
    // so re-resolve its index from the cvar before drawing. Without this the
    // list would keep showing the band it had when the page was opened.
    void* bound_cvar = read_ptr(self, kCvarOff);
    if (bound_cvar && !read_int(self, kBitmaskOff) && match_count(self) > 0) {
        const char* cvar_name = *(const char**)((char*)bound_cvar + kCvarNameOff);
        if (cvar_name && std::strcmp(cvar_name, "_sofbuddy_sens_preset") == 0) {
            write_int(self, kIndexOff, resolve_match_index(self));
        }
    }

    if (read_int(self, kIndexOff) != kUnmatchedIndex) {
        original(self);
        return;
    }
    void* disp_first = read_ptr(self, kDispFirstOff);
    void* disp_last = read_ptr(self, kDispLastOff);
    void* cvar = read_ptr(self, kCvarOff);
    if (!disp_first || !disp_last || disp_last <= disp_first || !cvar) {
        return; // nothing safe to draw; skip rather than crash
    }
    const char* cvar_str = cvar_string_of(self);
    if (!cvar_str) cvar_str = "";
    const bool show_cvar_value = unmatched_value_should_be_shown_literally(cvar_str);

    char* elem0 = (char*)disp_first;
    char saved[kElemStride];
    if (show_cvar_value) {
        const size_t len = strlen(cvar_str);
        // Save original 16-byte element (MSVC string: allocator/? + Ptr + Len + Res).
        memcpy(saved, elem0, kElemStride);

        // Graft the cvar string; keep +0 (allocator) from the original element.
        *(const char**)(elem0 + kElemStrOff) = cvar_str;
        *(int*)(elem0 + 8) = (int)len;
        *(int*)(elem0 + 12) = (int)len;
    }
    write_int(self, kIndexOff, 0);

    original(self);

    if (show_cvar_value) memcpy(elem0, saved, kElemStride);
    write_int(self, kIndexOff, kUnmatchedIndex);
}

#endif // FEATURE_LIST_MATCH_FIX
