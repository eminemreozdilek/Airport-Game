// people3d.h - a person close to the camera (see people3d.cpp).
#pragma once
#include "geom.h"
#include "raylib.h"

// What somebody wears and has with them, worked out from the role and a number (view3d.cpp, figure()).
struct PersonLook {
    unsigned seed = 0;
    bool passenger = false, woman = false, formal = false, tie = false, skirt = false, vest = false, stripes = false, muffs = false;
    int hat = 0;                        // 1 a cap, 2 a helmet
    Color skin{}, hair{}, top{}, legs{}, scarf{0, 0, 0, 0}, hatCol{}, tieCol{};
    bool suitcase = false, backpack = false, handbag = false, briefcase = false;
};
// pose: 0 standing, 1 walking, 2 seated; gesture: 1 marshalling wands, 2 busy with something in front of them (a shelf, a meal);
// carry: 1 a cup, 2 a shopping bag, 4 the suitcase is not with them.
void drawPersonNear(Vec2 at, float base, float rot, const PersonLook& look, int pose, float phase, int gesture, int carry);
