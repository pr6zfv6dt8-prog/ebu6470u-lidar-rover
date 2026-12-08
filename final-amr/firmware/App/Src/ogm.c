#include "ogm.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAP_N (AMR_MAP_W * AMR_MAP_H)
#define FAR_CM 254
#define OCC_CM 255

static void (*work_service)(bool planning);

void amr_set_work_service(void (*service)(bool planning)) { work_service = service; }

void amr_service_work(bool planning)
{
    if (work_service) work_service(planning);
}

static int idx_of(int cx, int cy)
{
    return cy * AMR_MAP_W + cx;
}

bool amr_map_inside(int cx, int cy)
{
    return cx >= 0 && cx < AMR_MAP_W && cy >= 0 && cy < AMR_MAP_H;
}

bool amr_map_xy_to_cell(float x, float y, int *cx, int *cy)
{
    int ix = (int)floorf((x - AMR_MAP_OX) / AMR_MAP_RES);
    int iy = (int)floorf((y - AMR_MAP_OY) / AMR_MAP_RES);
    if (!amr_map_inside(ix, iy)) {
        return false;
    }
    *cx = ix;
    *cy = iy;
    return true;
}

void amr_map_cell_to_xy(int cx, int cy, float *x, float *y)
{
    *x = AMR_MAP_OX + ((float)cx + 0.5f) * AMR_MAP_RES;
    *y = AMR_MAP_OY + ((float)cy + 0.5f) * AMR_MAP_RES;
}

void amr_map_reset(AmrMap *map)
{
    memset(map->lo, 0, sizeof(map->lo));
    memset(map->dist, FAR_CM, sizeof(map->dist));
    map->revision = 1;
}

static void log_odds_add(int8_t *cell, int delta)
{
    int v = (int)*cell + delta;
    if (v > AMR_LO_MAX) {
        v = AMR_LO_MAX;
    }
    if (v < AMR_LO_MIN) {
        v = AMR_LO_MIN;
    }
    *cell = (int8_t)v;
}

static void mark_free(AmrMap *map, int cx, int cy)
{
    if (amr_map_inside(cx, cy)) {
        log_odds_add(&map->lo[idx_of(cx, cy)], AMR_LO_MISS);
    }
}

static void mark_hit(AmrMap *map, int cx, int cy)
{
    if (amr_map_inside(cx, cy)) {
        log_odds_add(&map->lo[idx_of(cx, cy)], AMR_LO_HIT);
    }
}

void amr_map_integrate_scan(AmrMap *map, float px, float py, float pth,
                            const AmrScanPoint *points, int count)
{
    int sx;
    int sy;

    if (!amr_map_xy_to_cell(px, py, &sx, &sy)) {
        return;
    }

    for (int i = 0; i < count; ++i) {
        amr_service_work(false);
        float range = points[i].range_m;
        if (range < AMR_LIDAR_MIN_M || range > AMR_LIDAR_MAX_M) {
            continue;
        }
        float a = pth + points[i].angle_rad;
        float ca = cosf(a);
        float sa = sinf(a);
        float ex = px + ca * range;
        float ey = py + sa * range;
        int x1 = sx;
        int y1 = sy;
        bool clamped = false;
        if (!amr_map_xy_to_cell(ex, ey, &x1, &y1)) {
            /* Endpoint lies outside the map: keep the last cell that is inside.
             * That cell is not a real return, so it must not be marked as a hit
             * or the map border turns into a phantom wall. */
            int last_x = sx;
            int last_y = sy;
            for (float t = 0.0f; t <= range; t += AMR_MAP_RES) {
                int cx_t;
                int cy_t;
                if (!amr_map_xy_to_cell(px + ca * t, py + sa * t, &cx_t, &cy_t)) {
                    break;
                }
                last_x = cx_t;
                last_y = cy_t;
            }
            x1 = last_x;
            y1 = last_y;
            clamped = true;
        }

        int x = sx;
        int y = sy;
        int dx = abs(x1 - x);
        int dy = -abs(y1 - y);
        int step_x = x < x1 ? 1 : -1;
        int step_y = y < y1 ? 1 : -1;
        int err = dx + dy;

        for (int guard = 0; guard < AMR_MAP_W + AMR_MAP_H; ++guard) {
            if (x == x1 && y == y1) {
                break;
            }
            mark_free(map, x, y);
            int e2 = 2 * err;
            if (e2 >= dy) {
                err += dy;
                x += step_x;
            }
            if (e2 <= dx) {
                err += dx;
                y += step_y;
            }
        }

        if (!clamped && range < AMR_LIDAR_MAX_M - 0.10f) {
            mark_hit(map, x1, y1);
        } else {
            mark_free(map, x1, y1);
        }
    }

    map->revision++;
}

bool amr_map_cell_occupied(const AmrMap *map, int cx, int cy)
{
    return amr_map_inside(cx, cy) && map->lo[idx_of(cx, cy)] > AMR_LO_OCCUPIED;
}

bool amr_map_cell_known_free(const AmrMap *map, int cx, int cy)
{
    return amr_map_inside(cx, cy) && map->lo[idx_of(cx, cy)] < -5;
}

uint8_t amr_map_cell_dist(const AmrMap *map, int cx, int cy)
{
    if (!amr_map_inside(cx, cy)) {
        return OCC_CM;
    }
    return map->dist[idx_of(cx, cy)];
}

uint8_t amr_map_xy_dist(const AmrMap *map, float x, float y)
{
    int cx;
    int cy;
    if (!amr_map_xy_to_cell(x, y, &cx, &cy)) {
        return OCC_CM;
    }
    return map->dist[idx_of(cx, cy)];
}

void amr_map_rebuild_distance(AmrMap *map)
{
    /* Arena spans cells [13..82]; sweeping [7..88] preserves >= 30 cm clearance
     * propagation around outer walls while cutting chamfer work by ~27%. */
    const int lo_b = 7;
    const int hi_b = AMR_MAP_W - 8;
    const int left_a = (int)(-AMR_MAP_OX / AMR_MAP_RES + 0.5f);
    const int bottom_a = (int)(-AMR_MAP_OY / AMR_MAP_RES + 0.5f);
    const int cells_a = (int)(AMR_ARENA_SIZE_M / AMR_MAP_RES + 0.5f);

    for (int y = 0; y < AMR_MAP_H; ++y) {
        bool out_y = (y < bottom_a || y >= bottom_a + cells_a);
        for (int x = 0; x < AMR_MAP_W; ++x) {
            int i = idx_of(x, y);
            bool out_a = (out_y || x < left_a || x >= left_a + cells_a) && (map->lo[i] >= -5);
            map->dist[i] = (out_a || map->lo[i] > AMR_LO_OCCUPIED) ? 0 : FAR_CM;
        }
    }

    for (int y = lo_b; y <= hi_b; ++y) {
        amr_service_work(false);
        for (int x = lo_b; x <= hi_b; ++x) {
            int i = idx_of(x, y);
            int d = map->dist[i];
            if (x > lo_b) {
                int v = (int)map->dist[i - 1] + 5;
                if (v < d) {
                    d = v;
                }
            }
            if (y > lo_b) {
                int v = (int)map->dist[i - AMR_MAP_W] + 5;
                if (v < d) {
                    d = v;
                }
                if (x > lo_b) {
                    v = (int)map->dist[i - AMR_MAP_W - 1] + 7;
                    if (v < d) {
                        d = v;
                    }
                }
                if (x < hi_b) {
                    v = (int)map->dist[i - AMR_MAP_W + 1] + 7;
                    if (v < d) {
                        d = v;
                    }
                }
            }
            map->dist[i] = (uint8_t)(d > FAR_CM ? FAR_CM : d);
        }
    }

    for (int y = hi_b; y >= lo_b; --y) {
        amr_service_work(false);
        for (int x = hi_b; x >= lo_b; --x) {
            int i = idx_of(x, y);
            int d = map->dist[i];
            if (x < hi_b) {
                int v = (int)map->dist[i + 1] + 5;
                if (v < d) {
                    d = v;
                }
            }
            if (y < hi_b) {
                int v = (int)map->dist[i + AMR_MAP_W] + 5;
                if (v < d) {
                    d = v;
                }
                if (x < hi_b) {
                    v = (int)map->dist[i + AMR_MAP_W + 1] + 7;
                    if (v < d) {
                        d = v;
                    }
                }
                if (x > lo_b) {
                    v = (int)map->dist[i + AMR_MAP_W - 1] + 7;
                    if (v < d) {
                        d = v;
                    }
                }
            }
            map->dist[i] = (uint8_t)(d > FAR_CM ? FAR_CM : d);
        }
    }

    for (int i = 0; i < MAP_N; ++i) {
        if (map->lo[i] > AMR_LO_OCCUPIED) {
            map->dist[i] = OCC_CM;
        }
    }
}

bool amr_map_segment_free(const AmrMap *map, float x0, float y0, float x1, float y1)
{
    int cx;
    int cy;
    if (!amr_map_xy_to_cell(x0, y0, &cx, &cy)) {
        return false;
    }
    int i0 = idx_of(cx, cy);
    int d0 = map->dist[i0];
    if (map->lo[i0] >= -5 || d0 == OCC_CM || d0 <= 11) {
        return false;
    }

    /* Monotonic clearance ratchet: permits an off-centre rover (down to
     * RELAXED_CLEAR_CM = 12 cm) to look ahead back to the corridor centreline,
     * while locking to > 26 cm once clearance rises so corner-cutting stays
     * strictly blocked. */
    int req = (d0 >= 27) ? 27 : ((d0 > 14) ? (d0 - 2) : 12);
    float dx = x1 - x0;
    float dy = y1 - y0;
    float len = amr_hypotf(dx, dy);
    int steps = (int)(len / (AMR_MAP_RES * 0.5f)) + 1;

    for (int i = 1; i <= steps; ++i) {
        float t = (float)i / (float)steps;
        if (!amr_map_xy_to_cell(x0 + dx * t, y0 + dy * t, &cx, &cy)) {
            return false;
        }
        int idx = idx_of(cx, cy);
        int d = map->dist[idx];
        if (map->lo[idx] >= -5 || d == OCC_CM || d < req) {
            return false;
        }
        int next_req = (d >= 27) ? 27 : (d - 2);
        if (next_req > req) {
            req = next_req;
        }
    }
    return true;
}

uint16_t amr_map_occupied_count(const AmrMap *map)
{
    uint16_t n = 0;
    for (int i = 0; i < MAP_N; ++i) {
        if (map->lo[i] > AMR_LO_OCCUPIED) {
            ++n;
        }
    }
    return n;
}

static bool cell_frontier(const AmrMap *map, int cx, int cy)
{
    if (!amr_map_cell_known_free(map, cx, cy)) {
        return false;
    }

    /* The map includes padding outside the maze for LiDAR scan matching. */
    /* Arena edges align to map cells. Compare indices in this hot loop. */
    const int left = (int)(-AMR_MAP_OX / AMR_MAP_RES + 0.5f);
    const int bottom = (int)(-AMR_MAP_OY / AMR_MAP_RES + 0.5f);
    const int cells = (int)(AMR_ARENA_SIZE_M / AMR_MAP_RES + 0.5f);
    if (cx < left || cx >= left + cells || cy < bottom || cy >= bottom + cells) {
        return false;
    }

    const int nx[4] = { 1, -1, 0, 0 };
    const int ny[4] = { 0, 0, 1, -1 };
    for (int k = 0; k < 4; ++k) {
        int x = cx + nx[k];
        int y = cy + ny[k];
        if (x < left || x >= left + cells || y < bottom || y >= bottom + cells) {
            continue;
        }
        int8_t v = map->lo[idx_of(x, y)];
        if (v > -6 && v < 8) {
            return true;
        }
    }
    return false;
}

#define FRONTIER_QUEUE 768

static bool frontier_search(const AmrMap *map, float from_x, float from_y,
                            float goal_x, float goal_y, AmrFrontierFilter eligible,
                            AmrFrontierCost path_cost, const void *context,
                            float *out_x, float *out_y)
{
    static uint16_t queue[FRONTIER_QUEUE];
    static uint8_t visited[MAP_N / 8];

    memset(visited, 0, sizeof(visited));

    float best_score = -1.0f;
    bool found = false;

    const int left_b = (int)(-AMR_MAP_OX / AMR_MAP_RES + 0.5f);
    const int bottom_b = (int)(-AMR_MAP_OY / AMR_MAP_RES + 0.5f);
    const int cells_b = (int)(AMR_ARENA_SIZE_M / AMR_MAP_RES + 0.5f);

    for (int sy = bottom_b; sy < bottom_b + cells_b; ++sy) {
        amr_service_work(false);
        for (int sx = left_b; sx < left_b + cells_b; ++sx) {
        int start = sy * AMR_MAP_W + sx;
        if (visited[start >> 3] & (uint8_t)(1u << (start & 7))) {
            continue;
        }
        if (!cell_frontier(map, sx, sy)) {
            continue;
        }

        int head = 0;
        int tail = 0;
        queue[tail++] = (uint16_t)start;
        visited[start >> 3] |= (uint8_t)(1u << (start & 7));

        int count = 0;
        int sum_x = 0;
        int sum_y = 0;

        while (head < tail && tail < FRONTIER_QUEUE) {
            amr_service_work(false);
            int idx = queue[head++];
            int cx = idx % AMR_MAP_W;
            int cy = idx / AMR_MAP_W;
            ++count;
            sum_x += cx;
            sum_y += cy;

            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    int nx = cx + dx;
                    int ny = cy + dy;
                    if ((dx == 0 && dy == 0) || !amr_map_inside(nx, ny)) {
                        continue;
                    }
                    int ni = idx_of(nx, ny);
                    if (visited[ni >> 3] & (uint8_t)(1u << (ni & 7))) {
                        continue;
                    }
                    if (!cell_frontier(map, nx, ny)) {
                        continue;
                    }
                    visited[ni >> 3] |= (uint8_t)(1u << (ni & 7));
                    if (tail < FRONTIER_QUEUE) {
                        queue[tail++] = (uint16_t)ni;
                    }
                }
            }
        }

        if (count < 3) {
            continue;
        }
        float cx_w = AMR_MAP_OX + ((float)sum_x / (float)count + 0.5f) * AMR_MAP_RES;
        float cy_w = AMR_MAP_OY + ((float)sum_y / (float)count + 0.5f) * AMR_MAP_RES;

        /* The centroid of a curved frontier often lands on a wall or on an
         * unseen cell, which no planner can target. Snap it to the member
         * cell that is closest to the centroid. */
        int best_i = -1;
        float best_d = 1.0e9f;
        float best_path = 0.0f;
        for (int k = 0; k < tail; ++k) {
            int idx = queue[k];
            int mx = idx % AMR_MAP_W;
            int my = idx / AMR_MAP_W;
            float px = AMR_MAP_OX + ((float)mx + 0.5f) * AMR_MAP_RES;
            float py = AMR_MAP_OY + ((float)my + 0.5f) * AMR_MAP_RES;
            float pc = 0.0f;
            if (eligible && !eligible(px, py, context)) {
                continue;
            }
            if (path_cost) {
                pc = path_cost(px, py, context);
                if (pc < 0.0f) continue;
            }
            float dx = px - cx_w;
            float dy = py - cy_w;
            float d2 = dx * dx + dy * dy;
            if (d2 < best_d) {
                best_d = d2;
                best_i = idx;
                best_path = pc;
            }
        }
        if (best_i < 0) {
            continue;
        }
        amr_map_cell_to_xy(best_i % AMR_MAP_W, best_i / AMR_MAP_W, &cx_w, &cy_w);

        float d = path_cost ? best_path : amr_hypotf(cx_w - from_x, cy_w - from_y);
        float dg = amr_hypotf(cx_w - goal_x, cy_w - goal_y);
        int eff_count = 3 + (count > 8 ? 8 : count);
        float score = (float)eff_count / (0.5f + d + 1.35f * dg);
        if (score > best_score) {
            best_score = score;
            *out_x = cx_w;
            *out_y = cy_w;
            found = true;
        }
        }
    }
    return found;
}

bool amr_map_frontier_filtered(const AmrMap *map, float from_x, float from_y,
                               float goal_x, float goal_y, AmrFrontierFilter eligible,
                               const void *context, float *out_x, float *out_y)
{
    return frontier_search(map, from_x, from_y, goal_x, goal_y, eligible, NULL, context,
                           out_x, out_y);
}

bool amr_map_frontier_scored(const AmrMap *map, float from_x, float from_y,
                             float goal_x, float goal_y, AmrFrontierCost path_cost,
                             const void *context, float *out_x, float *out_y)
{
    return frontier_search(map, from_x, from_y, goal_x, goal_y, NULL, path_cost, context,
                           out_x, out_y);
}

bool amr_map_frontier(const AmrMap *map, float from_x, float from_y,
                      float goal_x, float goal_y, float *out_x, float *out_y)
{
    return frontier_search(map, from_x, from_y, goal_x, goal_y, NULL, NULL, NULL,
                           out_x, out_y);
}
