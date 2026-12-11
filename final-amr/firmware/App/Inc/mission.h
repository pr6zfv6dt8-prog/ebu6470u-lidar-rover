#ifndef AMR_MISSION_H
#define AMR_MISSION_H

#include "amr_types.h"
#include "astar.h"
#include "dwa.h"
#include "icp.h"
#include "ogm.h"

typedef enum {
    AMR_STATE_BOOT = 0,
    AMR_STATE_TO_EXIT,
    AMR_STATE_RETURN,
    AMR_STATE_DONE,
    AMR_STATE_FAULT
} AmrState;

#define AMR_CLEARANCE_SECTORS 24

/* Closest measured return in each direction, with zero for unobserved sectors. */
typedef struct {
    float sectors[AMR_CLEARANCE_SECTORS];
    float front;
    float left;
    float right;
} AmrClearance;

typedef struct {
    AmrPose start;
    AmrPose goal;

    AmrPose pose;      /* corrected pose used for mapping and control */
    AmrPose odom;      /* latest dead-reckoned pose from the platform */
    AmrPose last_odom;

    AmrMap map;
    AmrPath path;
    uint16_t path_idx;

    AmrState state;
    AmrIcpResult icp;
    AmrCmd last_cmd;
    float dbg_front;
    float dbg_left;
    float dbg_right;

    float t;
    float replan_timer;
    float map_timer;
    float icp_timer;
    float exit_time;
    float return_time;
    float stuck_timer;
    float no_path_timer;
    float block_timer;
    int8_t block_dir;
    bool blocking;
    bool turn_latch;
    float escape_heading;
    uint16_t map_updates;
    uint16_t replans;
    uint32_t icp_attempts;
    uint32_t icp_accepted;
    uint32_t icp_rejected;
    float icp_corr_xy_m;
    float icp_corr_th_rad;
    bool exit_reached;
    bool auto_return;
    bool replan_now;
} AmrMission;

void amr_mission_init(AmrMission *mission, const AmrPose *start, const AmrPose *goal);
void amr_mission_set_goal(AmrMission *mission, float x, float y);

/* Feed the latest dead-reckoned pose (world frame, metres and radians). */
void amr_mission_set_odom(AmrMission *mission, const AmrPose *odom);

/* Apply time-aligned scan-to-map ICP refinement to mission->pose. */
bool amr_mission_apply_icp(AmrMission *mission, const AmrScanPoint *scan, int count,
                           const AmrDelta *odom_since_scan, uint32_t scan_age_ms,
                           float sweep_move_m, float sweep_turn_rad);

/* Integrate a scan, localise, plan and produce a velocity command. */
AmrCmd amr_mission_step(AmrMission *mission, const AmrScanPoint *scan, int count, float dt);
void amr_clearance_observe(AmrClearance *clearance, float angle_rad, float range_m);
/* completed_sweep is used for steering only. Mapping integrates each new point once. */
AmrCmd amr_mission_step_with_clearance(AmrMission *mission, const AmrScanPoint *scan, int count,
                                      const AmrClearance *completed_sweep, float dt);

const char *amr_state_name(AmrState state);

#endif
