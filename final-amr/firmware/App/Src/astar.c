#include "astar.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

int amr_plan_diag = 0;

/*
 * Global planning runs on a 14 cm navigation grid derived from the 5 cm
 * occupancy map. 14 cm is 0.70/5, so on the 5 x 5 competition arena the cell
 * centres fall exactly on corridor centrelines: free cells form a one-cell
 * wide graph that mirrors the maze instead of skimming the walls. A coarse
 * cell is traversable only when the clearance transform says the base fits.
 */
#define NAV_RES 0.14f
#define NAV_W 25
#define NAV_H 25
#define NAV_OX 0.0f
#define NAV_OY 0.0f
#define NAV_N (NAV_W * NAV_H)
#define HEAP_MAX (NAV_N * 4)
#define INF_G 0xFFFFu
#define MIN_CLEAR_CM 16
#define RELAXED_CLEAR_CM 12
#define CENTER_CLEAR_CM 30
#define UNKNOWN_COST 30

static uint16_t g_score[NAV_N];
static uint16_t geo_g[NAV_N];
static uint16_t goal_flood[NAV_N];
static uint16_t parent[NAV_N];
static uint16_t heap[HEAP_MAX];
static uint8_t first_dir[NAV_N];
static uint8_t closed[(NAV_N + 7) / 8];
static bool relaxed_mode;

static void map_cell_of(float x, float y, int *mx, int *my)
{
    *mx = (int)floorf((x - AMR_MAP_OX) / AMR_MAP_RES);
    *my = (int)floorf((y - AMR_MAP_OY) / AMR_MAP_RES);
}

static void nav_center(int nx, int ny, float *x, float *y)
{
    *x = NAV_OX + ((float)nx + 0.5f) * NAV_RES;
    *y = NAV_OY + ((float)ny + 0.5f) * NAV_RES;
}

static int nav_index(float x, float y)
{
    int nx = (int)floorf((x - NAV_OX) / NAV_RES);
    int ny = (int)floorf((y - NAV_OY) / NAV_RES);
    if (nx < 0 || nx >= NAV_W || ny < 0 || ny >= NAV_H) return -1;
    return ny * NAV_W + nx;
}

/* True when the map cell under this navigation cell is known free, or is a
 * single-pixel ray-spacing gap bridged by >= 2 orthogonal known-free 5 cm cells. */
static bool nav_cell_free(const AmrMap *map, int fx, int fy)
{
    int lo = map->lo[fy * AMR_MAP_W + fx];
    if (lo <= -6) {
        return true;
    }
    if (lo > AMR_LO_OCCUPIED) {
        return false;
    }
    /* Only bridge a 1-pixel ray-spacing gap strictly sandwiched between two
     * opposite known-free cells (L+R or U+D), never around an L-shaped corner. */
    bool lr = (fx > 0 && map->lo[fy * AMR_MAP_W + (fx - 1)] < -5) &&
              (fx + 1 < AMR_MAP_W && map->lo[fy * AMR_MAP_W + (fx + 1)] < -5);
    bool ud = (fy > 0 && map->lo[(fy - 1) * AMR_MAP_W + fx] < -5) &&
              (fy + 1 < AMR_MAP_H && map->lo[(fy + 1) * AMR_MAP_W + fx] < -5);
    return lr || ud;
}

/* True when the map cell under this navigation cell has never been seen. */
static bool nav_unknown(const AmrMap *map, int nx, int ny)
{
    int fx;
    int fy;
    float cx;
    float cy;

    nav_center(nx, ny, &cx, &cy);
    map_cell_of(cx, cy, &fx, &fy);
    if (!amr_map_inside(fx, fy)) {
        return false;
    }
    return !nav_cell_free(map, fx, fy);
}

static int nav_clearance_penalty(const AmrMap *map, int nx, int ny)
{
    int fx;
    int fy;
    float cx;
    float cy;
    int clr;

    nav_center(nx, ny, &cx, &cy);
    map_cell_of(cx, cy, &fx, &fy);
    if (!amr_map_inside(fx, fy)) {
        return 0;
    }
    clr = map->dist[fy * AMR_MAP_W + fx];
    /* Gentle 1x slope above RELAXED_CLEAR_CM prevents 1-cell sideways zig-zags
     * around 5 cm wall-noise ripples while still strongly blocking corner cuts. */
    return (clr < CENTER_CLEAR_CM) ? (CENTER_CLEAR_CM - clr) : 0;
}

static bool coarse_cell(const AmrMap *map, int nx, int ny, bool allow_unknown)
{
    int fx;
    int fy;
    int lo;
    int clearance = relaxed_mode ? RELAXED_CLEAR_CM : MIN_CLEAR_CM;
    float cx;
    float cy;

    if (nx < 0 || nx >= NAV_W || ny < 0 || ny >= NAV_H) return false;
    nav_center(nx, ny, &cx, &cy);
    map_cell_of(cx, cy, &fx, &fy);
    if (!amr_map_inside(fx, fy)) return false;

    lo = map->lo[fy * AMR_MAP_W + fx];
    if (lo > AMR_LO_OCCUPIED) return false;
    if (!nav_cell_free(map, fx, fy)) return allow_unknown;
    return map->dist[fy * AMR_MAP_W + fx] > clearance;
}

static bool coarse_start(const AmrMap *map, int nx, int ny)
{
    int fx;
    int fy;
    float cx;
    float cy;

    if (nx < 0 || nx >= NAV_W || ny < 0 || ny >= NAV_H) {
        return false;
    }
    nav_center(nx, ny, &cx, &cy);
    map_cell_of(cx, cy, &fx, &fy);
    if (!amr_map_inside(fx, fy)) {
        return false;
    }
    return map->lo[fy * AMR_MAP_W + fx] <= AMR_LO_OCCUPIED;
}

static bool goal_reachable(const AmrMap *map, float gx, float gy, bool allow_unknown)
{
    int fx;
    int fy;
    int lo;

    map_cell_of(gx, gy, &fx, &fy);
    if (!amr_map_inside(fx, fy)) return false;
    lo = map->lo[fy * AMR_MAP_W + fx];
    if (lo > AMR_LO_OCCUPIED) return false;
    return allow_unknown || (lo <= -6 && map->dist[fy * AMR_MAP_W + fx] > RELAXED_CLEAR_CM);
}

static int heuristic(int ax, int ay, int bx, int by)
{
    int dx = abs(ax - bx);
    int dy = abs(ay - by);
    int dmin = dx < dy ? dx : dy;
    int dmax = dx < dy ? dy : dx;
    return 10 * dmax + 4 * dmin;
}

static void heap_swap(uint16_t *a, uint16_t *b)
{
    uint16_t t = *a;
    *a = *b;
    *b = t;
}

static int heap_less(int gx, int gy, uint16_t a, uint16_t b)
{
    int fa = (int)g_score[a] + heuristic(a % NAV_W, a / NAV_W, gx, gy);
    int fb = (int)g_score[b] + heuristic(b % NAV_W, b / NAV_W, gx, gy);
    return fa < fb;
}

static void heap_push(int gx, int gy, int *size, uint16_t value)
{
    if (*size >= HEAP_MAX) {
        return;
    }
    int i = (*size)++;
    heap[i] = value;
    while (i > 0) {
        int p = (i - 1) / 2;
        if (!heap_less(gx, gy, heap[i], heap[p])) {
            break;
        }
        heap_swap(&heap[i], &heap[p]);
        i = p;
    }
}

static uint16_t heap_pop(int gx, int gy, int *size)
{
    uint16_t top = heap[0];
    heap[0] = heap[--(*size)];
    int i = 0;
    for (;;) {
        int l = 2 * i + 1;
        int r = l + 1;
        int best = i;
        if (l < *size && heap_less(gx, gy, heap[l], heap[best])) {
            best = l;
        }
        if (r < *size && heap_less(gx, gy, heap[r], heap[best])) {
            best = r;
        }
        if (best == i) {
            break;
        }
        heap_swap(&heap[i], &heap[best]);
        i = best;
    }
    return top;
}

static bool search(const AmrMap *map, int start, int target, bool stop_at_target, bool allow_unknown)
{
    int gnx = target % NAV_W;
    int gny = target / NAV_W;
    int heap_size = 0;
    bool found = false;
    static const int nx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
    static const int ny[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
    static const int cost[8] = { 10, 10, 10, 10, 14, 14, 14, 14 };

    for (int i = 0; i < NAV_N; ++i) {
        g_score[i] = INF_G;
        geo_g[i] = INF_G;
        parent[i] = 0xFFFF;
        first_dir[i] = 255u;
    }
    memset(closed, 0, sizeof(closed));

    g_score[start] = 0;
    geo_g[start] = 0;
    heap_push(gnx, gny, &heap_size, (uint16_t)start);

    while (heap_size > 0) {
        amr_service_work(false);
        int cur = heap_pop(gnx, gny, &heap_size);
        int cx, cy;
        if (closed[cur >> 3] & (uint8_t)(1u << (cur & 7))) {
            continue;
        }
        closed[cur >> 3] |= (uint8_t)(1u << (cur & 7));
        if (stop_at_target && cur == target) {
            found = true;
            break;
        }

        cx = cur % NAV_W;
        cy = cur / NAV_W;
        for (int k = 0; k < 8; ++k) {
            int ax = cx + nx[k];
            int ay = cy + ny[k];
            int ai = ay * NAV_W + ax;
            int extra = 0;
            int ng;

            if ((unsigned)ai >= (unsigned)NAV_N) {
                continue;
            }
            bool endpoint = allow_unknown && (cur == start || ai == target);
            if (endpoint ? !coarse_start(map, ax, ay)
                         : !coarse_cell(map, ax, ay, allow_unknown)) {
                continue;
            }
            if (k >= 4 && !endpoint) {
                if (!coarse_cell(map, cx + nx[k], cy, allow_unknown) ||
                    !coarse_cell(map, cx, cy + ny[k], allow_unknown)) {
                    continue;
                }
            }
            if (closed[ai >> 3] & (uint8_t)(1u << (ai & 7))) {
                continue;
            }
            if (nav_unknown(map, ax, ay)) {
                extra = UNKNOWN_COST;
            } else {
                extra = nav_clearance_penalty(map, ax, ay);
            }
            ng = (int)g_score[cur] + cost[k] + extra;
            if (ng < (int)g_score[ai]) {
                g_score[ai] = (uint16_t)ng;
                geo_g[ai] = (uint16_t)((int)geo_g[cur] + cost[k]);
                parent[ai] = (uint16_t)cur;
                first_dir[ai] = (cur == start) ? (uint8_t)k : first_dir[cur];
                heap_push(gnx, gny, &heap_size, (uint16_t)ai);
            }
        }
    }
    return found;
}

static int find_start(const AmrMap *map, float sx, float sy)
{
    int snx = (int)floorf((sx - NAV_OX) / NAV_RES);
    int sny = (int)floorf((sy - NAV_OY) / NAV_RES);
    if (coarse_start(map, snx, sny)) {
        return sny * NAV_W + snx;
    }

    /* If the projected centre is occupied, check its immediate neighbours. */
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (coarse_cell(map, snx + dx, sny + dy, false)) {
                return (sny + dy) * NAV_W + snx + dx;
            }
        }
    }
    return -1;
}

typedef struct {
    int start;
    bool has_heading;
    float heading;
    bool has_prev;
    float prev_x;
    float prev_y;
    float gx;
    float gy;
    bool has_flood;
} FrontierCtx;

/* Micromouse-style reverse BFS from the goal on the 25x25 navigation grid.
 * Traverses unknown and free space while staying > RELAXED_CLEAR_CM from any
 * mapped wall so one-sided LiDAR wall hits cannot be leaked through. */
static void compute_goal_flood(const AmrMap *map, int target)
{
    static const int dx4[4] = { 1, -1, 0, 0 };
    static const int dy4[4] = { 0, 0, 1, -1 };
    int head = 0;
    int tail = 0;

    for (int i = 0; i < NAV_N; ++i) {
        goal_flood[i] = INF_G;
    }
    goal_flood[target] = 0u;
    heap[tail++] = (uint16_t)target;

    while (head < tail) {
        int cur = heap[head++];
        int cx = cur % NAV_W;
        int cy = cur / NAV_W;
        uint16_t nd = (uint16_t)(goal_flood[cur] + 1u);

        for (int k = 0; k < 4; ++k) {
            int ax = cx + dx4[k];
            int ay = cy + dy4[k];
            int ai;
            int fx, fy;
            float wx, wy;
            if (ax < 0 || ax >= NAV_W || ay < 0 || ay >= NAV_H) continue;
            ai = ay * NAV_W + ax;
            if (goal_flood[ai] != INF_G) continue;
            nav_center(ax, ay, &wx, &wy);
            map_cell_of(wx, wy, &fx, &fy);
            if (!amr_map_inside(fx, fy)) continue;
            if (map->lo[fy * AMR_MAP_W + fx] > AMR_LO_OCCUPIED) continue;
            if (cur != target && map->dist[fy * AMR_MAP_W + fx] <= RELAXED_CLEAR_CM) continue;
            goal_flood[ai] = nd;
            heap[tail++] = (uint16_t)ai;
        }
    }
}

static float frontier_path_m(float x, float y, const void *context)
{
    static const float dir_ang[8] = {
        0.0f, 3.14159265f, 1.57079633f, -1.57079633f,
        0.78539816f, -0.78539816f, 2.35619449f, -2.35619449f
    };
    const FrontierCtx *ctx = (const FrontierCtx *)context;
    int node = nav_index(x, y);
    float d;
    if (node < 0 || node == ctx->start || !(closed[node >> 3] & (uint8_t)(1u << (node & 7)))) {
        return -1.0f;
    }
    /* Weighted frontier cost (0.45 * geo_g + 1.35 * flood_goal): avoids penalising
     * long straight goal-ward corridors whose LiDAR frontier sits 2 m ahead,
     * preventing unnecessary detours into short nearby side dead-ends. */
    d = 0.45f * (float)geo_g[node] * (NAV_RES / 10.0f);
    if (ctx->has_flood) {
        if (goal_flood[node] == INF_G) {
            /* Frontier lies inside a pocket sealed off from the goal by mapped walls. */
            d += 8.0f;
        } else {
            float flood_m = (float)goal_flood[node] * NAV_RES;
            float euclid_m = amr_hypotf(x - ctx->gx, y - ctx->gy);
            if (flood_m > euclid_m) {
                d += 1.35f * (flood_m - euclid_m);
            }
        }
    }
    if (ctx->has_heading && first_dir[node] < 8u) {
        float turn = amr_absf(amr_wrap_pi(dir_ang[first_dir[node]] - ctx->heading));
        /* Strongly penalise U-turns and rear-quarter detours (>106 deg) while
         * keeping 90-degree corridor doorways attractive so the rover does not
         * overshoot into straight-ahead dead-end pockets. */
        if (turn > 1.85f) {
            d += 0.85f;
        } else {
            d += 0.12f * turn;
        }
    }
    if (ctx->has_prev && amr_hypotf(x - ctx->prev_x, y - ctx->prev_y) < 0.50f) {
        /* Moderate hysteresis prevents frontier ping-ponging without letting a
         * straight dead-end pocket beat a newly revealed 90-degree doorway. */
        d -= 0.25f;
        if (d < 0.05f) d = 0.05f;
    }
    return d;
}

static bool write_path(int start, int target, float gx, float gy, AmrPath *path)
{
    int count = 1;
    int node = target;
    while (node != start && count < AMR_PATH_MAX) {
        node = parent[node];
        if (node >= NAV_N) {
            amr_plan_diag = 4;
            return false;
        }
        ++count;
    }
    if (node != start) {
        amr_plan_diag = 5;
        return false;
    }

    node = target;
    for (int i = count - 1; i >= 0; --i) {
        nav_center(node % NAV_W, node / NAV_W, &path->x[i], &path->y[i]);
        node = parent[node];
    }
    path->count = (uint16_t)count;
    path->x[count - 1] = gx;
    path->y[count - 1] = gy;
    amr_plan_diag = 0;
    return true;
}

static bool plan_route(const AmrMap *map, float sx, float sy, bool has_heading, float heading,
                       float gx, float gy, bool allow_unknown, bool explore,
                       bool has_prev, float prev_x, float prev_y, AmrPath *path)
{
    path->count = 0;
    int target = nav_index(gx, gy);
    if (target < 0) {
        amr_plan_diag = 6;
        return false;
    }
    int start = find_start(map, sx, sy);
    if (start < 0) {
        amr_plan_diag = 1;
        return false;
    }
    bool goal_available = goal_reachable(map, gx, gy, allow_unknown);
    if (!goal_available && !explore) {
        amr_plan_diag = 2;
        return false;
    }

    if (goal_available && search(map, start, target, true, allow_unknown)) {
        return write_path(start, target, gx, gy, path);
    }

    /* Retry above the robot radius, preserving the unknown-cell policy.
     * If the goal is unavailable, the search marks all reachable candidates. */
    relaxed_mode = true;
    bool found = search(map, start, target, goal_available, allow_unknown);
    relaxed_mode = false;
    if (found) {
        return write_path(start, target, gx, gy, path);
    }

    /* Drift-tolerant goal snap: only when a mapped wall actually sits within
     * <= 16 cm of (gx, gy) (same condition as mission.c arrival) while a
     * reachable known-free cell inside the target cell (<= 0.25 m, same side
     * of any wall) is already open, route directly to it. */
    if (!allow_unknown && !goal_available) {
        uint8_t gd = amr_map_xy_dist(map, gx, gy);
        if (gd <= 16u || gd == 255u) {
            int gnx = target % NAV_W;
            int gny = target / NAV_W;
            int best_node = -1;
            float best_d2 = 0.25f * 0.25f;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    int ax = gnx + dx;
                    int ay = gny + dy;
                    int ai, mx, my;
                    float wx, wy, d2;
                    if ((unsigned)ax >= NAV_W || (unsigned)ay >= NAV_H) continue;
                    ai = ay * NAV_W + ax;
                    if (!(closed[ai >> 3] & (uint8_t)(1u << (ai & 7)))) continue;
                    nav_center(ax, ay, &wx, &wy);
                    d2 = (wx - gx) * (wx - gx) + (wy - gy) * (wy - gy);
                    if (d2 >= best_d2 || amr_map_xy_dist(map, wx, wy) <= MIN_CLEAR_CM) continue;
                    map_cell_of(0.5f * (wx + gx), 0.5f * (wy + gy), &mx, &my);
                    if (!amr_map_inside(mx, my) || map->lo[my * AMR_MAP_W + mx] > AMR_LO_OCCUPIED) {
                        continue;
                    }
                    best_d2 = d2;
                    best_node = ai;
                }
            }
            if (best_node >= 0) {
                float wx, wy;
                nav_center(best_node % NAV_W, best_node / NAV_W, &wx, &wy);
                return write_path(start, best_node, wx, wy, path);
            }
        }
    }

    float fx;
    float fy;
    if (explore) {
        compute_goal_flood(map, target);
        FrontierCtx fctx = { start, has_heading, heading, has_prev, prev_x, prev_y, gx, gy, true };
        if (amr_map_frontier_scored(map, sx, sy, gx, gy, frontier_path_m, &fctx, &fx, &fy)) {
            int frontier = nav_index(fx, fy);
            nav_center(frontier % NAV_W, frontier / NAV_W, &fx, &fy);
            return write_path(start, frontier, fx, fy, path);
        }
    }
    amr_plan_diag = goal_available ? 3 : 2;
    return false;
}

bool amr_plan_path(const AmrMap *map, float sx, float sy, float gx, float gy,
                   bool allow_unknown, AmrPath *path)
{
    return plan_route(map, sx, sy, false, 0.0f, gx, gy, allow_unknown, false,
                      false, 0.0f, 0.0f, path);
}

bool amr_plan_maze_path(const AmrMap *map, float sx, float sy, float gx, float gy,
                       AmrPath *path)
{
    return plan_route(map, sx, sy, false, 0.0f, gx, gy, false, true,
                      false, 0.0f, 0.0f, path);
}

bool amr_plan_maze_path_guided(const AmrMap *map, float sx, float sy, float heading,
                               float gx, float gy, bool has_prev, float prev_x, float prev_y,
                               AmrPath *path)
{
    return plan_route(map, sx, sy, true, heading, gx, gy, false, true,
                      has_prev, prev_x, prev_y, path);
}
