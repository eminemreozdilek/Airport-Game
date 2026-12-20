// savegame_sim.h - the part of the saved games that looks inside Sim (it is a friend of Sim).
#pragma once
#include "sim.h"

class Rec;

struct SimIO {
    static void write(h5::File& f, const Sim& s);
    // Into a Sim that has just been made. a = the airport of the same file, at the place where it will
    // stay (the operations point into it). False = the file holds no operations.
    static bool read(const h5::File& f, Sim& s, const Airport* a);

private:
    static void state(Rec& r, Sim& s);            // the single values
    static void stream(Rec& r, Sim::Stream& s);   // a line of people walking outdoors
};
