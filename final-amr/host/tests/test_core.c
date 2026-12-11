#include <math.h>
#include <stdio.h>
#include <string.h>

#include "astar.h"
#include "amr_board.h"
#include "dwa.h"
#include "icp.h"
#include "mission.h"
#include "ogm.h"

static int failures;
static int work_calls;
static int planning_calls;

static void count_work(bool planning)
{
    ++work_calls;
    if (planning) ++planning_calls;
}

static void check(int cond, const char *what)
{
    printf("%s: %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond) {
        ++failures;
    }
}

static void feed_wall(AmrMap *map, float px, float py, float pth, float wall_x)
{
    AmrScanPoint pts[181];
    int n = 0;
    for (int deg = -90; deg <= 90; deg += 1) {
        float a = (float)deg * 3.14159265f / 180.0f;
        float range = (wall_x - px) / cosf(a);
        if (range > 0.05f && range < 4.0f) {
            pts[n].angle_rad = a;
            pts[n].range_m = range;
            ++n;
        }
    }
    amr_map_integrate_scan(map, px, py, pth, pts, n);
}

static void mark_free_box(AmrMap *map, float x0, float x1, float y0, float y1)
{
    int left, right, bottom, top;
    if (!amr_map_xy_to_cell(x0, y0, &left, &bottom) ||
        !amr_map_xy_to_cell(x1, y1, &right, &top)) {
        return;
    }
    for (int y = bottom; y <= top; ++y) {
        for (int x = left; x <= right; ++x) {
            map->lo[y * AMR_MAP_W + x] = AMR_LO_MIN;
        }
    }
}

static AmrCmd avoid_wall(float heading)
{
    static AmrMission mission;
    AmrPose start = { 1.0f, 1.0f, heading };
    AmrPose goal = { start.x + 0.7f * cosf(heading), start.y + 0.7f * sinf(heading), 0.0f };
    amr_mission_init(&mission, &start, &goal);
    mission.path.count = 1;
    mission.path.x[0] = goal.x;
    mission.path.y[0] = goal.y;
    AmrScanPoint scan[] = {
        { .angle_rad = -0.13f, .range_m = 0.20f },
        { .angle_rad = 0.52f, .range_m = 0.70f },
    };
    return amr_mission_step(&mission, scan, 2, AMR_CTRL_DT);
}

int main(void)
{
    static AmrMap map;
    static AmrPath path;

    amr_map_reset(&map);

    feed_wall(&map, 0.35f, 0.35f, 0.0f, 1.05f);
    amr_map_rebuild_distance(&map);

    check(amr_map_occupied_count(&map) > 5, "wall cells marked occupied");
    check(amr_map_xy_dist(&map, 1.05f, 0.35f) > 200, "occupied cell is lethal");
    check(amr_map_xy_dist(&map, 0.55f, 0.35f) < 60, "distance grows away from wall");

    int ok = amr_plan_path(&map, 0.30f, 0.30f, 1.50f, 3.20f, true, &path);
    check(ok && path.count >= 1, "A* returns a path in unknown space");
    check(ok && fabsf(path.x[path.count - 1] - 1.50f) < 0.001f, "path ends at requested goal");

    AmrPose pose = { 0.30f, 0.30f, 0.0f };
    AmrDwaResult dwa = amr_dwa_compute(&map, &pose, 0.0f, 0.0f, 1.0f, 0.30f);
    check(dwa.valid && dwa.cmd.v > 0.0f, "DWA produces forward motion in free space");

    AmrCmd straight = { AMR_V_MAX, 0.0f };
    AmrCmd compensated = amr_navigation_feedback(straight, 0.50f, AMR_CTRL_DT);
    check(compensated.v == straight.v && compensated.w < 0.0f,
          "measured leftward yaw creates a rightward correction on a straight route");
    AmrCmd turn = { 0.0f, -0.60f };
    compensated = amr_navigation_feedback(turn, -1.0f, AMR_CTRL_DT);
    check(compensated.w > turn.w && compensated.w < 0.0f,
          "yaw feedback reduces a turn that is faster than requested");
    compensated = amr_navigation_feedback((AmrCmd){0.0f, 0.0f}, 1.0f, AMR_CTRL_DT);
    check(compensated.v == 0.0f && compensated.w == 0.0f,
          "yaw feedback preserves a stop even while the wheels are settling");
    compensated = amr_navigation_feedback(straight, 5.0f, 0.50f);
    check(fabsf(compensated.w - AMR_BENCH_TRIM_RATE * straight.v) < 0.001f,
          "a delayed control interval excludes stale yaw-rate feedback");

    float biased_heading = 0.0f;
    float measured_yaw = 0.0f;
    for (int tick = 0; tick < 150; ++tick) {
        AmrCmd requested = { AMR_V_MAX, -AMR_BENCH_HEADING_GAIN * biased_heading };
        AmrCmd corrected = amr_navigation_feedback(requested, measured_yaw, AMR_CTRL_DT);
        measured_yaw = corrected.w + 0.30f;
        biased_heading += measured_yaw * AMR_CTRL_DT;
    }
    check(fabsf(biased_heading) < 0.07f,
          "heading feedback contains a persistent leftward yaw bias in a simple drive model");

    float yaw_trim = 0.0f;
    float strong_heading = 0.0f;
    float strong_yaw = 0.0f;
    for (int tick = 0; tick < 200; ++tick) {
        AmrCmd requested = { AMR_V_MAX, -2.2f * strong_heading };
        AmrCmd corrected = amr_navigation_feedback_step(requested, strong_yaw, 0.010f, &yaw_trim);
        strong_yaw = corrected.w + 0.70f;
        strong_heading += strong_yaw * 0.010f;
    }
    check(fabsf(strong_heading) < 0.03f && (yaw_trim + AMR_BENCH_TRIM_RATE * AMR_V_MAX) < -0.60f,
          "integral yaw trim eliminates strong persistent leftward drift at 10 ms cadence");
    float saved_trim = yaw_trim;
    compensated = amr_navigation_feedback_step((AmrCmd){0.0f, 0.0f}, 1.0f, 0.010f, &yaw_trim);
    check(compensated.v == 0.0f && compensated.w == 0.0f && fabsf(yaw_trim - saved_trim) < 0.0001f,
          "planning pause holds still without erasing learned yaw trim");
    compensated = amr_navigation_feedback_step(straight, 5.0f, 0.50f, &yaw_trim);
    check(fabsf(yaw_trim - saved_trim) < 0.0001f,
          "delayed sample does not corrupt learned yaw trim");

    float trim_fast = 0.0f;
    float trim_slow = 0.0f;
    int sign_fast = 0;
    int sign_slow = 0;
    (void)amr_wheel_pi_duty(0.25f, 0.15f, 0.010f, &trim_fast, &sign_fast);
    (void)amr_wheel_pi_duty(0.25f, 0.15f, 0.010f, &trim_fast, &sign_fast);
    (void)amr_wheel_pi_duty(0.25f, 0.15f, 0.020f, &trim_slow, &sign_slow);
    check(fabsf(trim_fast - trim_slow) < 0.01f && trim_fast > 0.0f,
          "wheel PI integral scales consistently across 10 ms and 20 ms intervals");
    check(amr_wheel_pi_duty(0.0f, 0.15f, 0.010f, &trim_fast, &sign_fast) == 0 && trim_fast == 0.0f,
          "zero wheel target outputs zero duty and resets wheel trim");

    amr_map_reset(&map);
    mark_free_box(&map, 0.20f, 0.68f, 0.20f, 0.49f);
    mark_free_box(&map, 1.00f, 1.38f, 0.20f, 0.49f);
    amr_map_rebuild_distance(&map);
    check(!amr_plan_path(&map, 0.35f, 0.35f, 1.05f, 0.35f, false, &path),
          "known-only route does not cross the unknown gap between observed regions");
    ok = amr_plan_maze_path(&map, 0.35f, 0.35f, 1.05f, 0.35f, &path);
    check(ok && path.count > 1 && path.x[path.count - 1] < 0.7f,
          "maze planner selects a reachable frontier before the unknown gap");
    amr_set_work_service(count_work);
    work_calls = 0;
    ok = amr_plan_maze_path(&map, 0.35f, 0.35f, 1.05f, 0.35f, &path);
    check(ok && work_calls > AMR_MAP_H,
          "frontier search services hardware while exploring the map");
    amr_set_work_service(NULL);

    AmrPose start = { 0.35f, 0.35f, 0.0f };
    AmrPose goal = { 3.15f, 3.15f, 0.0f };
    static AmrMission mission;
    amr_mission_init(&mission, &start, &goal);
    check(mission.state == AMR_STATE_TO_EXIT, "mission starts in TO_EXIT");
    check(strcmp(amr_state_name(mission.state), "TO_EXIT") == 0, "state name matches");

    mark_free_box(&mission.map, 0.20f, 1.38f, 0.20f, 0.49f);
    mission.map_updates = 10;
    mission.goal = (AmrPose){1.05f, 0.35f, 0.0f};
    planning_calls = 0;
    amr_set_work_service(count_work);
    (void)amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    check(planning_calls == 1 && mission.path.count > 0,
          "mission notifies hardware before executing a planning pass");
    amr_set_work_service(NULL);
    amr_mission_init(&mission, &start, &goal);

    AmrCmd avoidance = avoid_wall(0.0f);
    AmrCmd rotated = avoid_wall(1.5707963f);
    check(avoidance.v == 0.0f && avoidance.w > 0.0f,
          "nearby frontal wall permits steering without driving forward");
    check(rotated.v == 0.0f && fabsf(avoidance.w - rotated.w) < 0.001f,
          "rotating the map frame preserves the robot-relative steering command");

    mission.path.count = 1;
    mission.path.x[0] = 1.05f;
    mission.path.y[0] = start.y;
    AmrScanPoint close_returns[] = {
        { .angle_rad = -0.13f, .range_m = 0.12f },
        { .angle_rad = -1.67f, .range_m = 0.18f },
    };
    AmrClearance sweep = {0};
    amr_clearance_observe(&sweep, -1.67f, 1.12f);
    AmrCmd no_gap = amr_mission_step(&mission, close_returns, 1, AMR_CTRL_DT);
    check(no_gap.v == 0.0f && no_gap.w == 0.0f,
          "near a wall the rover holds if all other directions are unobserved");
    AmrCmd known_gap = amr_mission_step_with_clearance(&mission, close_returns, 1, &sweep, AMR_CTRL_DT);
    check(known_gap.v == 0.0f && known_gap.w < 0.0f,
          "a measured opening in the completed sweep can guide a near-wall turn");
    AmrCmd closed_gap = amr_mission_step_with_clearance(&mission, close_returns, 2, &sweep, AMR_CTRL_DT);
    check(closed_gap.v == 0.0f && closed_gap.w == 0.0f,
          "a new nearby return takes priority over the completed sweep");

    mission.path.count = 4;
    mission.path.x[0] = start.x;
    mission.path.y[0] = start.y;
    mission.path.x[1] = 0.49f;
    mission.path.y[1] = start.y;
    mission.path.x[2] = 0.49f;
    mission.path.y[2] = 0.49f;
    mission.path.x[3] = 0.49f;
    mission.path.y[3] = 0.77f;
    AmrCmd turn_approach = amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    check(mission.path_idx == 1 && turn_approach.v > 0.0f && fabsf(turn_approach.w) < 0.001f,
          "path following keeps the next waypoint when the corner shortcut is unexplored");

    mission.pose = (AmrPose){ 1.0f, 1.0f, 0.0f };
    mission.odom = mission.pose;
    mission.last_odom = mission.pose;
    mission.path.count = 1;
    mission.path.x[0] = 1.40f;
    mission.path.y[0] = 1.20f;
    mission.path_idx = 0;
    AmrClearance flank_sweep = {0};
    amr_clearance_observe(&flank_sweep, 0.0f, 1.00f);
    amr_clearance_observe(&flank_sweep, 1.57f, 0.15f);
    amr_clearance_observe(&flank_sweep, -1.57f, 0.54f);
    AmrCmd away_from_wall = amr_mission_step_with_clearance(&mission, NULL, 0, &flank_sweep, AMR_CTRL_DT);
    check(away_from_wall.w < 0.0f && away_from_wall.v <= 0.14f,
          "side scrape guard refuses to turn into a 15 cm left wall when right side is open");

    mission.pose = (AmrPose){ 3.10f, 3.15f, 1.57f };
    mission.odom = mission.pose;
    mission.last_odom = mission.pose;
    mission.state = AMR_STATE_DONE;
    mission.exit_reached = true;
    mission.map.lo[AMR_MAP_W + 1] = AMR_LO_HIT;
    mission.map_updates = 42;
    mission.path.count = 4;
    amr_mission_set_goal(&mission, start.x, start.y);
    check(mission.goal.x == start.x && mission.goal.y == start.y &&
          mission.state == AMR_STATE_TO_EXIT && !mission.exit_reached &&
          mission.path.count == 0 && mission.replan_now,
          "retargeting starts a fresh leg");
    check(mission.pose.x == 3.10f && mission.pose.theta == 1.57f &&
          mission.last_odom.theta == 1.57f && mission.map_updates == 42 &&
          mission.map.lo[AMR_MAP_W + 1] == AMR_LO_HIT,
          "retargeting preserves pose, heading, and occupancy map");

    amr_map_reset(&map);
    for (int i = 0; i < 5; ++i) {
        map.lo[(20 + i) * AMR_MAP_W + 8] = AMR_LO_MIN;
        map.lo[(20 + i) * AMR_MAP_W + 92] = AMR_LO_MIN;
    }
    float frontier_x;
    float frontier_y;
    check(!amr_map_frontier(&map, start.x, start.y, goal.x, goal.y,
                            &frontier_x, &frontier_y),
          "frontiers in map padding are ignored");
    for (int i = 0; i < 3; ++i) {
        map.lo[(20 + i) * AMR_MAP_W + 15] = AMR_LO_MIN;
    }
    ok = amr_map_frontier(&map, start.x, start.y, goal.x, goal.y,
                          &frontier_x, &frontier_y);
    check(ok && frontier_x >= 0.0f && frontier_x < AMR_ARENA_SIZE_M &&
          frontier_y >= 0.0f && frontier_y < AMR_ARENA_SIZE_M,
          "in-maze frontier is selected when padding also has free cells");

    amr_map_reset(&map);
    /* Corridor ahead (x=2.85..3.25, y=0.95..2.55) bounded by walls, with an open frontier
     * ahead at y=0.95 and a wide frontier around the corner at x=1.55, y=2.25..2.55.
     * Path-cost scoring must continue forward to y=0.95 instead of U-turning back. */
    for (int y = 0; y < AMR_MAP_H; ++y) {
        for (int x = 0; x < AMR_MAP_W; ++x) {
            float wx, wy;
            amr_map_cell_to_xy(x, y, &wx, &wy);
            if ((wx >= 2.70f && wx <= 3.40f && wy >= 0.95f && wy <= 2.70f) ||
                (wx >= 1.55f && wx <= 3.40f && wy >= 2.10f && wy <= 2.70f)) {
                map.lo[y * AMR_MAP_W + x] = AMR_LO_MAX;
            }
        }
    }
    mark_free_box(&map, 2.85f, 3.25f, 0.95f, 2.55f);
    mark_free_box(&map, 1.55f, 3.25f, 2.25f, 2.55f);
    amr_map_rebuild_distance(&map);
    ok = amr_plan_maze_path(&map, 3.05f, 1.55f, 2.45f, 1.75f, &path);
    check(ok && path.count > 1 && path.y[path.count - 1] < 1.50f,
          "path-cost frontier scoring continues forward instead of U-turning to a behind-wall frontier");

    amr_mission_init(&mission, &start, &(AmrPose){1.05f, 0.35f, 0.0f});
    mark_free_box(&mission.map, 0.20f, 1.38f, 0.20f, 0.49f);
    mission.map_updates = 10;
    (void)amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    uint16_t replans_before = mission.replans;
    mission.replan_timer = AMR_REPLAN_PERIOD;
    (void)amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    check(mission.replans == replans_before && mission.path.count > 0,
          "clear path reaching the goal skips needless periodic replanning");

    AmrCmd fast_pivot = amr_navigation_feedback_step((AmrCmd){0.0f, 1.5f}, 0.0f, 0.010f, NULL);
    AmrCmd capped_drive = amr_navigation_feedback_step((AmrCmd){AMR_V_MAX, 1.5f}, 0.0f, 0.010f, NULL);
    check(fast_pivot.w > 1.4f && fabsf(capped_drive.w) <= 1.001f,
          "yaw feedback permits fast in-place pivots while capping steering during forward drive");

    mission.pose = (AmrPose){ 1.0f, 1.0f, 0.0f };
    mission.odom = mission.pose;
    mission.last_odom = mission.pose;
    mission.path.count = 1;
    mission.path.x[0] = 1.40f;
    mission.path.y[0] = 1.40f;
    mission.path_idx = 0;
    AmrCmd sharp_turn = amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    check(sharp_turn.v == 0.0f && sharp_turn.w > 0.0f,
          "sharp corner heading error stops forward motion to pivot in place");

    /* Heading-guided frontier scoring: rover in a walled E-W corridor at (1.05, 3.15)
     * facing +x (0 rad) with symmetric open frontiers east (x=1.80) and west (x=0.35)
     * must continue east instead of doing a 180-degree U-turn. */
    amr_map_reset(&map);
    for (int y = 0; y < AMR_MAP_H; ++y) {
        for (int x = 0; x < AMR_MAP_W; ++x) {
            float wx, wy;
            amr_map_cell_to_xy(x, y, &wx, &wy);
            if (wx >= 0.30f && wx <= 1.85f &&
                ((wy >= 2.80f && wy <= 2.90f) || (wy >= 3.40f && wy <= 3.50f))) {
                map.lo[y * AMR_MAP_W + x] = AMR_LO_MAX;
            }
        }
    }
    mark_free_box(&map, 0.35f, 1.80f, 2.91f, 3.39f);
    amr_map_rebuild_distance(&map);
    ok = amr_plan_maze_path_guided(&map, 1.05f, 3.15f, 0.0f, 1.05f, 1.75f,
                                   false, 0.0f, 0.0f, &path);
    check(ok && path.count > 1 && path.x[path.count - 1] > 1.20f,
          "heading-guided frontier continues forward instead of U-turning at startup");

    /* Near-wall escape with measured opening must output non-deadband turn rate. */
    mission.pose = (AmrPose){ 1.19f, 1.54f, -0.48f };
    mission.odom = mission.pose;
    mission.last_odom = mission.pose;
    mission.path.count = 1;
    mission.path.x[0] = 1.35f;
    mission.path.y[0] = 1.48f;
    mission.path_idx = 0;
    AmrClearance wall_sweep = {0};
    amr_clearance_observe(&wall_sweep, 0.0f, 0.25f);
    amr_clearance_observe(&wall_sweep, -0.04f, 0.43f);
    amr_clearance_observe(&wall_sweep, -1.57f, 0.43f);
    AmrCmd wall_turn = amr_mission_step_with_clearance(&mission, NULL, 0, &wall_sweep, AMR_CTRL_DT);
    check(wall_turn.v == 0.0f && fabsf(wall_turn.w) >= 0.64f,
          "near-wall escape enforces non-deadband rotation instead of stalling");

    /* A relaxed-mode path passing 13 cm from an occupied wall must NOT trigger
     * a reactive replan loop (reproduces the real-rover hz=1 deadlock fix). */
    amr_mission_init(&mission, &(AmrPose){1.34f, 0.67f, 0.0f}, &(AmrPose){2.45f, 1.75f, 0.0f});
    mark_free_box(&mission.map, 1.10f, 1.90f, 0.50f, 0.85f);
    {
        int wx, wy;
        if (amr_map_xy_to_cell(1.50f, 0.80f, &wx, &wy)) {
            mission.map.lo[wy * AMR_MAP_W + wx] = AMR_LO_MAX;
        }
    }
    amr_map_rebuild_distance(&mission.map);
    mission.map_updates = 20;
    mission.path.count = 3;
    mission.path.x[0] = 1.34f; mission.path.y[0] = 0.67f;
    mission.path.x[1] = 1.50f; mission.path.y[1] = 0.67f; /* 13 cm from wall at y=0.80 */
    mission.path.x[2] = 1.85f; mission.path.y[2] = 0.67f;
    mission.path_idx = 0;
    mission.replan_now = false;
    mission.replan_timer = 1.30f;
    mission.map_timer = 0.10f;
    uint16_t repl_before_relaxed = mission.replans;
    AmrCmd relaxed_cmd = amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    check(mission.replans == repl_before_relaxed && relaxed_cmd.v > 0.0f,
          "relaxed-clearance path does not trigger reactive replan deadlock");

    /* Reverse Flood-Fill frontier scoring: rover at (1.05, 1.05) with goal at (1.05, 2.45).
     * A long mapped horizontal wall at y=1.75 seals off the north frontier at (1.05, 1.55),
     * leaving an opening around the east end (x > 2.40). Flood-Fill must route east instead
     * of diving straight north into the walled-off false-close frontier. */
    amr_map_reset(&map);
    for (int y = 0; y < AMR_MAP_H; ++y) {
        for (int x = 0; x < AMR_MAP_W; ++x) {
            float wx, wy;
            amr_map_cell_to_xy(x, y, &wx, &wy);
            /* Horizontal wall across x=0.65..2.20 at y=1.75, vertical west wall x=0.65..0.75,
             * south wall y=0.65..0.75, and divider wall x=1.36..2.20 at y=1.31..1.40 so the
             * ONLY two disconnected frontiers are north (x=1.05, y=1.50 behind the y=1.75 wall)
             * and east (x=2.10, y=1.05 going around the wall). */
            if ((wx >= 0.65f && wx <= 2.20f && wy >= 1.70f && wy <= 1.80f) ||
                (wx >= 0.65f && wx <= 0.75f && wy >= 0.65f && wy <= 2.80f) ||
                (wx >= 0.65f && wx <= 2.20f && wy >= 0.65f && wy <= 0.75f) ||
                (wx >= 1.36f && wx <= 2.20f && wy >= 1.31f && wy <= 1.40f) ||
                (wx >= 1.36f && wx <= 1.46f && wy >= 1.31f && wy <= 1.75f)) {
                map.lo[y * AMR_MAP_W + x] = AMR_LO_MAX;
            }
        }
    }
    mark_free_box(&map, 0.76f, 1.35f, 0.76f, 1.50f);
    mark_free_box(&map, 0.76f, 2.08f, 0.76f, 1.30f);
    amr_map_rebuild_distance(&map);
    ok = amr_plan_maze_path(&map, 1.05f, 1.05f, 1.05f, 2.45f, &path);
    check(ok && path.count > 1 && path.x[path.count - 1] > 1.60f,
          "reverse flood-fill avoids walled-off false-close frontier and routes around wall");

    /* Safe path[0] skip after replan: when direct segment to path[1] is clear,
     * mission starts at path_idx=1 so it never spins to chase its own cell centre. */
    amr_mission_init(&mission, &(AmrPose){1.05f, 1.05f, 0.0f}, &(AmrPose){2.05f, 1.05f, 0.0f});
    mark_free_box(&mission.map, 0.60f, 2.40f, 0.60f, 1.50f);
    mission.map_updates = 15;
    (void)amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    check(mission.path.count > 1 && mission.path_idx == 1,
          "replan skips path[0] when segment to path[1] is clear");

    /* Turning defers periodic replan on a clear path, while replan_now still fires. */
    amr_mission_init(&mission, &(AmrPose){1.05f, 1.05f, 0.0f}, &(AmrPose){2.45f, 2.45f, 0.0f});
    mark_free_box(&mission.map, 0.60f, 2.10f, 0.60f, 1.50f);
    mission.map_updates = 15;
    mission.path.count = 4;
    mission.path.x[0] = 1.05f; mission.path.y[0] = 1.05f;
    mission.path.x[1] = 1.35f; mission.path.y[1] = 1.05f;
    mission.path.x[2] = 1.65f; mission.path.y[2] = 1.05f;
    mission.path.x[3] = 2.00f; mission.path.y[3] = 1.05f;
    mission.path_idx = 1;
    mission.replan_now = false;
    mission.last_cmd = (AmrCmd){ 0.25f, 1.0f };
    mission.replan_timer = 3.5f;
    uint16_t repl_turn_before = mission.replans;
    (void)amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    int deferred_while_turning = (mission.replans == repl_turn_before);
    mission.replan_now = true;
    (void)amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    check(deferred_while_turning && mission.replans == repl_turn_before + 1,
          "turning defers periodic replan while replan_now still triggers immediately");

    /* Native firmware round-trip: fresh mission transitions TO_EXIT -> RETURN -> DONE
     * without clearing the map; retargeting after arrival runs single-leg only. */
    amr_mission_init(&mission, &(AmrPose){1.05f, 3.15f, 0.0f}, &(AmrPose){2.45f, 1.75f, 0.0f});
    mission.map.lo[20 * AMR_MAP_W + 20] = AMR_LO_MAX;
    mission.pose = (AmrPose){2.45f, 1.75f, 0.0f};
    mission.odom = mission.pose;
    mission.last_odom = mission.pose;
    (void)amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    int entered_return = (mission.state == AMR_STATE_RETURN && mission.exit_reached &&
                          mission.replan_now && mission.map.lo[20 * AMR_MAP_W + 20] == AMR_LO_MAX);
    mission.pose = (AmrPose){1.05f, 3.15f, 3.14f};
    mission.odom = mission.pose;
    mission.last_odom = mission.pose;
    (void)amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    int finished_return = (mission.state == AMR_STATE_DONE);
    amr_mission_set_goal(&mission, 2.45f, 1.75f);
    mission.pose = (AmrPose){2.45f, 1.75f, 0.0f};
    mission.odom = mission.pose;
    mission.last_odom = mission.pose;
    (void)amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    check(entered_return && finished_return && mission.state == AMR_STATE_DONE,
          "native round-trip transitions TO_EXIT->RETURN->DONE and manual retarget ends on DONE");

    /* Monotonic clearance ratchet: off-centre recovery (20 cm -> 30 cm) passes,
     * while corner-cutting (30 cm -> 20 cm) stays strictly blocked. */
    amr_map_reset(&map);
    mark_free_box(&map, 0.30f, 2.20f, 0.70f, 1.40f);
    for (int x = 0; x < AMR_MAP_W; ++x) {
        float wx, wy;
        amr_map_cell_to_xy(x, 0, &wx, &wy);
        if (wx >= 0.30f && wx <= 2.20f) {
            int cx_w, cy_w;
            if (amr_map_xy_to_cell(wx, 0.70f, &cx_w, &cy_w)) {
                map.lo[cy_w * AMR_MAP_W + cx_w] = AMR_LO_MAX;
            }
            if (amr_map_xy_to_cell(wx, 1.40f, &cx_w, &cy_w)) {
                map.lo[cy_w * AMR_MAP_W + cx_w] = AMR_LO_MAX;
            }
        }
    }
    amr_map_rebuild_distance(&map);
    int recover_ok = amr_map_segment_free(&map, 0.80f, 0.90f, 1.30f, 1.05f);
    int cut_blocked = !amr_map_segment_free(&map, 0.80f, 1.05f, 1.30f, 0.90f);
    check(recover_ok && cut_blocked,
          "monotonic clearance ratchet allows off-centre recovery while blocking corner cuts");

    /* Turning defers non-emergency reactive_replan at 1.6 s while clear. */
    amr_mission_init(&mission, &(AmrPose){1.05f, 1.05f, 0.0f}, &(AmrPose){2.45f, 2.45f, 0.0f});
    mark_free_box(&mission.map, 0.60f, 2.20f, 0.60f, 1.50f);
    mission.map_updates = 20;
    mission.path.count = 4;
    mission.path.x[0] = 1.05f; mission.path.y[0] = 1.05f;
    mission.path.x[1] = 1.35f; mission.path.y[1] = 1.05f;
    mission.path.x[2] = 1.65f; mission.path.y[2] = 1.05f;
    mission.path.x[3] = 1.80f; mission.path.y[3] = 1.05f; /* fully explored endpoint, > 0.30m away */
    mission.path_idx = 1;
    mission.replan_now = false;
    mission.last_cmd = (AmrCmd){ 0.25f, 1.0f };
    mission.replan_timer = 1.60f;
    mission.map_timer = 0.10f;
    uint16_t repl_react_before = mission.replans;
    (void)amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    check(mission.replans == repl_react_before,
          "turning defers non-emergency reactive replan on a clear path");

    /* Side corridor opening while cruising straight triggers prompt replan so
     * we turn into goal-ward doorways instead of overshooting into dead ends. */
    amr_mission_init(&mission, &(AmrPose){2.35f, 3.15f, 0.0f}, &(AmrPose){2.45f, 1.75f, 0.0f});
    mark_free_box(&mission.map, 1.40f, 3.00f, 2.85f, 3.45f);
    mission.map_updates = 20;
    mission.path.count = 4;
    mission.path.x[0] = 2.35f; mission.path.y[0] = 3.15f;
    mission.path.x[1] = 2.55f; mission.path.y[1] = 3.15f;
    mission.path.x[2] = 2.75f; mission.path.y[2] = 3.15f;
    mission.path.x[3] = 2.95f; mission.path.y[3] = 3.15f;
    mission.path_idx = 1;
    mission.replan_now = false;
    mission.last_cmd = (AmrCmd){ 0.35f, 0.0f };
    mission.replan_timer = 1.30f;
    mission.map_timer = 0.10f;
    AmrClearance side_open_sweep;
    memset(&side_open_sweep, 0, sizeof(side_open_sweep));
    side_open_sweep.front = 1.00f;
    side_open_sweep.left = 0.30f;
    side_open_sweep.right = 0.90f;
    uint16_t repl_side_before = mission.replans;
    (void)amr_mission_step_with_clearance(&mission, NULL, 0, &side_open_sweep, AMR_CTRL_DT);
    check(mission.replans == repl_side_before + 1,
          "side opening triggers prompt replan while cruising straight");

    /* 90-degree goal-ward doorway beats straight-ahead dead-end frontier even
     * when previous-frontier hysteresis favours continuing straight. */
    amr_map_reset(&map);
    mark_free_box(&map, 1.40f, 3.05f, 2.85f, 3.45f);
    mark_free_box(&map, 2.15f, 2.75f, 2.25f, 3.45f);
    amr_map_rebuild_distance(&map);
    AmrPath door_path;
    int door_ok = amr_plan_maze_path_guided(&map, 2.45f, 3.15f, 0.0f,
                                            2.45f, 1.75f, true, 3.05f, 3.15f, &door_path);
    check(door_ok && door_path.count > 1 && door_path.y[door_path.count - 1] < 2.95f,
          "90-degree goal-ward doorway beats straight pocket despite previous hysteresis");

    /* Long-route odometry drift arrival: rover inside goal cell at 0.25 m from
     * nominal centre whose mapped centre is now wall-occluded (dist <= 16 cm)
     * triggers arrival cleanly instead of leaving the cell to explore. */
    amr_mission_init(&mission, &(AmrPose){3.15f, 3.15f, -1.57f}, &(AmrPose){0.35f, 0.35f, 0.0f});
    mission.map_updates = 20;
    {
        int gx_c, gy_c;
        if (amr_map_xy_to_cell(0.35f, 0.35f, &gx_c, &gy_c)) {
            mission.map.lo[gy_c * AMR_MAP_W + gx_c] = AMR_LO_MAX;
        }
        amr_map_rebuild_distance(&mission.map);
    }
    mission.pose = (AmrPose){0.45f, 0.57f, -2.40f}; /* 0.242 m from (0.35, 0.35) */
    mission.odom = mission.pose;
    mission.last_odom = mission.pose;
    (void)amr_mission_step(&mission, NULL, 0, AMR_CTRL_DT);
    check(mission.state == AMR_STATE_RETURN && mission.exit_reached,
          "wall-occluded goal centre accepts arrival inside target cell under odometry drift");

    /* Perimeter corridor with unmapped outer West wall (x=0.00) and mapped right
     * inner wall (x=0.70): outer-boundary distance seeding must keep the planned
     * path centred near x=0.35 instead of bending left into the unmapped wall. */
    amr_map_reset(&map);
    mark_free_box(&map, 0.02f, 0.66f, 0.80f, 2.60f);
    for (int y = 0; y < AMR_MAP_H; ++y) {
        float wx, wy;
        amr_map_cell_to_xy(0, y, &wx, &wy);
        if (wy >= 0.80f && wy <= 2.60f) {
            int cx_w, cy_w;
            if (amr_map_xy_to_cell(0.70f, wy, &cx_w, &cy_w)) {
                map.lo[cy_w * AMR_MAP_W + cx_w] = AMR_LO_MAX;
            }
        }
    }
    amr_map_rebuild_distance(&map);
    AmrPath perim_path;
    int perim_ok = amr_plan_maze_path(&map, 0.35f, 1.05f, 1.75f, 2.45f, &perim_path);
    int stayed_centred = perim_ok && perim_path.count >= 4;
    for (uint16_t i = 0; stayed_centred && i < perim_path.count; ++i) {
        if (perim_path.x[i] < 0.28f) {
            stayed_centred = 0;
        }
    }
    check(stayed_centred,
          "unmapped outer arena boundary keeps perimeter path centred instead of bending into wall");

    /* Small 5 cm wall-noise bump along one side of a straight corridor must not
     * induce a 1-cell sideways zig-zag detent in A*. */
    amr_map_reset(&map);
    mark_free_box(&map, 0.05f, 0.65f, 0.80f, 2.50f);
    for (int y = 0; y < AMR_MAP_H; ++y) {
        float wx, wy;
        amr_map_cell_to_xy(0, y, &wx, &wy);
        if (wy >= 0.80f && wy <= 2.50f) {
            int cx_w, cy_w;
            if (amr_map_xy_to_cell(0.02f, wy, &cx_w, &cy_w)) {
                map.lo[cy_w * AMR_MAP_W + cx_w] = AMR_LO_MAX;
            }
            if (amr_map_xy_to_cell(0.68f, wy, &cx_w, &cy_w)) {
                map.lo[cy_w * AMR_MAP_W + cx_w] = AMR_LO_MAX;
            }
        }
    }
    /* One 10 cm noisy wall ripple protruding inward on the right at y=1.80 */
    {
        int cx_w, cy_w;
        if (amr_map_xy_to_cell(0.55f, 1.80f, &cx_w, &cy_w)) {
            map.lo[cy_w * AMR_MAP_W + cx_w] = AMR_LO_MAX;
        }
    }
    amr_map_rebuild_distance(&map);
    AmrPath straight_path;
    int straight_ok = amr_plan_path(&map, 0.35f, 1.33f, 0.35f, 2.17f, false, &straight_path);
    int no_zigzag = straight_ok && straight_path.count >= 4;
    for (uint16_t i = 0; no_zigzag && i < straight_path.count; ++i) {
        if (fabsf(straight_path.x[i] - 0.35f) > 0.05f) {
            no_zigzag = 0;
        }
    }
    check(no_zigzag,
          "small single-side wall ripple does not cause 1-cell sideways A* zig-zag");

    /* A single unseen 5 cm pixel gap between adjacent LiDAR rays down the centre
     * of an open corridor must be bridged instead of forcing a sideways detour. */
    {
        int gx_gap, gy_gap;
        if (amr_map_xy_to_cell(0.35f, 1.89f, &gx_gap, &gy_gap)) {
            map.lo[gy_gap * AMR_MAP_W + gx_gap] = 0; /* unseen ray gap */
        }
        amr_map_rebuild_distance(&map);
        AmrPath gap_path;
        int gap_ok = amr_plan_path(&map, 0.35f, 1.33f, 0.35f, 2.17f, false, &gap_path);
        int gap_straight = gap_ok && gap_path.count >= 4;
        for (uint16_t i = 0; gap_straight && i < gap_path.count; ++i) {
            if (fabsf(gap_path.x[i] - 0.35f) > 0.05f) {
                gap_straight = 0;
            }
        }
        check(gap_straight,
              "single unseen LiDAR ray-gap pixel on corridor centre does not cause sideways detour");
    }

    /* Drift-tolerant goal snap: when cumulative drift puts a dividing wall at
     * y=2.55 (10 cm from nominal goal (1.75, 2.45), so gd <= 12 cm), planning
     * from inside the open doorway at (1.75, 1.95) must route directly to the
     * clear interior of the target cell instead of leaving to explore. */
    amr_map_reset(&map);
    mark_free_box(&map, 1.45f, 2.05f, 1.80f, 2.50f);
    for (int x = 0; x < AMR_MAP_W; ++x) {
        float wx, wy;
        amr_map_cell_to_xy(x, 0, &wx, &wy);
        if (wx >= 1.40f && wx <= 2.10f) {
            int cx_w, cy_w;
            if (amr_map_xy_to_cell(wx, 2.55f, &cx_w, &cy_w)) {
                map.lo[cy_w * AMR_MAP_W + cx_w] = AMR_LO_MAX;
            }
        }
    }
    amr_map_rebuild_distance(&map);
    AmrPath drift_goal_path;
    int drift_ok = amr_plan_maze_path(&map, 1.75f, 1.95f, 1.75f, 2.45f, &drift_goal_path);
    float d_end = drift_ok
                      ? amr_hypotf(drift_goal_path.x[drift_goal_path.count - 1] - 1.75f,
                                   drift_goal_path.y[drift_goal_path.count - 1] - 2.45f)
                      : 9.9f;
    check(drift_ok && d_end < 0.25f,
          "drifted goal near wall (gd<=12cm) snaps directly to clear interior of target cell");

    /* ---------------- Hardened Scan-to-Map ICP Tests ---------------- */
    {
        static AmrMap icp_map;
        AmrScanPoint icp_scan[72];
        int icp_n = 0;
        AmrPose true_pose = { 0.35f, 0.35f, 0.20f };

        /* Build a corner-room map aligned to 5 cm cell centres (x=0.025, x=0.725, y=0.025, y=0.725 with doorway) */
        amr_map_reset(&icp_map);
        for (int k = 0; k < 72; ++k) {
            float a = (float)k * 6.2831853f / 72.0f;
            float ga = true_pose.theta + a;
            float ca = cosf(ga);
            float sa = sinf(ga);
            float best = 4.0f;
            /* West wall x=0.025, East wall x=0.725 (only y<0.38), South wall y=0.025, North wall y=0.725 */
            if (ca < -1e-4f) { float t = (0.025f - true_pose.x) / ca; if (t > 0.05f && t < best) best = t; }
            if (ca > 1e-4f)  { float t = (0.725f - true_pose.x) / ca; float wy = true_pose.y + t * sa; if (t > 0.05f && wy < 0.38f && t < best) best = t; }
            if (sa < -1e-4f) { float t = (0.025f - true_pose.y) / sa; if (t > 0.05f && t < best) best = t; }
            if (sa > 1e-4f)  { float t = (0.725f - true_pose.y) / sa; if (t > 0.05f && t < best) best = t; }
            if (best < 3.5f) {
                icp_scan[icp_n].angle_rad = a;
                icp_scan[icp_n].range_m = best;
                ++icp_n;
            }
        }
        amr_map_integrate_scan(&icp_map, true_pose.x, true_pose.y, true_pose.theta, icp_scan, icp_n);

        /* 1) Position + heading error should BOTH shrink on a valid corner-maze match. */
        AmrPose est = { true_pose.x + 0.05f, true_pose.y - 0.04f, true_pose.theta + 0.06f };
        AmrIcpResult res;
        float err_xy0 = amr_hypotf(est.x - true_pose.x, est.y - true_pose.y);
        float err_th0 = fabsf(amr_wrap_pi(est.theta - true_pose.theta));
        bool icp_ok = amr_icp_update(&icp_map, icp_scan, icp_n, &est, &res);
        float err_xy1 = amr_hypotf(est.x - true_pose.x, est.y - true_pose.y);
        float err_th1 = fabsf(amr_wrap_pi(est.theta - true_pose.theta));
        check(icp_ok && res.valid && res.reject_reason == AMR_ICP_OK &&
              err_xy1 < err_xy0 && err_th1 < err_th0,
              "ICP corrects both XY position and heading error on 2D corner geometry");

        /* 2) Multi-step convergence pulls residual pose error well below 1.5 cm and 0.015 rad. */
        for (int step = 0; step < 8; ++step) {
            (void)amr_icp_update(&icp_map, icp_scan, icp_n, &est, &res);
        }
        check(amr_hypotf(est.x - true_pose.x, est.y - true_pose.y) < 0.015f &&
              fabsf(amr_wrap_pi(est.theta - true_pose.theta)) < 0.015f,
              "Repeated ICP converges within <1.5 cm and <0.015 rad");

        /* 3) Abnormal jump rejection leaves pose untouched. */
        AmrPose jumped = { true_pose.x + 0.22f, true_pose.y - 0.18f, true_pose.theta };
        AmrPose saved = jumped;
        bool jump_ok = amr_icp_update(&icp_map, icp_scan, icp_n, &jumped, &res);
        check(!jump_ok && !res.valid && jumped.x == saved.x && jumped.y == saved.y && jumped.theta == saved.theta,
              "ICP rejects large out-of-gate jump and leaves pose unchanged");

        /* 4) 1D degenerate single straight wall rejection. */
        static AmrMap wall_map;
        amr_map_reset(&wall_map);
        feed_wall(&wall_map, 0.35f, 1.50f, 0.0f, 1.05f);
        AmrScanPoint wall_scan[36];
        int wn = 0;
        for (int deg = -60; deg <= 60; deg += 4) {
            float a = (float)deg * 3.14159265f / 180.0f;
            float r = (1.05f - 0.35f) / cosf(a);
            if (r > 0.10f && r < 2.2f) {
                wall_scan[wn].angle_rad = a;
                wall_scan[wn].range_m = r;
                ++wn;
            }
        }
        AmrPose wall_pose = { 0.37f, 1.52f, 0.02f };
        bool deg_ok = amr_icp_update(&wall_map, wall_scan, wn, &wall_pose, &res);
        check(!deg_ok && res.reject_reason == AMR_ICP_REJ_DEGENERATE &&
              wall_pose.x == 0.37f && wall_pose.y == 1.52f,
              "ICP rejects 1D straight-wall degenerate geometry (prevents corridor slide)");

        /* 5) Mission-level gates: stale scan, high sweep motion, sparse map, and time-aligned offset. */
        static AmrMission icp_m;
        amr_mission_init(&icp_m, &true_pose, &goal);
        check(!amr_mission_apply_icp(&icp_m, icp_scan, icp_n, NULL, 0u, 0.0f, 0.0f) &&
              icp_m.icp.reject_reason == AMR_ICP_REJ_MAP_SPARSE,
              "Mission ICP rejects sparse map (<50 occupied cells)");

        icp_m.map = icp_map;
        check(!amr_mission_apply_icp(&icp_m, icp_scan, icp_n, NULL, 300u, 0.0f, 0.0f) &&
              icp_m.icp.reject_reason == AMR_ICP_REJ_STALE,
              "Mission ICP rejects stale scan (>250 ms)");
        check(!amr_mission_apply_icp(&icp_m, icp_scan, icp_n, NULL, 20u, 0.0f, 0.25f) &&
              icp_m.icp.reject_reason == AMR_ICP_REJ_MOTION,
              "Mission ICP rejects sweep with excessive angular motion");

        /* Time-aligned correction: robot moved +0.08 m in X after scan capture, and scan was shifted +0.04 m. */
        icp_m.pose = (AmrPose){ true_pose.x + 0.08f + 0.04f, true_pose.y - 0.03f, true_pose.theta + 0.04f };
        AmrDelta odom_after = { 0.08f, 0.0f, 0.0f };
        bool aligned_ok = amr_mission_apply_icp(&icp_m, icp_scan, icp_n, &odom_after, 40u, 0.02f, 0.01f);
        check(aligned_ok && icp_m.icp_accepted == 1u &&
              fabsf(icp_m.pose.x - (true_pose.x + 0.08f)) < 0.04f &&
              fabsf(icp_m.pose.theta - true_pose.theta) < 0.04f,
              "Mission ICP aligns scan pose back in time and preserves post-scan motion");
    }

    printf("%s (%d failure(s))\n", failures ? "FAILED" : "ALL PASS", failures);
    return failures ? 1 : 0;
}
