#include <math.h>
#include <string.h>
#include <unistd.h>

#include "../simmap.h"
#include "../simdata.h"
#include "../simmapper.h"
#include "../../include/galacticracer.h"

/* No new frame for this long: the game is loading, has closed or lost the mod. */
#define GALACTIC_RACER_STALE_MS 500

#define DEGREES (180.0 / 3.14159265358979323846)

/* Read with pread(), not mmap(): the game truncates the file when it starts, and touching a mapping of a truncated
 * file kills the reader with SIGBUS. */
static bool read_frame(int fd, GalacticRacerFrame* frame)
{
    return pread(fd, frame, sizeof(*frame), 0) == (ssize_t) sizeof(*frame)
           && memcmp(frame->magic, "SWGR", 4) == 0
           && frame->version == GALACTICRACER_FRAME_VERSION
           && frame->size == sizeof(*frame)
           && frame->seq == frame->seqend;
}

static const char* vehicle_name(uint8_t vehicleclass)
{
    switch (vehicleclass)
    {
        case GALACTICRACER_CLASS_CAR:
            return "Land Speeder";
        case GALACTICRACER_CLASS_BIKE:
            return "Speeder Bike";
        case GALACTICRACER_CLASS_SKIMMER:
            return "Skim Speeder";
        case GALACTICRACER_CLASS_POD:
            return "Podracer";
        default:
            return "Unknown";
    }
}

/* The game's hovering vehicles have no tyres, springs or gears. Its events are presented as the signals that shaker
 * and wheel effects already use, so one configuration works for this game and for car sims:
 *
 *   suspension   landings, on all corners, and impacts, on the corner that was hit
 *   tyre slip    drifting (rear)
 *   tyre lock    braking hard at speed (front)
 *   gear         1 normally, 2 while boosting: a shift when boost starts and when it ends
 *   fuel         the afterburner's, 0 to 1: it burns while the afterburner is on and refills by itself
 *   rpm          the engine, and above SHIFT_LIGHTS_FROM the heat of the ramjet, so shift lights warn before it explodes
 *
 * Most configurations set no thresholds and play at full volume for any value above 0, so each signal is exactly 0
 * unless something worth feeling happens. The limits come from recordings of all four vehicle types. */

#define MIN_IMPACT          2.0     /* m/s; less is brushing against something */
#define FULL_IMPACT         50.0
#define FULL_LANDING        2.0     /* s in the air */
#define FULL_BUMP           0.1     /* m of suspension travel */
#define BUMP_MIN_MS         120.0
#define BUMP_EXTRA_MS       230.0

#define MIN_DRIFT           8.0     /* degrees */
#define FULL_DRIFT          30.0
#define MIN_HARD_BRAKE      0.3
#define MIN_GRIP_SPEED      80.0    /* km/h, for drifting and braking */

/* Revs sit at their maximum whenever the throttle is down (98% of a skim speeder race), which would keep shift lights
 * flashing. Shift lights commonly start near 75% and flash from 98%, so the engine alone stays below that range. The
 * ramjet climbs through it as it heats up (0 to 1 in about 7 s) and reaches the limiter in the critical phase, which
 * ends in an explosion after about 2 s. Cooling down afterwards is not a warning, so it shows nothing. */
#define MAX_RPM             10000
#define SHIFT_LIGHTS_FROM   0.75
#define SHIFT_LIGHTS_FULL   0.95

enum { FL, FR, RL, RR };

static double limit(double v, double low, double high)
{
    return fmin(fmax(v, low), high);
}

static double bump_now(const GalacticRacerMap* map, int corner, uint64_t now)
{
    double length = BUMP_MIN_MS + BUMP_EXTRA_MS * map->bump_strength[corner];
    double left = 1.0 - (double) (now - map->bump_start[corner]) / length;
    return map->bump_strength[corner] * fmax(left, 0);
}

static void bump(GalacticRacerMap* map, int corner, double strength, uint64_t now)
{
    /* A light touch must not cut a hard hit short. */
    if (strength >= bump_now(map, corner, now))
    {
        map->bump_strength[corner] = strength;
        map->bump_start[corner] = now;
    }
}

static void map_bumps(SimData* simdata, GalacticRacerMap* map, const GalacticRacerFrame* f)
{
    uint64_t now = simdata->mtick;

    /* Counts start again from 0 with the game, so only a rise is an event. */
    if (f->landingcount > map->last_landingcount)
    {
        for (int i = 0; i < 4; i++)
        {
            bump(map, i, limit(f->landingairtime / FULL_LANDING, 0.2, 1), now);
        }
    }
    if (f->impactcount > map->last_impactcount && f->impactspeed >= MIN_IMPACT)
    {
        double strength = limit(sqrt(f->impactspeed / FULL_IMPACT), 0, 1);
        bool front = f->impactx > -50, rear = f->impactx < 50;
        bool right = f->impacty > -50, left = f->impacty < 50;
        if (front && left)  { bump(map, FL, strength, now); }
        if (front && right) { bump(map, FR, strength, now); }
        if (rear && left)   { bump(map, RL, strength, now); }
        if (rear && right)  { bump(map, RR, strength, now); }
    }
    map->last_landingcount = f->landingcount;
    map->last_impactcount = f->impactcount;

    double travel[4];
    for (int i = 0; i < 4; i++)
    {
        travel[i] = FULL_BUMP * bump_now(map, i, now);
    }
    map_suspension_velocity(simdata, travel);
    memcpy(simdata->suspension, travel, sizeof(travel));
}

static uint32_t shown_rpm(const GalacticRacerFrame* f)
{
    double rpm = limit(f->rpm / MAX_RPM, 0, 1) * (SHIFT_LIGHTS_FROM - 0.01);
    switch (f->ramjetstate)
    {
        case GALACTICRACER_RAMJET_ENGAGING:
        case GALACTICRACER_RAMJET_ACTIVE:
            rpm = SHIFT_LIGHTS_FROM + (SHIFT_LIGHTS_FULL - SHIFT_LIGHTS_FROM) * limit(f->ramjetheat, 0, 1);
            break;
        case GALACTICRACER_RAMJET_CRITICAL:
        case GALACTICRACER_RAMJET_GRACE:
            rpm = 1;
            break;
    }
    return (uint32_t) lround(rpm * MAX_RPM);
}

static void map_grip(SimData* simdata, const GalacticRacerFrame* f)
{
    /* Slip ratio: negative is wheelspin, positive is locking. */
    double* slip = simdata->tyreslipratio;
    slip[FL] = slip[FR] = slip[RL] = slip[RR] = 0;

    if (f->speedkmh < MIN_GRIP_SPEED || f->timeinair > 0)
    {
        return;
    }

    double angle = fabs(f->slipdegrees);
    if (angle > MIN_DRIFT)
    {
        slip[RL] = slip[RR] = -limit((angle - MIN_DRIFT) / (FULL_DRIFT - MIN_DRIFT), 0, 1);
    }
    if (f->brake > MIN_HARD_BRAKE)
    {
        slip[FL] = slip[FR] = limit(f->brake, 0, 1);
    }
}

void map_galactic_racer_data(SimData* simdata, SimMap* simmap)
{
    GalacticRacerMap* map = &simmap->swgr;
    GalacticRacerFrame f;

    if (read_frame(map->fd_telemetry, &f) == false)
    {
        /* Mid-write now and then: keep the last values unless it goes on. */
        if (simdata->mtick - map->last_change > GALACTIC_RACER_STALE_MS)
        {
            simdata->simstatus = SIMAPI_STATUS_MENU;
        }
        return;
    }

    if (f.seq != map->last_seq)
    {
        /* The first frame ever seen may be left over from an earlier session, so it does not count as movement. */
        if (map->last_seq != 0)
        {
            map->last_change = simdata->mtick;
        }
        else
        {
            map->last_impactcount = f.impactcount;
            map->last_landingcount = f.landingcount;
        }
        map->last_seq = f.seq;
    }

    bool live = map->last_change != 0 && simdata->mtick - map->last_change <= GALACTIC_RACER_STALE_MS;
    bool driving = (f.flags & GALACTICRACER_FLAG_HAS_VEHICLE) != 0
                   && (f.flags & (GALACTICRACER_FLAG_RACE_DONE | GALACTICRACER_FLAG_PAUSED)) == 0;
    simdata->simstatus = (live && driving) ? SIMAPI_STATUS_ACTIVEPLAY : SIMAPI_STATUS_MENU;

    simdata->velocity = (uint32_t) lroundf(fmaxf(f.speedkmh, 0));
    simdata->rpms = shown_rpm(&f);
    simdata->maxrpm = MAX_RPM;
    simdata->idlerpm = 740;
    simdata->fuel = limit(f.afterburnerenergy, 0, 1);
    simdata->fuelcapacity = 1;

    bool boosting = f.booststate == GALACTICRACER_BOOST_STARTING || f.booststate == GALACTICRACER_BOOST_ON;
    simdata->gear = boosting ? SIMAPI_GEAR_SECOND : SIMAPI_GEAR_FIRST;
    simdata->maxgears = 2;
    strcpy(simdata->gearc, boosting ? "2" : "1");

    simdata->gas = f.throttle;
    simdata->brake = f.brake;
    simdata->steer = f.steerinput;
    simdata->roll = f.roll * DEGREES;
    simdata->pitch = f.pitch * DEGREES;

    /* Effects are muted for a car that rolls backwards or moves vertically, where its tyre data means nothing. Here
     * that would mute the landings, and any hit that spins the vehicle, so these two only say "driving forwards". */
    simdata->Xvelocity = f.relvely / 100.0;
    simdata->Yvelocity = fmax(f.speedkmh / 3.6, 0.1);
    simdata->Zvelocity = 0;

    map_bumps(simdata, map, &f);
    map_grip(simdata, &f);

    strncpy(simdata->car, vehicle_name(f.vehicleclass), sizeof(simdata->car) - 1);
}
