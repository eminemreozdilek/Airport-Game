// ui.cpp - the registry of clickable things (ui.h).
#include "ui.h"
#include "mobile.h"
#include "rlgl.h"
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace {
struct Entry { std::string label; Rectangle r; };
std::vector<Entry> cur, last;   // this frame's, the frame before's
}  // namespace

bool gPixelFont = false;

const Font* uiFont(int k) {
    static Font fonts[5];
    static bool tried[5] = {}, ok[5] = {};
    static float fontU = 0;
    if (gPixelFont || k < 1 || k > 4 || !IsWindowReady()) return nullptr;
    if (fontU != U) {   // the UI size changed (phones: A- / A+): the faces are drawn at their own pixel size
        for (int i = 0; i < 5; i++) {
            if (ok[i]) UnloadFont(fonts[i]);
            tried[i] = ok[i] = false;
        }
        fontU = U;
    }
    if (!tried[k]) {
        tried[k] = true;
        // bold strokes read better on the dark blue panels than the regular weight
#ifdef __ANDROID__
        // packed in the app (its assets), read from the APK
        static std::vector<unsigned char> ttf;
        if (ttf.empty()) mobileAsset("DejaVuSansMono-Bold.ttf", ttf);
        if (!ttf.empty()) {
            Font f = LoadFontFromMemory(".ttf", ttf.data(), (int)ttf.size(), (int)(12 * U * k + 0.5f), nullptr, 0);
            if (f.texture.id != 0 && f.glyphCount >= 90) {
                SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
                fonts[k] = f;
                ok[k] = true;
            }
        }
        for (const char* path : std::initializer_list<const char*>{}) {
#else
        for (const char* path : {"C:/Windows/Fonts/consolab.ttf", "C:/Windows/Fonts/consola.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf"}) {
            if (!FileExists(path)) continue;
#endif
            Font f = LoadFontEx(path, (int)(12 * U * k + 0.5f), nullptr, 0);
            if (f.texture.id == 0 || f.glyphCount < 90) continue;
            SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
            fonts[k] = f;
            ok[k] = true;
            break;
        }
    }
    return ok[k] ? &fonts[k] : nullptr;
}

void uiNote(const char* label, Rectangle r) {
    if (label && *label) cur.push_back({label, r});
}

bool uiFind(const char* label, Rectangle* r) {
    for (auto* v : {&cur, &last})
        for (auto& e : *v)
            if (e.label == label) {
                if (r) *r = e.r;
                return true;
            }
    return false;
}

void uiNewFrame() {
    last.swap(cur);
    cur.clear();
}

Image grabScreen() {
    rlDrawRenderBatchActive();
    int w = GetRenderWidth(), h = GetRenderHeight();
    Image img = {rlReadScreenPixels(w, h), w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    return img;
}
