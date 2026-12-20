// view3d_office.cpp - the offices (office.h) shown over the live 3D view.
#include "gfx.h"
#include "mobile.h"
#include "navbar.h"
#include "view3d.h"

void View3D::officePage(float W, float H, Vector2 mp) {
    office.page = page;
    Rectangle area = {mobileLeft(), navH(), W - mobileLeft(), H - navH()};
    office.draw(*sim, *ap, area, mp, !mobileOn());   // a phone has the tabs in its own bar
    page = office.page;
    if (office.showFlight >= 0) {   // "show it in the airport"
        const Flight* f = sim->flightById(office.showFlight);
        sel = office.showFlight;
        office.showFlight = -1;
        selPax = -1;
        page = 0;
        if (f) {
            follow = sim->visible(*f);
            if (follow) { target = f->pose.pos; distance = std::min(distance, 160.0f); }
        }
    }
}
