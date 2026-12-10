# tests/Makefile - the test programs. Run through test.bat (it picks the compiler like build_debug.bat).
#   bin/tests.exe          the unit and scenario tests: every src/*.cpp except main.cpp, plus tests/*.cpp
#   bin/Aerodrome_test.exe the game with a console window, for the scripted tutorial run (--autoplay)
# Objects are kept in build/ so that only what changed is compiled again.
CXX ?= g++
SRC := $(filter-out src/main.cpp,$(wildcard src/*.cpp))
TST := $(wildcard tests/*.cpp)
OBJ_SRC := $(patsubst %.cpp,build/obj/%.o,$(SRC))
OBJ_TST := $(patsubst %.cpp,build/obj/%.o,$(TST))
OBJ_MAIN := build/obj/src/main.o
CXXFLAGS := -std=c++17 -O1 -g -Wall -Wextra -MMD -MP -Isrc -isystem external/raylib/include
LDLIBS := -Lexternal/raylib/lib -lraylib -lopengl32 -lgdi32 -lwinmm -static

all: bin/tests.exe bin/Aerodrome_test.exe

bin/tests.exe: $(OBJ_SRC) $(OBJ_TST)
	$(CXX) $^ -o $@ $(LDLIBS)

bin/Aerodrome_test.exe: $(OBJ_SRC) $(OBJ_MAIN)
	$(CXX) $^ -o $@ $(LDLIBS)

build/obj/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

-include $(OBJ_SRC:.o=.d) $(OBJ_TST:.o=.d) $(OBJ_MAIN:.o=.d)

.PHONY: all
