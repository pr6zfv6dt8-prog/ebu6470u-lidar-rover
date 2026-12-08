#ifndef AMR_ASTAR_H
#define AMR_ASTAR_H

#include "amr_types.h"
#include "ogm.h"

/*
 * 8-connected A* over the occupancy grid.
 * allow_unknown permits explicitly requested routes through unexplored cells.
 */
extern int amr_plan_diag;

bool amr_plan_path(const AmrMap *map, float sx, float sy, float gx, float gy,
                   bool allow_unknown, AmrPath *path);
/* Plan through observed space to the goal or to a reachable exploration frontier. */
bool amr_plan_maze_path(const AmrMap *map, float sx, float sy, float gx, float gy,
                       AmrPath *path);
/* Heading- and commitment-aware variant used by mission control to avoid U-turns
 * and frontier ping-ponging while preserving compatibility with legacy callers. */
bool amr_plan_maze_path_guided(const AmrMap *map, float sx, float sy, float heading,
                               float gx, float gy, bool has_prev, float prev_x, float prev_y,
                               AmrPath *path);

#endif
