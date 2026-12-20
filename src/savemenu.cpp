// savemenu.cpp - see savemenu.h.
#include "savemenu.h"
#include "gfx.h"
#include "mobile.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>

using namespace gfx;

namespace {

std::string when(double t) {
    time_t s = (time_t)t, now = time(nullptr);
    double ago = difftime(now, s);
    if (ago >= 0 && ago < 60) return "just now";
    if (ago >= 0 && ago < 3600) return TextFormat("%d min ago", (int)(ago / 60));
    char b[40];
    struct tm* l = localtime(&s);
    if (!l) return "";
    strftime(b, sizeof b, "%d %b %Y, %H:%M", l);
    return b;
}

}  // namespace

void SaveMenu::open(bool s, const std::string& d, const std::string& t, bool can) {
    saving = s && can;
    dir = d;
    title = t;
    canSave = can;
    file.clear();
    error.clear();
    confirm.clear();
    scroll = 0;
    typing = saving;
    read();
}

void SaveMenu::read() {
    list = listSaves(dir);
    forgetFilePictures();
}

SaveMenu::Act SaveMenu::frame() {
    const float W = (float)GetScreenWidth(), H = (float)GetScreenHeight();
    ClearBackground(kPage);
    begin(GetMousePosition());
    Act act = Stay;
    const float x0 = 34 * U + mobileLeft();
    float y = 24 * U;
    icon(saving ? Ico::Save : Ico::Folder, x0, y, 34, kBlue);
    text(saving ? "Save the game" : "Saved games", x0 + 48 * U, y + 6 * U, 24, kText);
    float tx = W - 34 * U - 110 * U;
    if (button({tx, y, 110 * U, 34 * U}, "Back", Ico::Left, Plain, "BACK")) act = Back;
    if (canSave) {
        tx -= 248 * U;
        if (button({tx, y, 116 * U, 34 * U}, "Save", Ico::Save, saving ? On : Plain)) { saving = typing = true; confirm.clear(); }
        if (button({tx + 122 * U, y, 116 * U, 34 * U}, "Load", Ico::Folder, saving ? Plain : On)) { saving = typing = false; confirm.clear(); }
    }
    y += 54 * U;
    if (!error.empty()) {
        Rectangle r = {x0, y, W - 2 * x0, 36 * U};
        box(r, 9, {96, 34, 42, 255});
        icon(Ico::Warn, r.x + 12 * U, r.y + 8 * U, 20, WHITE);
        text(error, r.x + 42 * U, r.y + 11 * U, 13.5f, WHITE);
        y += 46 * U;
    }
    if (saving) {   // under which name
        Rectangle r = {x0, y, W - 2 * x0, 62 * U};
        box(r, 11, kPanel);
        text("Name", r.x + 18 * U, r.y + 22 * U, 15, kDim);
        Rectangle f = {r.x + 78 * U, r.y + 13 * U, std::min(460 * U, r.width - 300 * U), 36 * U};
        box(f, 7, {10, 16, 29, 255});
        gfx::frame(f, 7, 1.5f, typing ? kBlue : kLine);
        text(title + (typing && fmod(GetTime(), 1.0) < 0.5 ? "|" : ""), f.x + 12 * U, f.y + 10 * U, 16, kText);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) typing = hot(f) || !hot(r);
        if (typing) {
            for (int c = GetCharPressed(); c > 0; c = GetCharPressed())
                if (c >= 32 && c < 127 && title.size() < 40) title += (char)c;
            if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !title.empty()) title.pop_back();
        }
        std::string to = saveFileFor(dir, title);
        const SaveInfo* same = nullptr;
        for (auto& i : list) if (i.file == to) same = &i;
        bool ok = !title.empty();
        Rectangle b = {f.x + f.width + 14 * U, f.y, 168 * U, f.height};
        if ((button(b, same ? "Save over it" : "Save", Ico::Save, ok ? (same ? Primary : Good) : Off, "SAVE NOW", 15) || (ok && IsKeyPressed(KEY_ENTER))) && ok) { file = to; act = Save; }
        if (same) text("A game with this name is there already.", b.x + b.width + 16 * U, f.y + 11 * U, 12.5f, kYellow);
        y += 76 * U;
    }

    // ---- the cards
    const float g = 14 * U;
    Rectangle area = {x0, y, W - 2 * x0 + 10 * U, H - y - 20 * U};
    int cols = std::max(1, (int)((area.width + g) / (300 * U + g)));
    float cw = (area.width - 10 * U - (cols - 1) * g) / cols, ph = cw * 9 / 16, ch = ph + 112 * U;
    float off = scrollbar(area, ((int)list.size() + cols - 1) / cols * (ch + g), scroll);
    if (list.empty()) {
        textC("No saved game yet.", {area.x, area.y + 60 * U, area.width, 30 * U}, 18, kDim);
        textC("The game also saves by itself every few minutes, and when you leave it.", {area.x, area.y + 92 * U, area.width, 24 * U}, 13, kFaint);
    }
    clip(area);
    bool again = false;
    for (size_t k = 0; k < list.size(); k++) {
        const SaveInfo& i = list[k];
        Rectangle r = {area.x + (float)(k % cols) * (cw + g), area.y + (float)(k / cols) * (ch + g) - off, cw, ch};
        if (r.y + ch < area.y || r.y > area.y + area.height) continue;
        bool bad = !i.problem.empty();
        box(r, 12, hot(r) ? kCardHi : kCard);
        Rectangle pic = {r.x + 8 * U, r.y + 8 * U, cw - 16 * U, ph - 8 * U};
        filePicture(i.file + TextFormat("%.0f", i.savedAt), i.picW, i.picH, i.pic, pic);
        if (i.autosave || i.old) {
            const char* s = i.old ? "old file: design, contracts, books" : "saved by itself";
            float w = textW(s, 11.5f) + 16 * U;
            box({pic.x + 6 * U, pic.y + 6 * U, w, 19 * U}, 6, {10, 18, 30, 220});
            text(s, pic.x + 14 * U, pic.y + 10 * U, 11.5f, i.old ? kOrange : kTeal);
        }
        float x = r.x + 13 * U, w = cw - 26 * U, yy = r.y + ph + 8 * U;
        text(cut(i.title, w - 110 * U, 15), x, yy, 15, kText);
        textR(when(i.savedAt), x + w, yy + 2 * U, 11.5f, kFaint);
        yy += 23 * U;
        if (bad) text(cut("It cannot be read: " + i.problem, w, 12), x, yy, 12, kRed);
        else {
            float cx = x;
            if (!i.clock.empty()) cx += chip(cx, yy, Ico::Clock, gfx::title(i.clock), kBlue, 12.5f) + 14 * U;
            cx += chip(cx, yy, Ico::Coins, i.sandbox ? "Sandbox" : cash(i.money), i.money < 0 ? kRed : kYellow, 12.5f) + 14 * U;
            cx = x;
            yy += 20 * U;
            cx += chip(cx, yy, Ico::Gate, TextFormat("%d stands", i.stands), kTeal, 12.5f) + 14 * U;
            cx += chip(cx, yy, Ico::Paper, TextFormat("%d contracts", i.contracts), kGreen, 12.5f) + 14 * U;
            if (i.people) chip(cx, yy, Ico::People, std::to_string(i.people), kDim, 12.5f);
        }
        Rectangle b = {x, r.y + ch - 37 * U, w - 42 * U, 28 * U}, d = {x + w - 34 * U, b.y, 34 * U, 28 * U};
        if (saving && !i.old) {
            bool sure = confirm == i.file;
            if (button(b, sure ? "Click again to save over it" : "Save over it", Ico::Save, sure ? Danger : Plain, "OVER " + i.title)) {
                if (sure) { file = i.file; title = i.title; act = Save; }
                else confirm = i.file;
            }
        } else if (!saving && button(b, "Load", Ico::Play, bad ? Off : Good, "LOAD " + i.title, 14)) { file = i.file; title = i.title; act = Load; }
        bool sure = confirm == "d" + i.file;
        if (button(d, "", Ico::Trash, sure ? Danger : Ghost, "DELETE " + i.title)) {
            if (sure) {
                std::error_code ec;
                std::filesystem::remove(i.file, ec);
                if (i.old) std::filesystem::remove(i.file + ".ops", ec);
                again = true;
                confirm.clear();
            } else confirm = "d" + i.file;
        }
        tip(d, sure ? "Click again: the file is deleted for good" : "Delete this saved game");
        if (again) break;
    }
    unclip();
    if (again) read();
    if (IsKeyPressed(KEY_ESCAPE)) act = Back;
    end();
    return act;
}
