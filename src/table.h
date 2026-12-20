// table.h - lists of records in a saved game (h5.h): a list is a group with one dataset for every
// field, so a field that was added later is simply missing from an older file and keeps its default.
// One function describes the fields of a record, for writing and for reading alike:
//     void io(Rec& r, Flight& f) { r("id", f.id); r("call", f.call); r("path", f.path); }
// Lists inside a record (Flight::path) are stored end to end, with their lengths in a field "name#".
#pragma once
#include "geom.h"
#include "h5.h"
#include "raylib.h"
#include <map>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

class Rec {
public:
    bool reading = false;
    int rows = 0;              // reading: how many records the file holds

    void operator()(const std::string& n, int& v) { num(n, v, 'i'); }
    void operator()(const std::string& n, unsigned& v) { int x = (int)v; num(n, x, 'i'); v = (unsigned)x; }
    void operator()(const std::string& n, short& v) { small(n, v); }
    void operator()(const std::string& n, char& v) { small(n, v); }
    void operator()(const std::string& n, signed char& v) { small(n, v); }
    void operator()(const std::string& n, unsigned char& v) { small(n, v); }
    void operator()(const std::string& n, bool& v) { small(n, v); }
    void operator()(const std::string& n, float& v) { num(n, v, 'f'); }
    void operator()(const std::string& n, double& v) { num(n, v, 'd'); }
    void operator()(const std::string& n, long long& v) { double x = (double)v; num(n, x, 'd'); v = (long long)x; }
    void operator()(const std::string& n, std::string& v);
    void operator()(const std::string& n, Vec2& v) { (*this)(n + ".x", v.x); (*this)(n + ".y", v.y); }
    void operator()(const std::string& n, Vector3& v) { (*this)(n + ".x", v.x); (*this)(n + ".y", v.y); (*this)(n + ".z", v.z); }
    template <class E, class = std::enable_if_t<std::is_enum<E>::value>> void operator()(const std::string& n, E& e) {
        int v = (int)e;
        (*this)(n, v);
        e = (E)v;
    }
    template <class T> void operator()(const std::string& n, std::vector<T>& v) {
        list(n, v, [](Rec& r, T& x) { r("v", x); });
    }
    template <class A, class B> void operator()(const std::string& n, std::pair<A, B>& p) { (*this)(n + ".1", p.first); (*this)(n + ".2", p.second); }
    template <class T, size_t N> void operator()(const std::string& n, T (&a)[N]) {
        for (size_t i = 0; i < N; i++) (*this)(n + std::to_string(i), a[i]);
    }
    // A list of records inside this record.
    template <class T, class F> void list(const std::string& n, std::vector<T>& v, F fields) {
        int k = (int)v.size();
        (*this)(n + "#", k);
        Rec& s = sub(n);
        if (reading) v.assign((size_t)std::max(0, std::min(k, s.rows - s.at)), T());
        for (auto& x : v) { fields(s, x); s.at++; }
    }

    void write(h5::File& f, const std::string& group) const;
    void read(const h5::File& f, const std::string& group);   // after this every io() call takes the next record
    int at = 0;                // how many records have gone by

private:
    struct Col { char kind = 0; std::vector<int> i; std::vector<float> f; std::vector<double> d; std::vector<std::string> s; size_t pos = 0; };
    std::map<std::string, Col> cols;
    std::map<std::string, std::unique_ptr<Rec>> subs;
    Rec& sub(const std::string& n) {
        auto& p = subs[n];
        if (!p) { p = std::make_unique<Rec>(); p->reading = reading; }
        return *p;
    }
    Col* col(const std::string& n, char kind) {
        if (reading) { auto it = cols.find(n); return it == cols.end() ? nullptr : &it->second; }
        Col& c = cols[n];
        c.kind = kind;
        return &c;
    }
    template <class T> void small(const std::string& n, T& v) { int x = (int)v; num(n, x, 'i'); v = (T)x; }
    void num(const std::string& n, int& v, char k) { value(n, v, k); }
    void num(const std::string& n, float& v, char k) { value(n, v, k); }
    void num(const std::string& n, double& v, char k) { value(n, v, k); }
    template <class T> void value(const std::string& n, T& v, char kind) {
        Col* c = col(n, kind);
        if (!c) return;
        if (!reading) {
            if (kind == 'i') c->i.push_back((int)v);
            else if (kind == 'f') c->f.push_back((float)v);
            else c->d.push_back((double)v);
            return;
        }
        size_t p = c->pos++;
        if (c->kind == 'i' && p < c->i.size()) v = (T)c->i[p];
        else if (c->kind == 'f' && p < c->f.size()) v = (T)c->f[p];
        else if (c->kind == 'd' && p < c->d.size()) v = (T)c->d[p];
    }
};

// A whole list at the top of the file.
template <class T, class F> void writeList(h5::File& f, const std::string& group, const std::vector<T>& v, F fields) {
    Rec r;
    for (auto& x : v) { fields(r, const_cast<T&>(x)); r.at++; }
    r.rows = (int)v.size();
    r.write(f, group);
}
template <class T, class F> bool readList(const h5::File& f, const std::string& group, std::vector<T>& v, F fields) {
    Rec r;
    r.read(f, group);
    if (r.rows < 0) return false;
    v.assign((size_t)r.rows, T());
    for (auto& x : v) { fields(r, x); r.at++; }
    return true;
}
