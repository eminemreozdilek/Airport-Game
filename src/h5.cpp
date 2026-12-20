// h5.cpp - the HDF5 writer and reader (h5.h). The layout follows the HDF5 File Format
// Specification, version 3: superblock version 2, version 2 object headers with the links of a
// group stored right in its header, contiguous datasets.
#include "h5.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace h5 {

namespace {

typedef std::vector<unsigned char> Bytes;
const uint64_t kUndef = ~0ull;
const unsigned char kSignature[8] = {0x89, 'H', 'D', 'F', '\r', '\n', 0x1a, '\n'};

// the header messages this file uses
enum { M_DATASPACE = 0x01, M_LINKINFO = 0x02, M_DATATYPE = 0x03, M_FILL = 0x05, M_LINK = 0x06, M_LAYOUT = 0x08, M_GROUPINFO = 0x0A };

void le(Bytes& b, uint64_t v, int n) { for (int i = 0; i < n; i++) b.push_back((unsigned char)(v >> (8 * i))); }
uint64_t rd(const unsigned char* p, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; i++) v |= (uint64_t)p[i] << (8 * i);
    return v;
}

void message(Bytes& out, int type, const Bytes& body) {
    out.push_back((unsigned char)type);
    le(out, body.size(), 2);
    out.push_back(0);
    out.insert(out.end(), body.begin(), body.end());
}

// A version 2 object header around its messages.
Bytes objectHeader(const Bytes& messages) {
    Bytes b = {'O', 'H', 'D', 'R', 2, 2};   // flags 2: the size that follows takes four bytes
    le(b, messages.size(), 4);
    b.insert(b.end(), messages.begin(), messages.end());
    le(b, checksum(b.data(), b.size()), 4);
    return b;
}

Bytes datatype(Type t, int strLen) {
    Bytes b;
    auto head = [&](int cls, unsigned bits, unsigned size) { b.push_back((unsigned char)(0x10 | cls)); le(b, bits, 3); le(b, size, 4); };
    switch (t) {
        case Type::U8: head(0, 0x00, 1); le(b, 0, 2); le(b, 8, 2); break;
        case Type::I32: head(0, 0x08, 4); le(b, 0, 2); le(b, 32, 2); break;   // 0x08: signed
        case Type::I64: head(0, 0x08, 8); le(b, 0, 2); le(b, 64, 2); break;
        case Type::F32:   // IEEE: where the sign, the exponent and the mantissa lie
            head(1, 0x20 | (31u << 8), 4);
            le(b, 0, 2); le(b, 32, 2); b.push_back(23); b.push_back(8); b.push_back(0); b.push_back(23); le(b, 127, 4);
            break;
        case Type::F64:
            head(1, 0x20 | (63u << 8), 8);
            le(b, 0, 2); le(b, 64, 2); b.push_back(52); b.push_back(11); b.push_back(0); b.push_back(52); le(b, 1023, 4);
            break;
        case Type::Str: head(3, 0x11, (unsigned)std::max(1, strLen)); break;   // padded with zeros, UTF-8
    }
    return b;
}

struct Node {   // a group while the file is written
    std::map<std::string, Node> sub;
    std::map<std::string, const Data*> sets;
};

}  // namespace

// Bob Jenkins' lookup3 "hashlittle" (public domain), as HDF5 uses it.
uint32_t checksum(const unsigned char* k, size_t length) {
    auto rot = [](uint32_t x, int n) { return (x << n) | (x >> (32 - n)); };
    uint32_t a, b, c;
    a = b = c = 0xdeadbeef + (uint32_t)length;
    while (length > 12) {
        a += (uint32_t)rd(k, 4);
        b += (uint32_t)rd(k + 4, 4);
        c += (uint32_t)rd(k + 8, 4);
        a -= c; a ^= rot(c, 4); c += b;
        b -= a; b ^= rot(a, 6); a += c;
        c -= b; c ^= rot(b, 8); b += a;
        a -= c; a ^= rot(c, 16); c += b;
        b -= a; b ^= rot(a, 19); a += c;
        c -= b; c ^= rot(b, 4); b += a;
        length -= 12;
        k += 12;
    }
    if (length == 0) return c;
    unsigned char last[12] = {0};
    memcpy(last, k, length);
    a += (uint32_t)rd(last, 4);
    b += (uint32_t)rd(last + 4, 4);
    c += (uint32_t)rd(last + 8, 4);
    c ^= b; c -= rot(b, 14);
    a ^= c; a -= rot(c, 11);
    b ^= a; b -= rot(a, 25);
    c ^= b; c -= rot(b, 16);
    a ^= c; a -= rot(c, 4);
    b ^= a; b -= rot(a, 14);
    c ^= b; c -= rot(b, 24);
    return c;
}

int typeSize(Type t, int strLen) {
    switch (t) {
        case Type::U8: return 1;
        case Type::I32: case Type::F32: return 4;
        case Type::I64: case Type::F64: return 8;
        default: return std::max(1, strLen);
    }
}

uint64_t Data::count() const {
    uint64_t n = 1;
    for (uint64_t d : dims) n *= d;
    return n;
}

// ---------------------------------------------------------------- putting and getting

namespace {

template <class T> Data pack(Type t, const std::vector<T>& v, std::vector<uint64_t> dims) {
    Data d;
    d.type = t;
    d.dims = dims.empty() ? std::vector<uint64_t>{v.size()} : std::move(dims);
    d.raw.resize(v.size() * sizeof(T));
    if (!v.empty()) memcpy(d.raw.data(), v.data(), d.raw.size());
    return d;
}

template <class T> bool unpack(const std::map<std::string, Data>& sets, const std::string& path, std::vector<T>& v) {
    auto it = sets.find(path);
    if (it == sets.end() || it->second.type == Type::Str) return false;
    const Data& d = it->second;
    int sz = typeSize(d.type);
    size_t n = d.raw.size() / (size_t)sz;
    v.resize(n);
    for (size_t i = 0; i < n; i++) {
        const unsigned char* p = d.raw.data() + i * (size_t)sz;
        switch (d.type) {
            case Type::U8: v[i] = (T)*p; break;
            case Type::I32: { int32_t x; memcpy(&x, p, 4); v[i] = (T)x; break; }
            case Type::I64: { int64_t x; memcpy(&x, p, 8); v[i] = (T)x; break; }
            case Type::F32: { float x; memcpy(&x, p, 4); v[i] = (T)x; break; }
            default: { double x; memcpy(&x, p, 8); v[i] = (T)x; break; }
        }
    }
    return true;
}

}  // namespace

void File::put(const std::string& path, const std::vector<int>& v, std::vector<uint64_t> dims) { sets[path] = pack(Type::I32, v, std::move(dims)); }
void File::put(const std::string& path, const std::vector<float>& v, std::vector<uint64_t> dims) { sets[path] = pack(Type::F32, v, std::move(dims)); }
void File::put(const std::string& path, const std::vector<double>& v, std::vector<uint64_t> dims) { sets[path] = pack(Type::F64, v, std::move(dims)); }
void File::put(const std::string& path, const std::vector<int64_t>& v, std::vector<uint64_t> dims) { sets[path] = pack(Type::I64, v, std::move(dims)); }
void File::put(const std::string& path, const std::vector<unsigned char>& v, std::vector<uint64_t> dims) { sets[path] = pack(Type::U8, v, std::move(dims)); }

void File::put(const std::string& path, const std::vector<std::string>& v) {
    Data d;
    d.type = Type::Str;
    d.dims = {v.size()};
    size_t len = 1;
    for (auto& s : v) len = std::max(len, s.size());
    d.strLen = (int)len;
    d.raw.assign(v.size() * len, 0);
    for (size_t i = 0; i < v.size(); i++) memcpy(d.raw.data() + i * len, v[i].data(), v[i].size());
    sets[path] = std::move(d);
}

bool File::get(const std::string& path, std::vector<int>& v) const { return unpack(sets, path, v); }
bool File::get(const std::string& path, std::vector<float>& v) const { return unpack(sets, path, v); }
bool File::get(const std::string& path, std::vector<double>& v) const { return unpack(sets, path, v); }
bool File::get(const std::string& path, std::vector<int64_t>& v) const { return unpack(sets, path, v); }
bool File::get(const std::string& path, std::vector<unsigned char>& v) const { return unpack(sets, path, v); }

bool File::get(const std::string& path, std::vector<std::string>& v) const {
    auto it = sets.find(path);
    if (it == sets.end() || it->second.type != Type::Str) return false;
    const Data& d = it->second;
    size_t len = (size_t)std::max(1, d.strLen), n = d.raw.size() / len;
    v.assign(n, "");
    for (size_t i = 0; i < n; i++) {
        const char* p = (const char*)d.raw.data() + i * len;
        size_t k = 0;
        while (k < len && p[k]) k++;
        v[i].assign(p, k);
    }
    return true;
}

// ---------------------------------------------------------------- writing

std::string File::save(const std::string& file) const {
    Node root;
    for (auto& e : sets) {
        if (e.second.raw.size() != e.second.count() * (uint64_t)typeSize(e.second.type, e.second.strLen)) return "the shape of " + e.first + " does not match its values";
        Node* at = &root;
        size_t from = 0;
        for (size_t slash; (slash = e.first.find('/', from)) != std::string::npos; from = slash + 1) at = &at->sub[e.first.substr(from, slash - from)];
        at->sets[e.first.substr(from)] = &e.second;
    }
    Bytes out(48, 0);   // the superblock is filled in last
    auto align = [&]() { while (out.size() % 8) out.push_back(0); };
    auto place = [&](const Bytes& b) {
        align();
        uint64_t at = out.size();
        out.insert(out.end(), b.begin(), b.end());
        return at;
    };
    auto dataset = [&](const Data& d) {
        uint64_t addr = d.raw.empty() ? kUndef : place(d.raw);
        Bytes m, b;
        b = {2, (unsigned char)d.dims.size(), 0, 1};   // a simple dataspace of that many dimensions
        for (uint64_t n : d.dims) le(b, n, 8);
        message(m, M_DATASPACE, b);
        message(m, M_DATATYPE, datatype(d.type, d.strLen));
        message(m, M_FILL, {2, 2, 2, 0});               // no fill value
        b = {3, 1};                                     // layout version 3, contiguous
        le(b, addr, 8);
        le(b, d.raw.size(), 8);
        message(m, M_LAYOUT, b);
        return place(objectHeader(m));
    };
    auto group = [&](auto&& self, const Node& g) -> uint64_t {
        std::vector<std::pair<std::string, uint64_t>> links;
        for (auto& s : g.sets) links.push_back({s.first, dataset(*s.second)});
        for (auto& s : g.sub) links.push_back({s.first, self(self, s.second)});
        Bytes m, b = {0, 0};                            // the links lie in this header, not in a heap
        le(b, kUndef, 8);
        le(b, kUndef, 8);
        message(m, M_LINKINFO, b);
        message(m, M_GROUPINFO, {0, 0});
        for (auto& l : links) {
            b = {1, 0, (unsigned char)std::min<size_t>(255, l.first.size())};   // a hard link, its name up to 255 bytes
            b.insert(b.end(), l.first.begin(), l.first.begin() + (long)std::min<size_t>(255, l.first.size()));
            le(b, l.second, 8);
            message(m, M_LINK, b);
        }
        return place(objectHeader(m));
    };
    uint64_t rootAt = group(group, root);
    align();
    Bytes sb(kSignature, kSignature + 8);
    sb.push_back(2);    // superblock version
    sb.push_back(8);    // bytes of an address, of a length
    sb.push_back(8);
    sb.push_back(0);
    le(sb, 0, 8);
    le(sb, kUndef, 8);
    le(sb, out.size(), 8);
    le(sb, rootAt, 8);
    le(sb, checksum(sb.data(), sb.size()), 4);
    std::copy(sb.begin(), sb.end(), out.begin());

    std::string tmp = file + ".tmp";
    {
        std::ofstream o(tmp, std::ios::binary);
        if (!o) return "cannot write " + file;
        o.write((const char*)out.data(), (std::streamsize)out.size());
        o.flush();
        if (!o) { o.close(); std::error_code ec; std::filesystem::remove(tmp, ec); return "the disk is full: " + file; }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, file, ec);
    if (ec) { std::filesystem::remove(tmp, ec); return "cannot replace " + file; }
    return "";
}

// ---------------------------------------------------------------- reading

std::string File::load(const std::string& file, const std::string& only) {
    sets.clear();
    std::ifstream in(file, std::ios::binary);
    if (!in) return "cannot open " + file;
    in.seekg(0, std::ios::end);
    const uint64_t size = (uint64_t)std::max<std::streamoff>(0, in.tellg());
    auto read = [&](uint64_t at, uint64_t n, Bytes& b) {
        if (at > size || n > size - at) return false;
        b.resize((size_t)n);
        in.seekg((std::streamoff)at);
        if (n) in.read((char*)b.data(), (std::streamsize)n);
        return (bool)in;
    };
    const char* const kBad = "this is not a saved game, or it is damaged";
    Bytes sb;
    if (!read(0, 48, sb) || memcmp(sb.data(), kSignature, 8) || (sb[8] != 2 && sb[8] != 3) || sb[9] != 8 || sb[10] != 8) return kBad;
    if (rd(&sb[44], 4) != checksum(sb.data(), 44)) return kBad;

    // the messages of an object header
    auto header = [&](uint64_t at, Bytes& m) {
        Bytes h;
        if (!read(at, 10, h) || memcmp(h.data(), "OHDR", 4) || h[4] != 2 || h[5] != 2) return false;
        uint64_t n = rd(&h[6], 4);
        if (!read(at, 10 + n + 4, h)) return false;
        if (rd(&h[10 + (size_t)n], 4) != checksum(h.data(), 10 + (size_t)n)) return false;
        m.assign(h.begin() + 10, h.begin() + 10 + (long)n);
        return true;
    };
    auto walk = [&](auto&& self, uint64_t at, const std::string& path, int depth) -> bool {
        Bytes m;
        if (depth > 16 || !header(at, m)) return false;
        Data d;
        bool isSet = false;
        uint64_t addr = kUndef, bytes = 0;
        for (size_t p = 0; p + 4 <= m.size();) {
            int type = m[p];
            size_t n = (size_t)rd(&m[p + 1], 2);
            const unsigned char* b = &m[p] + 4;
            p += 4 + n;
            if (p > m.size()) return false;
            if (type == M_LINK) {
                if (n < 3 || b[0] != 1 || b[1] != 0 || (size_t)b[2] + 11 > n) return false;
                std::string name((const char*)b + 3, b[2]);
                std::string full = path.empty() ? name : path + "/" + name;
                // (only the branches that lead to, or lie in, what was asked for)
                size_t k = std::min(only.size(), full.size() + 1);
                if (!only.empty() && (full + "/").compare(0, k, only, 0, k) != 0) continue;
                if (!self(self, rd(b + 3 + b[2], 8), full, depth + 1)) return false;
            } else if (type == M_DATASPACE) {
                if (n < 4 || b[0] != 2 || 4 + 8u * b[1] > n) return false;
                for (int i = 0; i < b[1]; i++) d.dims.push_back(rd(b + 4 + 8 * i, 8));
            } else if (type == M_DATATYPE) {
                if (n < 8) return false;
                int cls = b[0] & 15, sz = (int)rd(b + 4, 4);
                if (cls == 0 && sz == 1) d.type = Type::U8;
                else if (cls == 0 && sz == 4) d.type = Type::I32;
                else if (cls == 0 && sz == 8) d.type = Type::I64;
                else if (cls == 1 && sz == 4) d.type = Type::F32;
                else if (cls == 1 && sz == 8) d.type = Type::F64;
                else if (cls == 3 && sz > 0) { d.type = Type::Str; d.strLen = sz; }
                else return false;
            } else if (type == M_LAYOUT) {
                if (n < 18 || b[0] != 3 || b[1] != 1) return false;
                addr = rd(b + 2, 8);
                bytes = rd(b + 10, 8);
                isSet = true;
            }
        }
        if (!isSet) return true;
        if (addr != kUndef && !read(addr, bytes, d.raw)) return false;
        uint64_t want = (uint64_t)typeSize(d.type, d.strLen);
        for (uint64_t n : d.dims) { if (n > size) return false; want *= n; if (want > size) return false; }
        if (d.raw.size() != want) return false;
        sets[path] = std::move(d);
        return true;
    };
    if (!walk(walk, rd(&sb[36], 8), "", 0)) { sets.clear(); return kBad; }
    return "";
}

}  // namespace h5
