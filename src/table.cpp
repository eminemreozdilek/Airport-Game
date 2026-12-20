// table.cpp - see table.h. A group holds its fields as datasets, the lists inside its records as
// groups of their own, and how many records there are as "rows".
#include "table.h"

void Rec::operator()(const std::string& n, std::string& v) {
    Col* c = col(n, 's');
    if (!c) return;
    if (!reading) { c->s.push_back(v); return; }
    size_t p = c->pos++;
    if (p < c->s.size()) v = c->s[p];
}

void Rec::write(h5::File& f, const std::string& group) const {
    f.put(group + "/rows", std::vector<int>{at});
    for (auto& c : cols) {
        const std::string path = group + "/" + c.first;
        if (c.second.kind == 'i') f.put(path, c.second.i);
        else if (c.second.kind == 'f') f.put(path, c.second.f);
        else if (c.second.kind == 'd') f.put(path, c.second.d);
        else f.put(path, c.second.s);
    }
    for (auto& s : subs) s.second->write(f, group + "/" + s.first);
}

void Rec::read(const h5::File& f, const std::string& group) {
    reading = true;
    at = 0;
    rows = -1;
    cols.clear();
    subs.clear();
    std::vector<int> n;
    if (!f.get(group + "/rows", n) || n.empty()) return;
    rows = std::max(0, n[0]);
    const std::string pre = group + "/";
    for (auto it = f.sets.lower_bound(pre); it != f.sets.end() && it->first.compare(0, pre.size(), pre) == 0; ++it) {
        std::string name = it->first.substr(pre.size());
        size_t slash = name.find('/');
        if (slash != std::string::npos) {   // a list inside the records
            name = name.substr(0, slash);
            if (!subs.count(name)) sub(name).read(f, group + "/" + name);
            continue;
        }
        if (name == "rows") continue;
        Col& c = cols[name];
        switch (it->second.type) {
            case h5::Type::F32: c.kind = 'f'; f.get(it->first, c.f); break;
            case h5::Type::F64: c.kind = 'd'; f.get(it->first, c.d); break;
            case h5::Type::Str: c.kind = 's'; f.get(it->first, c.s); break;
            default: c.kind = 'i'; f.get(it->first, c.i); break;
        }
    }
}
