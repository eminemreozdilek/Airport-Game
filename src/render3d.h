// render3d.h - the lit 3D renderer: one shader for the whole scene (sun + sky light, specular
// highlights, sky reflections on glass and paint, distance haze, shadow map), procedural ground
// surfaces, and the per-pixel aircraft fuselage painter ported from Airliner's plane3d.js.
#pragma once
#include "raylib.h"
#include "geom.h"
#include <functional>

// Surface materials. Immediate-mode geometry carries its material in the colour's alpha
// (see mt()); meshes carry it in texcoord.x.
enum {
    MAT_MATTE = 0,   // plain painted / concrete surface
    MAT_PAINT,       // glossy paint (aircraft, vehicles)
    MAT_GLASS,       // glazing: reflects the sky
    MAT_METAL,       // bare metal
    MAT_EMISSIVE,    // lights and screens, not shaded
    MAT_ASPHALT,     // procedural asphalt
    MAT_CONCRETE,    // procedural concrete slabs with joints
    MAT_GRASS,       // procedural grass
    MAT_FUSELAGE,    // aircraft fuselage, painted per pixel (livery, windows, doors, flight deck)
    MAT_RUBBER,      // tyres
    MAT_FLOOR,       // polished interior floor tiles
    MAT_SKY,         // sky box
};
inline Color mt(Color c, int m) { c.a = (unsigned char)(255 - m); return c; }

// Parameters of the fuselage painter for one aircraft type + livery.
struct AcPaint {
    float A[4];      // length, nose length, tail length, half height
    float B[4];      // ground offset (zg), window line height, first window, last window (from the nose)
    float C[4];      // door half width, door height, window pitch, second window row height (0 = none)
    float D[4];      // half width, nose droop, flight-deck sill height, unused
    float doors[4];  // door positions from the nose (0 = unused)
    float tail[3], belly[3], stripe[3];
    int scheme;
};

// Renders the scene twice (shadow map, then the lit view). scene() draws everything with
// rlgl / raylib 3D calls and r3dDrawMesh(); it must skip flat ground while r3dShadowPass().
void r3dRender(Camera3D cam, Vec2 focus, float focusDist, const std::function<void()>& scene);
bool r3dShadowPass();
float r3dTime();
void r3dDrawMesh(const Mesh& mesh, Matrix model, const AcPaint* paint);
// Empty when all is well; otherwise a one-line message for the HUD (shader or shadow map not available).
const char* r3dProblem();
void r3dUnload();
