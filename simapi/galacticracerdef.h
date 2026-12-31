#ifndef _GALACTICRACERDEF_H
#define _GALACTICRACERDEF_H

#include <stdbool.h>
#include <stdint.h>

/* The launcher, which stays alive as long as the game. The game process itself is harder to recognise: its main
 * thread is renamed to "GameThread", and its path has spaces, where the lookup from inside a Flatpak cuts it off. */
#define GALACTIC_RACER_EXE "SWGR.exe"

#define GALACTIC_RACER_FILE "swgr_telemetry"

typedef struct
{
    bool has_telemetry;
    int fd_telemetry;
    uint32_t last_seq;
    uint64_t last_change;   /* ms; 0 until seq has been seen to move */

    /* Bumps being played on the suspension, per corner. */
    uint32_t last_impactcount;
    uint32_t last_landingcount;
    uint64_t bump_start[4]; /* ms */
    double bump_strength[4];
}
GalacticRacerMap;

#endif
