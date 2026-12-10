// test.h - a very small test framework. TEST(name) { CHECK(...); } registers a test; the runner
// (test_main.cpp) runs every test, or those whose name contains the filter given on the command line.
#pragma once
#include <cstdio>
#include <string>
#include <vector>

struct TestCase { const char* name; void (*fn)(); };
std::vector<TestCase>& testRegistry();
struct TestReg {
    TestReg(const char* n, void (*f)()) { testRegistry().push_back({n, f}); }
};
extern int gChecks, gFails;

#define TEST(name)                                     \
    static void name();                                \
    static TestReg testReg_##name(#name, name);        \
    static void name()

#define CHECK(c)                                                                  \
    do {                                                                          \
        gChecks++;                                                                \
        if (!(c)) { gFails++; printf("    FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } \
    } while (0)

// The same, with an explanation printed when it fails (a std::string or const char*).
#define CHECK_MSG(c, msg)                                                                              \
    do {                                                                                               \
        gChecks++;                                                                                     \
        if (!(c)) { gFails++; printf("    FAIL %s:%d  %s\n         %s\n", __FILE__, __LINE__, #c, std::string(msg).c_str()); } \
    } while (0)

#define CHECK_EQ(a, b)                                                                                  \
    do {                                                                                                \
        gChecks++;                                                                                      \
        auto va_ = (a); auto vb_ = (b);                                                                 \
        if (!(va_ == vb_)) { gFails++; printf("    FAIL %s:%d  %s == %s  (%s vs %s)\n", __FILE__, __LINE__, #a, #b,     \
                                              std::to_string(va_).c_str(), std::to_string(vb_).c_str()); } \
    } while (0)

// True when the text contains the piece (for checking messages).
inline bool has(const std::string& text, const char* piece) { return text.find(piece) != std::string::npos; }
