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

// Parameters of the fuselage painter for one aircraft type + livery. Lengths along the fuselage
// are metres from the tip of the nose, heights metres from the middle line of the fuselage.
struct AcPaint {
    float A[4];          // length, nose length, tail length, half height
    float B[4];          // ground offset (zg), window line height, window pitch, half width
    float N[4];          // nose: where the sides reach the full width, how full they are, length of the dark radome (0 = painted), radome seam
    float rows[2][3];    // rows of cabin windows: height, first, last
    int rowCount;
    float doors[12][4];  // doors: middle, half width, foot, head
    float doorKind[12];  // 0 a door, 1 an exit over the wing, 2 a hold door (right side only)
    int doorCount;
    float panes[40][3];  // flight-deck glass: up to 8 panes of 5 sides each in the side view; a side is
                         // the way out of the pane (x, z) and how far along it the side lies
    int paneCount;       // the first pane is the windscreen, parted on the middle line
    float mask[16][3];   // the black surround of the glass on some types, as sides; maskCount 0 = none
    int maskCount;
    float G[4];          // the box all the glass lies in: from, to (along), bottom, top
    float Gz[2];         // sill of the glass, its height
    float tail[3], belly[3], stripe[3];
    int scheme;
};

// Renders the scene twice (shadow map, then the lit view). scene() draws everything with
// rlgl / raylib 3D calls and r3dDrawMesh(); it must skip flat ground while r3dShadowPass().
void r3dRender(Camera3D cam, Vec2 focus, float focusDist, const std::function<void()>& scene);
bool r3dShadowPass();
// What r3dRender() draws into from now on: a picture of its own, nullptr = the screen.
void r3dTarget(const RenderTexture2D* t);
float r3dTime();
void r3dDrawMesh(const Mesh& mesh, Matrix model, const AcPaint* paint);
// Empty when all is well; otherwise a one-line message for the HUD (shader or shadow map not available).
const char* r3dProblem();
// Many small triangles at once (the people): they are collected with r3dTri and drawn in one go by r3dFlush.
// Much cheaper than DrawTriangle3D one by one.
void r3dTri(Vector3 a, Vector3 b, Vector3 c, Color col);
void r3dFlush();
void r3dUnload();
