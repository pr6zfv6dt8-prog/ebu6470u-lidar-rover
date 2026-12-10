/*
 * Interactive 50 Hz streaming simulator linked directly against the real STM32
 * firmware navigation stack (mission.c, astar.c, ogm.c, icp.c, dwa.c).
 *
 * Zero firmware modifications required. Communicates via line-oriented JSON
 * over stdin/stdout so the Python WebSocket server can drive live 50 Hz LiDAR,
 * occupancy-grid growth, A* path planning, and retained-map return runs.
 */

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "amr_board.h"
#include "mission.h"
#include "sim.h"

#define STREAM_RAYS 72

static SimMaze g_maze;
static AmrMission g_mission;
static SimRobot g_robot;
static AmrPose g_odom;
static uint32_t g_seed = 1u;
static uint32_t g_noise_state = 12345u;
static bool g_initialized = false;
static bool g_running = false;
static bool g_lidar_cut;
static bool g_lidar_stop;
static unsigned g_knob_permille = 1000u;
static int g_step_count = 0;
static float g_left_dist = 0.0f;
static float g_right_dist = 0.0f;
static float g_gz_peak = 0.0f;
static int g_collisions = 0;

static float next_noise(void)
{
    g_noise_state = g_noise_state * 1664525u + 1013904223u;
    return ((float)((g_noise_state >> 8) & 0xFFFFu) / 65535.0f - 0.5f);
}

/* Map physical matrix cell (row 0..4 top-to-bottom, col 0..4 left-to-right)
 * to world metres: (4,0)->(0.35,0.35), (0,4)->(3.15,3.15), (0,1)->(1.05,3.15). */
static void rc_to_xy(int row, int col, float *x, float *y)
{
    int cx = col < 0 ? 0 : (col > 4 ? 4 : col);
    int cy = 4 - (row < 0 ? 0 : (row > 4 ? 4 : row));
    sim_cell_center(cx, cy, x, y);
}

static void emit_maze(void)
{
    printf("{\"type\":\"maze\",\"seed\":%u,\"vwalls\":[", (unsigned)g_seed);
    int first = 1;
    for (int x = 0; x <= 5; ++x) {
        for (int y = 0; y < 5; ++y) {
            if (!first) putchar(',');
            first = 0;
            printf("%u", (unsigned)g_maze.vwall[x][y]);
        }
    }
    printf("],\"hwalls\":[");
    first = 1;
    for (int x = 0; x < 5; ++x) {
        for (int y = 0; y <= 5; ++y) {
            if (!first) putchar(',');
            first = 0;
            printf("%u", (unsigned)g_maze.hwall[x][y]);
        }
    }
    printf("],\"segments\":[");
    for (int i = 0; i < g_maze.seg_count; ++i) {
        if (i > 0) putchar(',');
        printf("[%.3f,%.3f,%.3f,%.3f]",
               g_maze.seg_x1[i], g_maze.seg_y1[i],
               g_maze.seg_x2[i], g_maze.seg_y2[i]);
    }
    printf("]}\n");
    fflush(stdout);
}

/* RLE-encoded occupancy grid: 'O'=occupied(>10), 'F'=free(<-15), 'f'=lightly free(<-3), 'U'=unknown */
static void emit_map(void)
{
    printf("{\"type\":\"map\",\"w\":%d,\"h\":%d,\"ox\":%.2f,\"oy\":%.2f,\"res\":%.2f,\"occ\":%u,\"rle\":\"",
           AMR_MAP_W, AMR_MAP_H, AMR_MAP_OX, AMR_MAP_OY, AMR_MAP_RES,
           (unsigned)amr_map_occupied_count(&g_mission.map));

    const int total = AMR_MAP_W * AMR_MAP_H;
    char prev = 0;
    int run = 0;
    for (int i = 0; i < total; ++i) {
        int8_t v = g_mission.map.lo[i];
        char c = (v > AMR_LO_OCCUPIED) ? 'O' : ((v < AMR_LO_FREE) ? 'F' : ((v < -3) ? 'f' : 'U'));
        if (c == prev && run < 900) {
            ++run;
        } else {
            if (run > 0) {
                if (run > 1) printf("%d", run);
                putchar(prev);
            }
            prev = c;
            run = 1;
        }
    }
    if (run > 0) {
        if (run > 1) printf("%d", run);
        putchar(prev);
    }
    printf("\"}\n");
    fflush(stdout);
}

static void emit_frame(const float *rays, int ray_count, float min_wall, AmrCmd cmd)
{
    float gz_dps = g_robot.w * 57.29578f;
    float abs_gz = amr_absf(gz_dps);
    if (abs_gz > g_gz_peak) g_gz_peak = abs_gz;

    printf("{\"type\":\"frame\",\"step\":%d,\"t\":%.2f,\"state\":\"%s\",\"run\":%d,"
           "\"lidar_cut\":%d,\"estop\":%d,"
           "\"pose\":[%.3f,%.3f,%.3f],\"true_pose\":[%.3f,%.3f,%.3f],\"odom\":[%.3f,%.3f,%.3f],"
           "\"goal\":[%.3f,%.3f],\"start\":[%.3f,%.3f],"
           "\"cmd\":[%.3f,%.3f],\"vel\":[%.3f,%.3f],"
           "\"front\":%.3f,\"left\":%.3f,\"right\":%.3f,\"min_wall\":%.3f,"
           "\"gz\":%.1f,\"gpk\":%.1f,\"wd\":[%.3f,%.3f],\"hz\":4850,"
           "\"map_occ\":%u,\"replans\":%u,\"collisions\":%d,\"exit_time_s\":%.2f,\"return_time_s\":%.2f,\"path_idx\":%u,\"path\":[",
           g_step_count, g_mission.t, amr_state_name(g_mission.state), g_running ? 1 : 0,
           g_lidar_cut ? 1 : 0, g_lidar_stop ? 1 : 0,
           g_mission.pose.x, g_mission.pose.y, g_mission.pose.theta,
           g_robot.x, g_robot.y, g_robot.theta,
           g_odom.x, g_odom.y, g_odom.theta,
           g_mission.goal.x, g_mission.goal.y,
           g_mission.start.x, g_mission.start.y,
           cmd.v, cmd.w, g_robot.v, g_robot.w,
           g_mission.dbg_front, g_mission.dbg_left, g_mission.dbg_right, min_wall,
           gz_dps, g_gz_peak, g_left_dist, g_right_dist,
           (unsigned)amr_map_occupied_count(&g_mission.map),
           (unsigned)g_mission.replans, g_collisions,
           g_mission.exit_time, g_mission.return_time,
           (unsigned)g_mission.path_idx);

    for (uint16_t i = 0; i < g_mission.path.count; ++i) {
        if (i > 0) putchar(',');
        printf("[%.3f,%.3f]", g_mission.path.x[i], g_mission.path.y[i]);
    }
    printf("],\"rays\":[");
    for (int i = 0; i < ray_count; ++i) {
        if (i > 0) putchar(',');
        printf("%.3f", rays[i]);
    }
    printf("]}\n");
    fflush(stdout);

    if ((g_step_count % 50) == 0) {
        g_gz_peak = abs_gz;
    }
}

static void sample_rays(AmrScanPoint *scan, float *rays_out)
{
    for (int i = 0; i < STREAM_RAYS; ++i) {
        float a = (float)i * 6.2831853f / (float)STREAM_RAYS;
        float r = sim_ray(&g_maze, g_robot.x, g_robot.y, g_robot.theta + a);
        r += next_noise() * 0.003f;
        if (r < 0.04f) r = 0.04f;
        if (r > 3.95f) r = 3.95f;
        scan[i].angle_rad = a;
        scan[i].range_m = r;
        rays_out[i] = r;
    }
}

static void init_world(uint32_t seed, float sx, float sy, float gx, float gy, float th_deg)
{
    if (seed != g_seed || !g_initialized) {
        g_seed = seed ? seed : 1u;
        sim_maze_random(&g_maze, g_seed);
    }
    /* Ensure outer boundary stays closed inside the 3.50m arena */
    for (int i = 0; i < 5; ++i) {
        g_maze.vwall[0][i] = 1;
        g_maze.vwall[5][i] = 1;
        g_maze.hwall[i][0] = 1;
        g_maze.hwall[i][5] = 1;
    }
    sim_maze_build_segments(&g_maze);

    AmrPose start = { sx, sy, th_deg * 0.017453293f };
    AmrPose goal = { gx, gy, 0.0f };

    amr_mission_init(&g_mission, &start, &goal);
    g_robot = (SimRobot){ start.x, start.y, start.theta, 0.0f, 0.0f };
    g_odom = start;
    g_noise_state = 12345u + g_seed * 97u;
    g_initialized = true;
    g_running = false;
    g_step_count = 0;
    g_left_dist = 0.0f;
    g_right_dist = 0.0f;
    g_gz_peak = 0.0f;
    g_collisions = 0;

    /* Integrate one initial stationary scan so the start pocket lights up immediately */
    AmrScanPoint scan[STREAM_RAYS];
    float rays[STREAM_RAYS];
    sample_rays(scan, rays);
    amr_map_integrate_scan(&g_mission.map, g_mission.pose.x, g_mission.pose.y,
                           g_mission.pose.theta, scan, STREAM_RAYS);
    g_mission.dbg_front = sim_ray(&g_maze, g_robot.x, g_robot.y, g_robot.theta);
    g_mission.dbg_left = sim_ray(&g_maze, g_robot.x, g_robot.y, g_robot.theta + 1.5707963f);
    g_mission.dbg_right = sim_ray(&g_maze, g_robot.x, g_robot.y, g_robot.theta - 1.5707963f);

    emit_maze();
    emit_map();
    emit_frame(rays, STREAM_RAYS, sim_min_range(&g_maze, g_robot.x, g_robot.y), (AmrCmd){0.0f, 0.0f});
}

static void step_once(void)
{
    if (!g_initialized) {
        float sx, sy, gx, gy;
        rc_to_xy(4, 0, &sx, &sy);
        rc_to_xy(0, 4, &gx, &gy);
        init_world(1u, sx, sy, gx, gy, 0.0f);
    }

    const float dt = 0.02f; /* 50 Hz */
    AmrScanPoint scan[STREAM_RAYS];
    float rays[STREAM_RAYS];
    sample_rays(scan, rays);

    AmrCmd cmd = { 0.0f, 0.0f };
    if (g_running) {
        float dv = g_robot.v * 1.008f;
        float dw = g_robot.w * 1.005f + 0.0008f;
        g_odom.x += dv * cosf(g_odom.theta) * dt;
        g_odom.y += dv * sinf(g_odom.theta) * dt;
        g_odom.theta = amr_wrap_pi(g_odom.theta + dw * dt);

        amr_mission_set_odom(&g_mission, &g_odom);
        cmd = amr_mission_step(&g_mission, scan, STREAM_RAYS, dt);
        if (g_knob_permille < 1000u) {
            float half_track = AMR_WHEEL_BASE_M * 0.5f;
            float gain = (float)g_knob_permille / 1000.0f;
            float cap = AMR_MAX_WHEEL_MPS * gain;
            float left = amr_clampf((cmd.v - cmd.w * half_track) * gain, -cap, cap);
            float right = amr_clampf((cmd.v + cmd.w * half_track) * gain, -cap, cap);
            sim_robot_step(&g_robot, (left + right) * 0.5f, (right - left) / AMR_WHEEL_BASE_M, dt);
        } else {
            sim_robot_step(&g_robot, cmd.v, cmd.w, dt);
        }

        float wl = (g_robot.v - g_robot.w * 0.08f) * dt;
        float wr = (g_robot.v + g_robot.w * 0.08f) * dt;
        g_left_dist += wl;
        g_right_dist += wr;
        ++g_step_count;

        float min_w = sim_min_range(&g_maze, g_robot.x, g_robot.y);
        if (min_w < 0.10f) {
            ++g_collisions;
        }
        if (g_mission.state == AMR_STATE_DONE || g_mission.state == AMR_STATE_FAULT) {
            g_running = false;
            g_robot.v = 0.0f;
            g_robot.w = 0.0f;
            cmd = (AmrCmd){ 0.0f, 0.0f };
        }
        emit_frame(rays, STREAM_RAYS, min_w, cmd);
        if ((g_step_count % 4) == 0 || !g_running) {
            emit_map();
        }
    } else {
        float min_w = sim_min_range(&g_maze, g_robot.x, g_robot.y);
        emit_frame(rays, g_lidar_cut ? 0 : STREAM_RAYS, min_w, cmd);
    }
}

int main(void)
{
    char line[512];
    setvbuf(stdout, NULL, _IOLBF, 0);

    float sx, sy, gx, gy;
    rc_to_xy(4, 0, &sx, &sy);
    rc_to_xy(0, 4, &gx, &gy);
    init_world(1u, sx, sy, gx, gy, 0.0f);

    while (fgets(line, sizeof(line), stdin) != NULL) {
        char cmd[32] = {0};
        if (sscanf(line, "%31s", cmd) != 1) continue;

        if (strcmp(cmd, "INIT") == 0) {
            unsigned seed = g_seed;
            float isx = sx, isy = sy, igx = gx, igy = gy, deg = 0.0f;
            if (sscanf(line + 4, "%u %f %f %f %f %f", &seed, &isx, &isy, &igx, &igy, &deg) >= 5) {
                sx = isx; sy = isy; gx = igx; gy = igy;
                init_world((uint32_t)seed, sx, sy, gx, gy, deg);
            }
        } else if (strcmp(cmd, "SEED") == 0) {
            unsigned seed = 1u;
            if (sscanf(line + 4, "%u", &seed) == 1) {
                g_initialized = false;
                init_world((uint32_t)seed, sx, sy, gx, gy, 0.0f);
            }
        } else if (strcmp(cmd, "START") == 0) {
            float nsx, nsy, deg = 0.0f;
            if (sscanf(line + 5, "%f %f %f", &nsx, &nsy, &deg) >= 2) {
                sx = nsx; sy = nsy;
                init_world(g_seed, sx, sy, gx, gy, deg);
                printf("{\"type\":\"ack\",\"msg\":\"BT: START %.2f,%.2f\"}\n", sx, sy);
                fflush(stdout);
            }
        } else if (strcmp(cmd, "GOAL") == 0) {
            /* Retained-map goal update (matches firmware 'E x y' behaviour!) */
            float ngx, ngy;
            if (sscanf(line + 4, "%f %f", &ngx, &ngy) == 2) {
                gx = ngx; gy = ngy;
                g_running = false;
                g_robot.v = 0.0f;
                g_robot.w = 0.0f;
                g_odom = g_mission.pose;
                g_mission.odom = g_mission.pose;
                g_mission.last_odom = g_mission.pose;
                amr_mission_set_goal(&g_mission, gx, gy);
                printf("{\"type\":\"ack\",\"msg\":\"BT: GOAL %.2f,%.2f\"}\n", gx, gy);
                fflush(stdout);
                step_once();
            }
        } else if (strcmp(cmd, "GO") == 0) {
            if (!g_lidar_stop) g_running = true;
            printf("{\"type\":\"ack\",\"msg\":\"%s\"}\n", g_lidar_stop ? "ESTOP: X" : "BT: GO");
            fflush(stdout);
        } else if (strcmp(cmd, "LIDAR_CUT") == 0 || strcmp(cmd, "STOP") == 0) {
            bool cut = strcmp(cmd, "LIDAR_CUT") == 0;
            if (cut) g_lidar_cut = g_lidar_stop = true;
            else if (!g_lidar_cut) g_lidar_stop = false;
            g_running = false;
            g_robot.v = 0.0f;
            g_robot.w = 0.0f;
            printf("{\"type\":\"ack\",\"msg\":\"%s\"}\n", cut ? "BT: LIDAR CUT" :
                   (g_lidar_cut ? "BT: STOP, LIDAR locked" : "BT: STOP"));
            fflush(stdout);
            step_once();
        } else if (strcmp(cmd, "LIDAR_RESTORE") == 0) {
            g_lidar_cut = false;
            printf("{\"type\":\"ack\",\"msg\":\"BT: LIDAR ON\"}\n");
            fflush(stdout);
            step_once();
        } else if (strcmp(cmd, "KNOB") == 0) {
            unsigned permille;
            if (sscanf(line + 4, "%u", &permille) == 1 && permille <= 1000u) {
                g_knob_permille = permille;
            }
        } else if (strcmp(cmd, "TOGGLE_WALL") == 0) {
            char kind[8] = {0};
            int wx = 0, wy = 0;
            if (sscanf(line + 11, "%7s %d %d", kind, &wx, &wy) == 3) {
                if (kind[0] == 'v' && wx >= 1 && wx <= 4 && wy >= 0 && wy <= 4) {
                    g_maze.vwall[wx][wy] ^= 1u;
                } else if (kind[0] == 'h' && wx >= 0 && wx <= 4 && wy >= 1 && wy <= 4) {
                    g_maze.hwall[wx][wy] ^= 1u;
                }
                sim_maze_build_segments(&g_maze);
                emit_maze();
                step_once();
            }
        } else if (strcmp(cmd, "STEP") == 0) {
            int count = 1;
            sscanf(line + 4, "%d", &count);
            if (count < 1) count = 1;
            if (count > 200) count = 200;
            for (int i = 0; i < count; ++i) {
                step_once();
                if (!g_running && i > 0) break;
            }
        } else if (strcmp(cmd, "QUIT") == 0) {
            break;
        }
    }
    return 0;
}
