// ui.cpp - the registry of clickable things (ui.h).
#include "ui.h"
#include "rlgl.h"
#include <cstring>
#include <string>
#include <vector>

namespace {
struct Entry { std::string label; Rectangle r; };
std::vector<Entry> cur, last;   // this frame's, the frame before's
}  // namespace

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
