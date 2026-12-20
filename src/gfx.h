// gfx.h - the pictures of the menus: icons, airline logos, photographs of the aircraft and vehicles
// (taken of the game's own 3D models), and the few widgets they are used in. Nothing is loaded from
// files: an icon is a handful of shapes, drawn sharp at any size.
// Sizes and places are in pixels, lettering and icon sizes in units of the interface scale U.
#pragma once
#include "raylib.h"
#include "ui.h"
#include <string>
#include <vector>

struct AircraftInfo;
struct Airport;
class Sim;

namespace gfx {

constexpr Color kPage = {12, 18, 32, 250}, kPanel = {20, 29, 49, 255}, kCard = {29, 41, 67, 255}, kCardHi = {40, 57, 92, 255}, kLine = {56, 76, 116, 255};
constexpr Color kText = {236, 241, 250, 255}, kDim = {156, 172, 200, 255}, kFaint = {100, 117, 148, 255};
constexpr Color kBlue = {70, 156, 255, 255}, kGreen = {70, 200, 126, 255}, kYellow = {255, 205, 74, 255}, kOrange = {255, 154, 66, 255}, kRed = {245, 94, 94, 255},
                kPurple = {178, 130, 255, 255}, kTeal = {66, 208, 202, 255};

enum class Ico {
    None, Menu, Pencil, Cube, Tower, Coins, People, Person, Save, Folder, Home, Plane, Depart, Arrive, Jetway, Stairs, Bus, Walk, Drop, Bag, Tug, Moon, Sun, Crown, Star,
    Heart, Paper, Globe, Pin, Clock, Calendar, Seat, Gate, Lock, Check, Cross, Plus, Minus, Play, Pause, Fast, Up, Down, Warn, Info, Gear, Book, Chart, Bank, Tag, Shield,
    Runway, Broom, Headset, Wheel, Helmet, Passport, Trash, Cash, Hub, Wind, Hourglass, Wand, Left, Right, Percent, Crane, Shop, Scissors, List, Trophy, Link, Car, Garage, Train, Metro, Taxi, Smile, Meh, Frown, Cup, Food, Wc, Count
};
// (moodIcon, moodColour: office_pax.cpp - a face for 0 to 100)
void icon(Ico i, float x, float y, float size, Color c);            // size in U; x, y = top left
void iconIn(Ico i, Rectangle r, float size, Color c);               // in the middle of r

// ---- airlines: the logo in the colours of the aircraft's tail, -1 = private
void logo(int airline, float x, float y, float size);
Color airlineColour(int airline);

// ---- photographs. They are taken one a frame (makePictures, before anything else is drawn); until
// then the place is dark.
void planePicture(const AircraftInfo* ac, int livery, Rectangle r, float round = 8);
void vehiclePicture(int kind, Rectangle r, float round = 8);
void makePictures();
bool picturesWaiting();
void unload();
// The airport from the air, w x h pixels, for the list of saved games.
std::vector<unsigned char> airportPicture(const Airport& ap, const Sim* sim, int w, int h);
// A picture that was read from a file, cut to fill r. key = what it is remembered by.
void filePicture(const std::string& key, int w, int h, const std::vector<unsigned char>& rgb, Rectangle r, float round = 8);
void forgetFilePictures();

// ---- lettering: a proportional face; px in U
void text(const std::string& s, float x, float y, float px, Color c);
void textR(const std::string& s, float xRight, float y, float px, Color c);
void textC(const std::string& s, Rectangle r, float px, Color c);       // in the middle of r
float textW(const std::string& s, float px);
std::string cut(const std::string& s, float w, float px);               // ... what fits, with dots
std::vector<std::string> wrap(const std::string& s, float w, float px, int maxLines = 99);
// The operations speak in capitals; this makes a sentence of it: "YOUR FEES ARE TOO HIGH FOR BLUEWING"
// becomes "Your fees are too high for Bluewing".
std::string say(const std::string& s);
std::string title(const std::string& s);     // "Blue Horizon"
std::string cash(double v, bool sign = false);   // 12 340, 48.2 K, 3.10 M

// ---- widgets. The mouse is the one given to begin() (the phones' pages have one of their own).
void begin(Vector2 mouse, bool active = true);
void end();                                   // the tip under the mouse, on top of everything
Vector2 mouse();
bool hot(Rectangle r);                        // the mouse is over it
bool tapped(Rectangle r);                     // ... and has just been pressed
void clip(Rectangle r);                       // only this part of the screen is drawn and takes clicks
void unclip();
void note(const std::string& name, Rectangle r);   // uiNote(), unless a list has scrolled it out of sight
void tip(Rectangle r, const std::string& s);  // shown while the mouse rests on r
void box(Rectangle r, float round, Color c);
void frame(Rectangle r, float round, float w, Color c);
enum Kind { Plain, Primary, Good, Danger, Ghost, On, Off };
// note = the name the tutorials and the demo player know it by (ui.h), "" = its label.
bool button(Rectangle r, const std::string& label, Ico i = Ico::None, Kind k = Plain, const std::string& note = "", float px = 13);
float chip(float x, float y, Ico i, const std::string& s, Color c, float px = 12);   // an icon with a word: returns its width
void meter(Rectangle r, float v, Color c);                                          // 0..1
void ring(Vector2 c, float r, float w, float v, Color col);                         // a round meter
bool toggle(Rectangle r, const std::string& label, bool on);                        // a switch; true = it was pressed
int stepper(Rectangle r, const std::string& value);                                 // - value +: -1, 0, 1
// A tile with a big figure.
void tile(Rectangle r, Ico i, Color c, const std::string& value, const std::string& label);
float scrollbar(Rectangle area, float content, float& scroll);                       // wheel and bar; returns the scroll in pixels

}  // namespace gfx
