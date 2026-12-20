// gfx_icons.cpp - the icons and the airline logos (gfx.h). Each is a short text of shapes on a grid of
// 24 x 24, y down, joined one after the other:
//   C x y r            a disc             c x y r w          a ring, w wide
//   L x0 y0 x1 y1 w    a stroke           R x y w h r        a rectangle with round corners
//   r x y w h r t      ... its outline    P n x y ...        a polygon
//   A x y r a0 a1 w    an arc, degrees    S x y r0 r1 n      a star with n points
//   Y x y r0 r1 n w    n rays             @ deg              what follows is turned about the middle
// A '-' before a shape cuts it out of what is there, a '&' keeps only what lies inside it.
// The picture is worked out from the distance to the shapes, so the edges are smooth at any size.
#include "aircraft3d.h"
#include "gfx.h"
#include "sim.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <utility>

namespace gfx {

namespace {

const char* const kIcons[(int)Ico::Count] = {
    /* None */ "",
    /* Menu */ "L 4 6 20 6 2.4 L 4 12 20 12 2.4 L 4 18 20 18 2.4",
    /* Pencil */ "P 4 5 15.5 15.2 5.3 18.7 8.8 8.5 19 P 3 3.2 20.8 4.3 16.6 7.4 19.7 P 4 16.2 4.3 17.6 2.9 21.1 6.4 19.7 7.8",
    /* Cube */ "L 12 2.8 20 7.3 1.9 L 20 7.3 20 16.7 1.9 L 20 16.7 12 21.2 1.9 L 12 21.2 4 16.7 1.9 L 4 16.7 4 7.3 1.9 L 4 7.3 12 2.8 1.9 L 12 11.8 20 7.3 1.9 L 12 11.8 4 7.3 1.9 L 12 11.8 12 21.2 1.9",
    /* Tower */ "P 4 6 4 18 4 19.5 10 4.5 10 -R 7.6 5.8 3.8 2.4 .3 -R 12.6 5.8 3.8 2.4 .3 P 4 9.4 10 14.6 10 15.6 19 8.4 19 R 5.5 18.4 13 2.8 .8 L 12 1.2 12 4 1.4",
    /* Coins */ "R 2.5 15.6 11.5 4.2 1.8 R 4 10.6 11.5 4.2 1.8 R 2.5 5.6 11.5 4.2 1.8 C 18 14.5 4.9 -c 18 14.5 2.8 1",
    /* People */ "C 8.6 7.8 3.7 R 2 13 13.2 12 5 -R 0 20.4 24 8 0 -C 17 8.6 4.2 C 17 8.6 3 R 16.4 13.4 6 12 3 -R 0 20.4 24 8 0",
    /* Person */ "C 12 7.3 4.1 R 4.2 13 15.6 12 6 -R 0 21 24 8 0",
    /* Save */ "R 3.4 3.4 17.2 17.2 2 -P 3 17.6 3 21 3 21 6.6 -R 7.4 4.6 8.4 4.8 .5 -R 6.8 12.4 10.4 8.4 .6 L 9 15 15 15 1.2 L 9 17.8 13.6 17.8 1.2",
    /* Folder */ "R 2.4 5 9.4 6 1.6 R 2.4 7.4 19.2 12.6 1.7 -L 3.6 10.6 20.6 10.6 1",
    /* Home */ "P 3 12 2.6 22 12 2 12 R 5 11 14 9.6 1 -R 10 14 4 8 .4",
    /* Plane */ "L 12 4 12 20 3 P 6 12 8.2 22 15 22 17 12 13.8 2 17 2 15 P 6 12 17.6 16.4 20.8 16.4 22.2 12 21.1 7.6 22.2 7.6 20.8",
    /* Depart */ "@ 62 L 12 2 12 17 2.8 P 6 12 6.2 20.5 12.6 20.5 14.4 12 11.4 3.5 14.4 3.5 12.6 P 6 12 14.6 15.8 17.4 15.8 18.6 12 17.7 8.2 18.6 8.2 17.4 @ 0 L 3 21.4 21 21.4 2",
    /* Arrive */ "@ 118 L 12 5 12 20 2.8 P 6 12 9.2 20.5 15.6 20.5 17.4 12 14.4 3.5 17.4 3.5 15.6 P 6 12 17.6 15.8 20.4 15.8 21.6 12 20.7 8.2 21.6 8.2 20.4 @ 0 L 3 21.4 21 21.4 2",
    /* Jetway */ "R 2 5.6 5.2 14.4 .8 -R 3.6 8 2 3 .3 P 4 7 8.4 17 9.6 17 13.8 7 13 R 16.2 8 5.6 7.4 1.2 -R 18 9.6 2 2.2 .3 L 13.4 13.6 13.4 20 1.6 L 11.2 20 15.6 20 1.6",
    /* Stairs */ "P 10 3 20.4 3 16.4 8 16.4 8 12.4 13 12.4 13 8.4 18 8.4 18 4.4 21 4.4 21 20.4",
    /* Bus */ "R 2.2 5.4 19.6 12 2 -R 4.2 7.6 4.2 4.2 .5 -R 9.9 7.6 4.2 4.2 .5 -R 15.6 7.6 4.2 4.2 .5 -C 7 17.6 3.1 -C 17 17.6 3.1 C 7 17.8 2.3 C 17 17.8 2.3",
    /* Walk */ "C 13.4 4 2.2 L 12.8 8.4 11.6 13.6 2.8 L 11.6 13.6 8.2 20.4 2.1 L 12 13.6 15 16.6 2.1 L 15 16.6 15.8 20.6 2.1 L 12.4 8.4 8.4 11 1.8 L 8.4 11 7.8 14 1.6 L 13.2 8.4 16.8 11.8 1.8",
    /* Drop */ "C 12 14.8 5.9 P 3 12 2.4 17.1 11.9 6.9 11.9 -A 12 14.8 3.5 95 170 1.3",
    /* Bag */ "r 8.6 3 6.8 7 1.4 1.8 R 3.4 7 17.2 13 2 -L 8 7 8 20 1.2 -L 16 7 16 20 1.2",
    /* Tug */ "R 2.4 10 19.2 7 1.6 R 12.4 5.6 6.6 6 1 -R 14 7.2 3.6 2.8 .3 -C 7 17 3.2 -C 17 17 3.2 C 7 17.4 2.4 C 17 17.4 2.4 L 1.6 13.6 .6 13.6 1.4",
    /* Moon */ "C 11.4 12.4 8.6 -C 15.8 9.2 7.6",
    /* Sun */ "C 12 12 4.4 Y 12 12 7.2 10 8 1.9",
    /* Crown */ "P 7 4 17.4 3 7.6 8.2 12 12 5.2 15.8 12 21 7.6 20 17.4 R 4 18.6 16 2.2 .6 C 3 7 1.4 C 12 4.4 1.4 C 21 7 1.4",
    /* Star */ "S 12 12.6 10 4.4 5",
    /* Heart */ "C 8 9 4.6 C 16 9 4.6 P 4 4.2 11.6 12 8 19.8 11.6 12 20.4",
    /* Paper */ "R 4.6 2.4 14.8 19.2 1.8 -L 8 7.4 16 7.4 1.5 -L 8 11 16 11 1.5 -L 8 14.6 12.4 14.6 1.5",
    /* Globe */ "c 12 12 8.6 1.8 L 3.6 12 20.4 12 1.5 L 12 3.6 12 20.4 1.5 A 5.4 12 10.8 -50 50 1.5 A 18.6 12 10.8 130 230 1.5",
    /* Pin */ "C 12 9.4 6.6 P 3 12 22.4 6.4 12.8 17.6 12.8 -C 12 9.4 2.6",
    /* Clock */ "c 12 12 8.4 2.2 L 12 7.4 12 12 2 L 12 12 15.6 14 2",
    /* Calendar */ "R 3.2 4.6 17.6 16 2 -R 5.2 9.6 13.6 9 .6 L 8 2.8 8 6 2 L 16 2.8 16 6 2 R 6.8 11.2 2.8 2.4 .3 R 10.6 11.2 2.8 2.4 .3 R 14.4 11.2 2.8 2.4 .3 R 6.8 14.8 2.8 2.4 .3 R 10.6 14.8 2.8 2.4 .3",
    /* Seat */ "R 5.4 2.8 4.4 12 1.8 R 5.4 11.4 12.6 4.4 1.8 L 8 15 8 20.8 2 L 16 15 16 20.8 2",
    /* Gate */ "R 4 2.6 16 18.8 1.2 -R 6 4.6 5.2 16.8 .3 -R 12.8 4.6 5.2 16.8 .3 C 9.8 13 1 C 14.2 13 1",
    /* Lock */ "A 12 9.6 4.4 180 360 2.4 L 7.6 9.6 7.6 12 2.4 L 16.4 9.6 16.4 12 2.4 R 4.6 10.6 14.8 10.4 2 -C 12 15 1.7 -L 12 15 12 18 1.3",
    /* Check */ "L 4.6 12.8 9.8 18 3 L 9.8 18 19.6 6.6 3",
    /* Cross */ "L 6 6 18 18 2.8 L 18 6 6 18 2.8",
    /* Plus */ "L 12 5 12 19 2.8 L 5 12 19 12 2.8",
    /* Minus */ "L 5 12 19 12 2.8",
    /* Play */ "P 3 7 4 20.4 12 7 20",
    /* Pause */ "R 6 4.4 4.4 15.2 1 R 13.6 4.4 4.4 15.2 1",
    /* Fast */ "P 3 3 5 12 12 3 19 P 3 12 5 21 12 12 19",
    /* Up */ "P 3 12 6 20.4 17 3.6 17",
    /* Down */ "P 3 12 18 20.4 7 3.6 7",
    /* Warn */ "P 3 12 2.4 22.4 20.6 1.6 20.6 -L 12 9 12 14.4 2.2 -C 12 17.6 1.3",
    /* Info */ "C 12 12 9.4 -C 12 7.4 1.5 -L 12 11.4 12 17 2.5",
    /* Gear */ "Y 12 12 5 8.6 8 4 C 12 12 6.8 -C 12 12 3",
    /* Book */ "P 4 11.2 5.4 11.2 20.6 2.6 18.6 2.6 3.4 P 4 12.8 5.4 21.4 3.4 21.4 18.6 12.8 20.6 -L 5 8 9 9 1.1 -L 5 11.4 9 12.4 1.1 -L 19 8 15 9 1.1 -L 19 11.4 15 12.4 1.1",
    /* Chart */ "R 3.6 12.4 4.2 8 .7 R 9.9 7.4 4.2 13 .7 R 16.2 3 4.2 17.4 .7",
    /* Bank */ "P 3 12 2.2 22 8.8 2 8.8 R 4.2 10 2.8 7 0 R 10.6 10 2.8 7 0 R 17 10 2.8 7 0 R 2.6 18.2 18.8 2.8 .5",
    /* Tag */ "P 5 3 3 12 2.6 21.4 12 12 21.4 2.6 12 -C 7.4 7.4 1.9",
    /* Shield */ "P 7 12 2 20 5 19.6 12.4 16.8 18 12 21.8 7.2 18 4.4 12.4 P 3 4.4 12.4 4 5 12 2 -L 8 11.6 11 14.8 1.9 -L 11 14.8 16.2 8.8 1.9",
    /* Runway */ "P 4 8.6 2.6 15.4 2.6 20 21.4 4 21.4 -L 12 4.8 12 7.2 1.3 -L 12 10 12 13 1.6 -L 12 16 12 19.4 1.9",
    /* Broom */ "L 18 3 12 11 2.2 P 4 8.2 10 14.8 15 11.6 21.6 2.8 15.6 -L 7.6 16.6 10 13.6 1 -L 10.2 18.6 12 15.4 1",
    /* Headset */ "A 12 11.6 7.8 180 360 2.2 R 2.4 11 4.6 7 1.5 R 17 11 4.6 7 1.5 A 13.4 16.6 5.8 15 90 1.6 C 12.6 21.8 1.5",
    /* Wheel */ "c 12 12 8.2 2.5 C 12 12 2.7 L 4.6 11 10 12 2 L 19.4 11 14 12 2 L 12 14 12 20 2",
    /* Helmet */ "C 12 13.4 8 -R 0 14 24 12 0 R 2 13.6 20 3.4 1.5 -L 9.4 6.8 9.4 12.6 1.2 -L 14.6 6.8 14.6 12.6 1.2",
    /* Passport */ "R 4.6 2.2 14.8 19.6 2 -c 12 9.8 3.9 1.4 -L 8.2 9.8 15.8 9.8 1.1 -L 8.4 17.4 15.6 17.4 1.6",
    /* Trash */ "R 5.2 7.6 13.6 13.8 1.8 R 3.4 4.2 17.2 2.4 1 R 9 2.2 6 3.4 1 -L 9.6 11 9.6 18 1.4 -L 14.4 11 14.4 18 1.4",
    /* Cash */ "R 2 5.4 20 13.2 1.8 -c 12 12 3.2 1.7 -C 5.6 12 1.2 -C 18.4 12 1.2",
    /* Hub */ "C 12 12 3.6 Y 12 12 3 9 6 1.5 C 21 12 2 C 16.5 19.8 2 C 7.5 19.8 2 C 3 12 2 C 7.5 4.2 2 C 16.5 4.2 2",
    /* Wind */ "L 3 9 14 9 2 A 14 6.2 2.8 -90 90 2 L 3 13 18 13 2 A 18 15.8 2.8 -90 90 2 L 3 17 10.4 17 2",
    /* Hourglass */ "R 4.6 2.4 14.8 2.8 .8 R 4.6 18.8 14.8 2.8 .8 P 3 6.6 5 17.4 5 12 12.4 P 3 6.6 19 17.4 19 12 11.6",
    /* Wand */ "L 4.4 19.6 14 10 2.6 S 17 7 5 1.8 4 S 8 5.6 3.4 1.1 4 S 19 16.4 3.4 1.1 4",
    /* Left */ "L 15 5 8 12 2.8 L 8 12 15 19 2.8",
    /* Right */ "L 9 5 16 12 2.8 L 16 12 9 19 2.8",
    /* Percent */ "L 18.4 5.6 5.6 18.4 2.2 c 7.2 7.2 2.7 2 c 16.8 16.8 2.7 2",
    /* Crane */ "L 8 21 8 3.4 2.4 L 3.6 6 20.6 6 2 L 8 3.4 14.6 6 1.2 L 17.6 6 17.6 11 1.2 R 15.6 11 4 3.6 .4 L 4.4 21 11.6 21 2",
    /* Shop */ "P 4 4 3.4 20 3.4 22 9 2 9 R 3.6 10 16.8 10.8 .8 -R 6 12.4 5 8.8 .3 -R 13 12.4 5 4.4 .3",
    /* Scissors */ "c 6.4 17.6 2.6 1.9 c 17.6 17.6 2.6 1.9 L 8 15.6 17.6 3.4 2 L 16 15.6 6.4 3.4 2",
    /* List */ "C 5 6 1.8 C 5 12 1.8 C 5 18 1.8 L 9.6 6 20 6 2.2 L 9.6 12 20 12 2.2 L 9.6 18 20 18 2.2",
    /* Trophy */ "R 7 2.8 10 4 .6 C 12 7.6 5 A 6.6 6.6 3 70 270 1.6 A 17.4 6.6 3 -90 110 1.6 R 11 12 2 5.6 0 R 7.4 17.4 9.2 3.4 .8",
    /* Link */ "r 2.4 8.6 10.4 6.8 3.4 2.2 r 11.2 8.6 10.4 6.8 3.4 2.2",
    /* Car */ "P 6 5.2 11 7.4 5.4 16.6 5.4 18.8 11 18.8 12 5.2 12 R 2.6 10.2 18.8 7 1.8 -P 4 7.2 10.2 8.6 7 11.2 7 11.2 10.2 -P 4 12.8 10.2 12.8 7 15.4 7 16.8 10.2 -C 7 17.2 3 -C 17 17.2 3 C 7 17.4 2.2 C 17 17.4 2.2",
    /* Garage */ "P 4 2 8.4 12 2.6 22 8.4 2 8.4 R 3.4 8 17.2 13 .6 -R 6 10.6 12 3 .3 -R 6 15.2 12 5.8 .3 R 7.6 16.4 8.8 3.2 1 -C 9.6 18 .7 -C 14.4 18 .7",
    /* Train */ "R 5 2.6 14 15.4 3.4 -R 7.2 6 9.6 5 .8 -C 8.8 14.4 1.2 -C 15.2 14.4 1.2 L 8.4 17.6 5.4 21.6 1.8 L 15.6 17.6 18.6 21.6 1.8 L 7.4 20.2 16.6 20.2 1.3",
    /* Metro */ "C 12 12 9.8 -P 4 6.2 17 6.2 7 8.6 7 8.6 17 -P 4 15.4 17 15.4 7 17.8 7 17.8 17 -L 7.4 7.6 12 14.4 2.3 -L 16.6 7.6 12 14.4 2.3",
    /* Taxi */ "R 9 2.8 6 3.2 .7 P 6 5.2 12 7.4 6.6 16.6 6.6 18.8 12 18.8 13 5.2 13 R 2.6 11.2 18.8 6.4 1.6 -P 4 7.4 11.2 8.6 8.2 11.2 8.2 11.2 11.2 -P 4 12.8 11.2 12.8 8.2 15.4 8.2 16.6 11.2 -C 7 17.6 3 -C 17 17.6 3 C 7 17.8 2.2 C 17 17.8 2.2",
    /* Smile */ "C 12 12 9.6 -C 8.6 9.6 1.5 -C 15.4 9.6 1.5 -A 12 12 5 20 160 1.8",
    /* Meh */ "C 12 12 9.6 -C 8.6 9.6 1.5 -C 15.4 9.6 1.5 -L 8 15.6 16 15.6 1.8",
    /* Frown */ "C 12 12 9.6 -C 8.6 9.6 1.5 -C 15.4 9.6 1.5 -A 12 19.4 5 215 325 1.8",
    /* Cup */ "R 4 8 12 10.4 3 -R 4 5 12 4 0 R 4 8.6 12 2 0 c 17 12 3 1.8 R 3 19.4 14.6 1.8 .8 L 7.6 6.4 7.6 3 1.4 L 12 6.4 12 3 1.4",
    /* Food */ "L 7.4 3 7.4 21 2.2 L 4.6 3 4.6 8.4 1.3 L 10.2 3 10.2 8.4 1.3 L 4.6 9 10.2 9 2 L 16.6 3 16.6 21 2.2 P 4 15.6 3 19.6 5 19.6 12.6 15.6 13.4",
    /* Wc */ "C 7 5 2.3 R 4.4 8 5.2 7 1.2 R 5 13 1.7 8 .6 R 7.4 13 1.7 8 .6 L 12 3 12 21 1.1 C 17 5 2.3 P 3 17 7.4 20.8 16 13.2 16 R 15.2 15 1.5 6 .6 R 17.4 15 1.5 6 .6",
};

// The marks on the airlines' tails, white on the tail colour.
enum Mark { WING, GULL, STAR5, SUNM, WAVE, PEAKS, LEAF, CHEVRON, CROWNM, GLOBEM, COMPASS, PALM, SNOW, BOLT, GEM, RINGM, PINE, SHIELDM, MARKS };
const char* const kMarks[MARKS] = {
    "L 5.4 17 19 7.4 2.9 L 8.2 18.6 17.4 12.6 2.4 L 11 19.8 16 17 2",
    "A 7.6 14.4 5.2 205 335 2.4 A 16.8 14.4 5.2 205 335 2.4 A 13.6 19.4 2.8 210 330 1.6 A 18.6 19.4 2.8 210 330 1.6",
    "S 12 12.8 8.6 3.7 5",
    "C 12 12 4 Y 12 12 6.2 9 10 1.6",
    "A 7.2 9.6 3.2 180 360 2.1 A 13.6 9.6 3.2 0 180 2.1 L 16.8 9.6 19 8 2.1 A 7.2 16 3.2 180 360 2.1 A 13.6 16 3.2 0 180 2.1 L 16.8 16 19 14.4 2.1",
    "P 3 3.4 18.6 10 6 16.6 18.6 P 3 11.6 18.6 16.4 10.4 21 18.6 -L 10 6 12.4 10.4 1.1 -L 10 6 7.8 10.2 1.1",
    "C 6.6 17.4 12.4 &C 17.4 6.6 12.4 -L 7 7 18.4 18.4 1.2",
    "P 6 3.6 6 8.6 6 13.6 12 8.6 18 3.6 18 8.6 12 P 6 11 6 16 6 21 12 16 18 11 18 16 12",
    "P 7 4.4 17.4 3.6 8.4 8.4 12.4 12 6.4 15.6 12.4 20.4 8.4 19.6 17.4 R 4.4 18.6 15.2 1.8 .5",
    "c 12 12 7.6 1.7 L 4.6 12 19.4 12 1.4 A 6.2 12 9.6 -50 50 1.4 A 17.8 12 9.6 130 230 1.4",
    "S 12 12 9.4 2.6 4 -C 12 12 1.4",
    "L 12.4 20 12 10 2.2 A 7.8 11 4.6 200 350 2 A 16.2 11 4.6 190 340 2 A 8.6 14.6 5 225 320 1.7 A 15.4 14.6 5 220 315 1.7",
    "Y 12 12 0 8.8 6 1.8 c 12 12 4.4 1.3",
    "P 6 13.8 2.8 5.8 13.6 11 13.6 9.8 21.4 18.2 10 12.8 10",
    "P 4 12 3 19.4 12 12 21 4.6 12 -P 4 12 8 15.2 12 12 16 8.8 12",
    "c 12 12 6.2 3.2",
    "P 3 12 2.8 17 9.6 7 9.6 P 3 12 6.8 18.6 15.8 5.4 15.8 R 10.9 15 2.2 5.6 .3",
    "P 7 12 3 19 5.6 18.6 12.2 16 17.6 12 21 8 17.6 5.4 12.2 P 3 5.4 12.2 5 5.6 12 3 -R 11 7 2 10 .2 -R 8 9.6 8 2 .2",
};
const unsigned char kAirlineMark[48] = {
    WING, CHEVRON, RINGM, GEM, STAR5, STAR5, GULL, SUNM, PEAKS, GULL, COMPASS, WAVE, GULL, SHIELDM, SUNM, CHEVRON, BOLT, WING, GULL, LEAF, LEAF, BOLT, RINGM, GEM,
    PALM, PEAKS, WAVE, PEAKS, WAVE, PINE, PEAKS, LEAF, GLOBEM, GLOBEM, COMPASS, CROWNM, RINGM, STAR5, GLOBEM, COMPASS, SUNM, PALM, LEAF, PALM, WAVE, PALM, SNOW, SUNM,
};

// The airlines after the first 48 take theirs in turn, from those that suit what they fly - and another
// pattern behind it (logo()), so that no two look the same.
int markOf(int al) {
    if (al < 48) return kAirlineMark[al];
    static const unsigned char of[CR_KINDS][8] = {
        {WING, SHIELDM, CROWNM, COMPASS, CHEVRON, STAR5, GULL, PEAKS}, {BOLT, RINGM, GEM, WING, CHEVRON, LEAF, GULL, SUNM},
        {PEAKS, PINE, WAVE, LEAF, GULL, SNOW, COMPASS, WING}, {GLOBEM, COMPASS, CROWNM, STAR5, WAVE, SHIELDM, WING, RINGM},
        {PALM, SUNM, WAVE, GULL, LEAF, STAR5, GEM, SNOW}};
    int k = std::max(0, std::min(CR_KINDS - 1, Sim::airline(al).kind));
    return of[k][(al * 5 + al / 8) % 8];
}

// ---------------------------------------------------------------- the shapes

struct P2 { float x, y; };
struct Shape { char kind = 0, op = '+'; std::vector<float> v; };

float segD(P2 p, P2 a, P2 b) {
    float dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy;
    float t = l > 0 ? std::max(0.0f, std::min(1.0f, ((p.x - a.x) * dx + (p.y - a.y) * dy) / l)) : 0.0f;
    return hypotf(p.x - a.x - dx * t, p.y - a.y - dy * t);
}
float polyD(P2 p, const std::vector<float>& v) {
    float d = 1e9f;
    bool in = false;
    size_t n = v.size() / 2;
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        P2 a{v[2 * i], v[2 * i + 1]}, b{v[2 * j], v[2 * j + 1]};
        d = std::min(d, segD(p, a, b));
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) in = !in;
    }
    return in ? -d : d;
}
float rectD(P2 p, const float* v) {
    float r = v[4], qx = fabsf(p.x - v[0] - v[2] / 2) - (v[2] / 2 - r), qy = fabsf(p.y - v[1] - v[3] / 2) - (v[3] / 2 - r);
    return hypotf(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - r;
}

std::vector<Shape> parse(const char* s) {
    std::vector<Shape> out;
    float turn = 0;
    const char* c = s;
    auto num = [&]() { char* e; float v = strtof(c, &e); c = e; return v; };
    auto rot = [&](float& x, float& y) {
        float a = turn * DEG2RAD, dx = x - 12, dy = y - 12;
        x = 12 + dx * cosf(a) - dy * sinf(a);
        y = 12 + dx * sinf(a) + dy * cosf(a);
    };
    while (*c) {
        while (*c == ' ') c++;
        if (!*c) break;
        Shape q;
        if (*c == '-' || *c == '&') q.op = *c++;
        q.kind = *c++;
        if (q.kind == '@') { turn = num(); continue; }
        int n = q.kind == 'C' ? 3 : q.kind == 'c' ? 4 : q.kind == 'L' || q.kind == 'R' || q.kind == 'S' ? 5 : q.kind == 'r' || q.kind == 'A' || q.kind == 'Y' ? 6 : q.kind == 'P' ? 1 : 0;
        if (!n) break;
        for (int i = 0; i < n; i++) q.v.push_back(num());
        if (q.kind == 'P') {
            int k = (int)q.v[0];
            q.v.clear();
            for (int i = 0; i < k; i++) { float x = num(), y = num(); rot(x, y); q.v.push_back(x); q.v.push_back(y); }
        } else if (q.kind == 'S') {
            std::vector<float> w;
            int k = (int)q.v[4];
            for (int i = 0; i < 2 * k; i++) {
                float a = -PI / 2 + PI * i / k, r = i % 2 ? q.v[3] : q.v[2];
                w.push_back(q.v[0] + r * cosf(a));
                w.push_back(q.v[1] + r * sinf(a));
            }
            q.kind = 'P';
            q.v = w;
        } else if (q.kind == 'Y') {
            std::vector<float> w = q.v;
            for (int i = 0; i < (int)w[4]; i++) {
                float a = 2 * PI * i / w[4] - (w[4] == 6 ? 0 : PI / 2);
                Shape l;
                l.kind = 'L';
                l.op = q.op;
                l.v = {w[0] + w[2] * cosf(a), w[1] + w[2] * sinf(a), w[0] + w[3] * cosf(a), w[1] + w[3] * sinf(a), w[5]};
                out.push_back(l);
            }
            continue;
        } else if (turn != 0 && q.kind == 'L') { rot(q.v[0], q.v[1]); rot(q.v[2], q.v[3]); }
        out.push_back(q);
    }
    return out;
}

// The distance from p to the edge of the figure, < 0 inside.
float distTo(const std::vector<Shape>& sh, P2 p) {
    float d = 1e9f;
    for (auto& q : sh) {
        const float* v = q.v.data();
        float e = 1e9f;
        switch (q.kind) {
            case 'C': e = hypotf(p.x - v[0], p.y - v[1]) - v[2]; break;
            case 'c': e = fabsf(hypotf(p.x - v[0], p.y - v[1]) - v[2]) - v[3] / 2; break;
            case 'L': e = segD(p, {v[0], v[1]}, {v[2], v[3]}) - v[4] / 2; break;
            case 'R': e = rectD(p, v); break;
            case 'r': e = fabsf(rectD(p, v) + v[5] / 2) - v[5] / 2; break;
            case 'P': e = polyD(p, q.v); break;
            case 'A': {
                float a = atan2f(p.y - v[1], p.x - v[0]) * RAD2DEG;
                while (a < v[3]) a += 360;
                if (a <= v[4]) e = fabsf(hypotf(p.x - v[0], p.y - v[1]) - v[2]);
                else {
                    float a0 = v[3] * DEG2RAD, a1 = v[4] * DEG2RAD;
                    e = std::min(hypotf(p.x - v[0] - v[2] * cosf(a0), p.y - v[1] - v[2] * sinf(a0)), hypotf(p.x - v[0] - v[2] * cosf(a1), p.y - v[1] - v[2] * sinf(a1)));
                }
                e -= v[5] / 2;
                break;
            }
            default: break;
        }
        d = q.op == '-' ? std::max(d, -e) : q.op == '&' ? std::max(d, e) : std::min(d, e);
    }
    return d;
}

float cover(float d, float scale) { return std::max(0.0f, std::min(1.0f, 0.5f - d * scale)); }

std::map<std::pair<int, int>, Texture2D> icons, logos;

Texture2D upload(const std::vector<Color>& px, int n) {
    Image img = {(void*)px.data(), n, n, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    Texture2D t = LoadTextureFromImage(img);
    SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    return t;
}

}  // namespace

void icon(Ico i, float x, float y, float size, Color c) {
    int n = (int)lroundf(size * U);
    if (i == Ico::None || i >= Ico::Count || n < 4 || n > 512) return;
    auto& t = icons[{(int)i, n}];
    if (!t.id) {
        std::vector<Shape> sh = parse(kIcons[(int)i]);
        std::vector<Color> px((size_t)n * (size_t)n);
        float k = 24.0f / n;
        for (int yy = 0; yy < n; yy++)
            for (int xx = 0; xx < n; xx++) px[(size_t)yy * n + xx] = {255, 255, 255, (unsigned char)(255 * cover(distTo(sh, {(xx + 0.5f) * k, (yy + 0.5f) * k}), 1 / k))};
        t = upload(px, n);
    }
    DrawTexture(t, (int)lroundf(x), (int)lroundf(y), c);
}

void iconIn(Ico i, Rectangle r, float size, Color c) { icon(i, r.x + (r.width - size * U) / 2, r.y + (r.height - size * U) / 2, size, c); }

Color airlineColour(int al) {
    Color a = {120, 132, 152, 255}, b;
    if (al >= 0) liveryColours(Sim::airline(al).livery, a, b);
    return a;
}

void logo(int al, float x, float y, float size) {
    int n = (int)lroundf(size * U);
    if (n < 6 || n > 512) return;
    if (al < 0) al = -1;
    auto& t = logos[{al, n}];
    if (!t.id) {
        Color tail = {88, 102, 128, 255}, second = {150, 166, 190, 255};
        if (al >= 0) liveryColours(Sim::airline(al).livery, tail, second);
        std::vector<Shape> sh = parse(al >= 0 ? kMarks[markOf(al)] : kIcons[(int)Ico::Plane]);
        std::vector<Color> px((size_t)n * (size_t)n);
        const float k = 24.0f / n, box[5] = {0.2f, 0.2f, 23.6f, 23.6f, 6};
        // a light tail (yellow, white) takes a dark mark
        float light = 0.3f * tail.r + 0.59f * tail.g + 0.11f * tail.b;
        Color mark = light > 175 ? Color{24, 30, 44, 255} : WHITE;
        auto mix = [](Color a, Color b, float u) { return Color{(unsigned char)(a.r + (b.r - a.r) * u), (unsigned char)(a.g + (b.g - a.g) * u), (unsigned char)(a.b + (b.b - a.b) * u), 255}; };
        for (int yy = 0; yy < n; yy++)
            for (int xx = 0; xx < n; xx++) {
                P2 p{(xx + 0.5f) * k, (yy + 0.5f) * k};
                Color c = mix(tail, WHITE, 0.14f * (1 - p.y / 24));                              // a little light from above
                float band;                                                                      // where the second colour goes
                switch (al < 48 ? 0 : (al / 8) % 5) {
                    case 1: band = fabsf(p.x * 0.7071f + p.y * 0.7071f - 27.5f) - 2.2f; break;     // across the corner
                    case 2: band = p.y - 3.2f; break;                                              // along the top
                    case 3: band = p.x - 3.0f; break;                                              // up the side
                    case 4: band = 10.6f - hypotf(p.x - 12, p.y - 12); break;                      // all round
                    default: band = (21.4f - p.y + 0.10f * p.x) * 0.99f; break;                    // along the foot
                }
                c = mix(c, second, cover(band, 1 / k));
                c = mix(c, mark, cover(distTo(sh, p), 1 / k));
                c.a = (unsigned char)(255 * cover(rectD(p, box), 1 / k));
                px[(size_t)yy * n + xx] = c;
            }
        t = upload(px, n);
    }
    DrawTexture(t, (int)lroundf(x), (int)lroundf(y), WHITE);
}

void unloadIcons() {
    for (auto* m : {&icons, &logos}) {
        for (auto& t : *m) if (t.second.id) UnloadTexture(t.second);
        m->clear();
    }
}

}  // namespace gfx
