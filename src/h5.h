// h5.h - saved games are HDF5 files (.h5). This is a small writer and reader for the part of the
// format the game needs: groups, and datasets of numbers and fixed-length strings, stored in one
// piece. What it writes is a regular HDF5 file (superblock 2, checksummed headers): HDFView, h5py,
// MATLAB ... open it. It reads back what it wrote itself; a file that was changed by another program
// is refused when that moved things around in ways this reader does not know.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace h5 {

enum class Type { U8, I32, I64, F32, F64, Str };

struct Data {
    Type type = Type::I32;
    std::vector<uint64_t> dims;         // the shape, the slowest index first
    int strLen = 0;                     // Str: bytes of one string (padded with zeros)
    std::vector<unsigned char> raw;     // the values, little-endian
    uint64_t count() const;
};
int typeSize(Type t, int strLen = 0);

class File {
public:
    // The datasets by their path, "flights/sta": the groups are made of the parts before the slashes.
    std::map<std::string, Data> sets;

    void put(const std::string& path, const std::vector<int>& v, std::vector<uint64_t> dims = {});
    void put(const std::string& path, const std::vector<float>& v, std::vector<uint64_t> dims = {});
    void put(const std::string& path, const std::vector<double>& v, std::vector<uint64_t> dims = {});
    void put(const std::string& path, const std::vector<int64_t>& v, std::vector<uint64_t> dims = {});
    void put(const std::string& path, const std::vector<unsigned char>& v, std::vector<uint64_t> dims = {});
    void put(const std::string& path, const std::vector<std::string>& v);
    // Numbers of any kind are converted. False = there is no such dataset (v is left alone).
    bool get(const std::string& path, std::vector<int>& v) const;
    bool get(const std::string& path, std::vector<float>& v) const;
    bool get(const std::string& path, std::vector<double>& v) const;
    bool get(const std::string& path, std::vector<int64_t>& v) const;
    bool get(const std::string& path, std::vector<unsigned char>& v) const;
    bool get(const std::string& path, std::vector<std::string>& v) const;
    bool has(const std::string& path) const { return sets.count(path) > 0; }

    // Writes the file beside its place first and then puts it there, so that a save that is cut off
    // (no room on the disk, the power fails) leaves the old one as it was. "" = done, else why not.
    std::string save(const std::string& file) const;
    // only: read only the datasets whose path starts with this (the list of saved games reads "meta/").
    std::string load(const std::string& file, const std::string& only = "");
};

uint32_t checksum(const unsigned char* p, size_t n);   // the format's checksum (Jenkins lookup3)

}  // namespace h5
