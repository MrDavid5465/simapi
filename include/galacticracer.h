#ifndef _GALACTICRACERDATA_H
#define _GALACTICRACERDATA_H

#include <stdint.h>

/* STAR WARS: Galactic Racer has no telemetry of its own. A UE4SS Lua mod (GalacticRacerShm) writes one of these
 * frames per game frame to /dev/shm/swgr_telemetry. Under Proton it does so through drive Z:, without a bridge. */

#define GALACTICRACER_FRAME_VERSION 3

#define GALACTICRACER_FLAG_HAS_VEHICLE 1
#define GALACTICRACER_FLAG_DRIFTING    2
#define GALACTICRACER_FLAG_RACE_DONE   32
#define GALACTICRACER_FLAG_PAUSED      128

#define GALACTICRACER_CLASS_CAR     1
#define GALACTICRACER_CLASS_BIKE    2
#define GALACTICRACER_CLASS_SKIMMER 3
#define GALACTICRACER_CLASS_POD     4

/* BoostState: 2 is normal running, 1 and 3 lead into and out of it, 4 is boosting. */
#define GALACTICRACER_BOOST_STARTING 3
#define GALACTICRACER_BOOST_ON       4

/* RamjetState: 0 is not ready, 1 ready, 6 cooling down, 7 exploded. */
#define GALACTICRACER_RAMJET_ENGAGING 2
#define GALACTICRACER_RAMJET_ACTIVE   3
#define GALACTICRACER_RAMJET_CRITICAL 4
#define GALACTICRACER_RAMJET_GRACE    5

#pragma pack(push, 1)

typedef struct
{
    float dirx, diry, dirz;             /* world direction */
    float localx, localy, localz;       /* cm from the vehicle's centre */
    float pointvelocitydelta;           /* cm/s */
    int32_t id;
    uint8_t othervehicle;
}
GalacticRacerCollision;

typedef struct
{
    char magic[4];                      /* "SWGR" */
    uint16_t version;
    uint16_t size;
    uint32_t seq;
    double simtime;
    float dt;
    uint32_t flags;
    uint8_t vehicleclass;
    uint8_t collisioncount;

    float speedkmh;
    float topspeedkmh;                  /* of this vehicle with its upgrades; boosting exceeds it */
    float relvelx, relvely, relvelz;    /* cm/s: forward, right, up */
    float angvelx, angvely, angvelz;
    float slipdegrees;
    float steerinput;
    float steerintent;
    float throttle;
    float brake;
    float rpm;
    float rpmscale;
    float ongroundscale;
    float levitationscale;
    float timeinair;                    /* s */
    float roll, pitch;                  /* radians */
    float speedscale;
    float quatx, quaty, quatz, quatw;
    float groundnormalx, groundnormaly, groundnormalz;
    float ramjetheat;
    float ramjetbypassheat;
    float bypassoverheat;
    float afterburnerenergy;
    float boosttransitionscale;
    float crashtimeremaining;
    float draftingscale;
    float airbrakescale;
    float predictedhittime;

    uint8_t booststate;
    uint8_t ramjetstate;
    uint8_t afterburnerstate;
    uint8_t landingstate;
    uint8_t perfectlandingstate;
    uint8_t inputmode;
    uint8_t draftingstate;
    uint8_t energybrakestate;

    GalacticRacerCollision collisions[4];

    /* Counted by the mod, which sees every frame: most impacts are over before a poll at 60 Hz would notice. */
    uint32_t impactcount;
    float impactspeed;                  /* m/s of velocity change */
    float impactx, impacty;             /* cm from the vehicle's centre: forward, right */
    uint32_t landingcount;
    float landingairtime;               /* s */

    uint32_t seqend;                    /* equals seq unless the frame was caught mid-write */
}
GalacticRacerFrame;

#pragma pack(pop)

_Static_assert(sizeof(GalacticRacerFrame) == 346, "must match FRAME_SIZE in the mod");

#endif
