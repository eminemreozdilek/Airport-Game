// savegame.cpp - the file of a saved game and the list of them (savegame.h).
#include "savegame.h"
#include "h5.h"
#include "savegame_sim.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace {

double unixNow() { return (double)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

// The operations that belong to an old .apt file: its own, or - the design that was saved by itself -
// those of airport.apt beside it.
std::string opsOf(const std::string& apt) {
    std::error_code ec;
    if (std::filesystem::exists(apt + ".ops", ec)) return apt;
    return (std::filesystem::path(apt).parent_path() / "airport.apt").string();
}

bool oldFile(const std::string& f) { return f.size() > 4 && f.compare(f.size() - 4, 4, ".apt") == 0; }

}  // namespace

std::string saveGame(const std::string& file, const std::string& title, const Airport& ap, const Sim& sim, const std::vector<unsigned char>& picture, int picW, int picH,
                     bool autosave) {
    h5::File f;
    f.put("meta/version", std::vector<int>{kSaveVersion});
    f.put("meta/game", std::vector<std::string>{"AERODROME"});
    f.put("meta/title", std::vector<std::string>{title});
    f.put("meta/airport", std::vector<std::string>{ap.name});
    f.put("meta/clock", std::vector<std::string>{sim.clockText()});
    f.put("meta/money", std::vector<double>{sim.money});
    f.put("meta/savedAt", std::vector<double>{unixNow()});
    int contracts = 0;
    for (auto& o : sim.offers) if (o.active) contracts++;
    f.put("meta/counts", std::vector<int>{(int)ap.stands.size(), contracts, sim.handled, sim.paxCount().inside, sim.opened, sim.sandbox, autosave});
    if (picW > 0 && picH > 0 && picture.size() == (size_t)picW * (size_t)picH * 3) f.put("meta/picture", picture, {(uint64_t)picH, (uint64_t)picW, 3});
    std::ostringstream o;
    ap.write(o);
    const std::string text = o.str();
    f.put("airport/design", std::vector<unsigned char>(text.begin(), text.end()));
    SimIO::write(f, sim);
    return f.save(file);
}

std::string loadGame(const std::string& file, Airport& ap, Sim& sim) {
    if (oldFile(file)) {   // from before: the design, the contracts and the books
        Airport a;
        if (!a.load(file)) return "this is not an airport, or it is damaged";
        ap = a;
        Sim s;
        s.bindSave(opsOf(file));
        s.detachSave();    // (the old files are left as they are)
        sim = s;
        return "";
    }
    h5::File f;
    std::string err = f.load(file);
    if (!err.empty()) return err;
    std::vector<int> ver;
    std::vector<unsigned char> text;
    if (!f.get("meta/version", ver) || ver.empty() || !f.get("airport/design", text)) return "this file holds no airport";
    if (ver[0] > kSaveVersion) return "this game was saved by a newer version";
    std::istringstream in(std::string(text.begin(), text.end()));
    Airport a;
    if (!a.read(in)) return "the airport in this file is damaged";
    const Airport before = ap;
    ap = a;
    Sim s;
    if (!SimIO::read(f, s, &ap)) { ap = before; return "the operations in this file are damaged"; }
    sim = s;
    return "";
}

bool loadDesign(const std::string& file, Airport& ap) {
    if (oldFile(file)) return ap.load(file);
    h5::File f;
    std::vector<unsigned char> text;
    if (!f.load(file, "airport/").empty() || !f.get("airport/design", text)) return false;
    std::istringstream in(std::string(text.begin(), text.end()));
    return ap.read(in);
}

SaveInfo saveInfo(const std::string& file) {
    SaveInfo i;
    i.file = file;
    std::filesystem::path p(file);
    i.title = p.stem().string();
    std::error_code ec;
    auto written = std::filesystem::last_write_time(p, ec);
    if (!ec) i.savedAt = unixNow() + (double)std::chrono::duration_cast<std::chrono::seconds>(written - std::filesystem::file_time_type::clock::now()).count();
    if (oldFile(file)) {
        i.old = true;
        Airport a;
        if (!a.load(file)) { i.problem = "not an airport"; return i; }
        i.airport = a.name;
        i.stands = (int)a.stands.size();
        std::ifstream ops(opsOf(file) + ".ops");
        std::string line;
        while (std::getline(ops, line)) {
            if (line.rfind("MONEY ", 0) == 0) i.money = atof(line.c_str() + 6);
            if (line.rfind("CONTRACT ", 0) == 0 && line.find(" 1 ") != std::string::npos) i.contracts++;
        }
        return i;
    }
    h5::File f;
    i.problem = f.load(file, "meta/");
    if (!i.problem.empty()) return i;
    std::vector<std::string> s;
    if (f.get("meta/title", s) && !s.empty() && !s[0].empty()) i.title = s[0];
    if (f.get("meta/airport", s) && !s.empty()) i.airport = s[0];
    if (f.get("meta/clock", s) && !s.empty()) i.clock = s[0];
    std::vector<double> d;
    if (f.get("meta/money", d) && !d.empty()) i.money = d[0];
    if (f.get("meta/savedAt", d) && !d.empty()) i.savedAt = d[0];
    std::vector<int> n;
    if (f.get("meta/counts", n)) {
        n.resize(7, 0);
        i.stands = n[0]; i.contracts = n[1]; i.flights = n[2]; i.people = n[3];
        i.open = n[4] != 0; i.sandbox = n[5] != 0; i.autosave = n[6] != 0;
    }
    auto pic = f.sets.find("meta/picture");
    if (pic != f.sets.end() && pic->second.type == h5::Type::U8 && pic->second.dims.size() == 3 && pic->second.dims[2] == 3) {
        i.picH = (int)pic->second.dims[0];
        i.picW = (int)pic->second.dims[1];
        i.pic = pic->second.raw;
    }
    return i;
}

std::vector<SaveInfo> listSaves(const std::string& dir) {
    std::vector<SaveInfo> out;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(dir, ec)) {
        std::string ext = e.path().extension().string();
        if (ext != ".h5" && ext != ".apt") continue;
        SaveInfo i = saveInfo(dir + "/" + e.path().filename().string());
        if (i.old && !i.problem.empty()) continue;
        out.push_back(i);
    }
    std::stable_sort(out.begin(), out.end(), [](const SaveInfo& a, const SaveInfo& b) { return a.savedAt > b.savedAt; });
    return out;
}

std::string saveFileFor(const std::string& dir, const std::string& title) {
    std::string n;
    for (char c : title) n += isalnum((unsigned char)c) || c == '-' || c == '_' ? c : '_';
    while (!n.empty() && n.back() == '_') n.pop_back();
    if (n.empty()) n = "airport";
    return dir + "/" + n.substr(0, 60) + ".h5";
}
