// land3d.h - car parks and stations in the 3D view (see land3d.cpp).
#pragma once
#include "airport.h"
#include "raylib.h"
class Sim;
void landCamera(Camera3D cam);                          // once a frame, before the two below
void drawLandGround(const Airport& ap);                 // what is painted on the ground (depth test off)
void drawLandThings(const Airport& ap, const Sim* sim); // cars, buses, trains, buildings; sim = nullptr: a still picture
