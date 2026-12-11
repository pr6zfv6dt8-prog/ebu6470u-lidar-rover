#include "mission.h"

#include <math.h>
#include <string.h>

static float dist_pose(float ax, float ay, float bx, float by)
{
    return amr_hypotf(ax - bx, ay - by);
}

const char *amr_state_name(AmrState state)
{
    static const char *const names[] = { "BOOT", "TO_EXIT", "RETURN", "DONE", "FAULT" };
    return (unsigned)state < sizeof names / sizeof names[0] ? names[state] : "?";
}

void amr_mission_init(AmrMission *m, const AmrPose *start, const AmrPose *goal)
{
    memset(m, 0, sizeof(*m));
    m->start = *start;
    m->goal = *goal;
    m->pose = *start;
    m->odom = *start;
    m->last_odom = *start;
    m->state = AMR_STATE_TO_EXIT;
    m->auto_return = true;
    m->replan_now = true;
}

void amr_mission_set_goal(AmrMission *m, float x, float y)
{
    bool retarget_after_run = (m->exit_reached || m->t > 0.01f);
    m->goal = (AmrPose){ x, y, 0.0f };
    m->state = AMR_STATE_TO_EXIT;
    m->path.count = 0;
    m->path_idx = 0;
    m->last_cmd = (AmrCmd){ 0.0f, 0.0f };
    m->t = 0.0f;
    m->replan_timer = 0.0f;
    m->icp_timer = 0.0f;
    m->no_path_timer = 0.0f;
    m->stuck_timer = 0.0f;
    m->block_timer = 0.0f;
    m->exit_time = 0.0f;
    m->return_time = 0.0f;
    m->exit_reached = false;
    m->auto_return = !retarget_after_run;
    m->replan_now = true;
}

void amr_mission_set_odom(AmrMission *m, const AmrPose *odom)
{
    m->odom = *odom;
}

bool amr_mission_apply_icp(AmrMission *m, const AmrScanPoint *scan, int count,
                           const AmrDelta *odom_since_scan, uint32_t scan_age_ms,
                           float sweep_move_m, float sweep_turn_rad)
{
    AmrIcpResult icp = { 0 };
    AmrPose scan_pose;

    if (!m) return false;
    ++m->icp_attempts;

    if (!scan || count < 12) {
        icp.reject_reason = AMR_ICP_REJ_FEW_POINTS;
        m->icp = icp;
        ++m->icp_rejected;
        return false;
    }
    if (scan_age_ms > AMR_ICP_MAX_AGE_MS) {
        icp.reject_reason = AMR_ICP_REJ_STALE;
        m->icp = icp;
        ++m->icp_rejected;
        return false;
    }
    if (sweep_move_m > AMR_ICP_MAX_SWEEP_MOVE_M ||
        amr_absf(sweep_turn_rad) > AMR_ICP_MAX_SWEEP_TURN_RAD ||
        amr_absf(m->last_cmd.w) > 0.45f) {
        icp.reject_reason = AMR_ICP_REJ_MOTION;
        m->icp = icp;
        ++m->icp_rejected;
        return false;
    }
    if (amr_map_occupied_count(&m->map) < 50u) {
        icp.reject_reason = AMR_ICP_REJ_MAP_SPARSE;
        m->icp = icp;
        ++m->icp_rejected;
        return false;
    }

    scan_pose = m->pose;
    if (odom_since_scan) {
        scan_pose.x -= odom_since_scan->x;
        scan_pose.y -= odom_since_scan->y;
        scan_pose.theta = amr_wrap_pi(scan_pose.theta - odom_since_scan->theta);
    }

    if (amr_icp_update(&m->map, scan, count, &scan_pose, &icp)) {
        m->pose.x += icp.dx;
        m->pose.y += icp.dy;
        m->pose.theta = amr_wrap_pi(m->pose.theta + icp.dtheta);
        m->icp = icp;
        ++m->icp_accepted;
        m->icp_corr_xy_m += amr_hypotf(icp.dx, icp.dy);
        m->icp_corr_th_rad += amr_absf(icp.dtheta);
        return true;
    }

    m->icp = icp;
    ++m->icp_rejected;
    return false;
}

static bool path_remaining_clear(const AmrMission *m)
{
    if (m->path.count == 0 || m->path_idx >= m->path.count) return false;
    /* Check +/-1 cell (<= 7 cm) so a legal relaxed-mode A* path (> 12 cm from
     * walls) is never falsely flagged blocked and trapped in a replan loop. */
    uint16_t start_i = m->path_idx;
    if (start_i == 0 && m->path.count > 1) start_i = 1;
    for (uint16_t i = start_i; i < m->path.count; ++i) {
        int cx, cy;
        if (!amr_map_xy_to_cell(m->path.x[i], m->path.y[i], &cx, &cy)) return false;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (amr_map_cell_occupied(&m->map, cx + dx, cy + dy)) return false;
            }
        }
    }
    return true;
}

static bool path_reaches_target_clear(const AmrMission *m, float gx, float gy)
{
    if (m->path.count == 0 || m->path_idx >= m->path.count) return false;
    if (dist_pose(m->path.x[m->path.count - 1], m->path.y[m->path.count - 1], gx, gy) >= AMR_GOAL_TOL_M) {
        return false;
    }
    for (uint16_t i = m->path_idx; i < m->path.count; ++i) {
        int cx, cy;
        if (!amr_map_xy_to_cell(m->path.x[i], m->path.y[i], &cx, &cy)) return false;
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                if (amr_map_cell_occupied(&m->map, cx + dx, cy + dy)) return false;
            }
        }
    }
    return true;
}

static bool goal_known_free(const AmrMission *m, float gx, float gy)
{
    int cx, cy;
    return amr_map_xy_to_cell(gx, gy, &cx, &cy) && amr_map_cell_known_free(&m->map, cx, cy);
}

static bool endpoint_has_unknown(const AmrMission *m)
{
    int cx, cy;
    if (m->path.count == 0) return false;
    if (!amr_map_xy_to_cell(m->path.x[m->path.count - 1], m->path.y[m->path.count - 1], &cx, &cy)) {
        return false;
    }
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            int nx = cx + dx;
            int ny = cy + dy;
            if (!amr_map_inside(nx, ny)) continue;
            int8_t v = m->map.lo[ny * AMR_MAP_W + nx];
            if (v > -6 && v < 8) return true;
        }
    }
    return false;
}

static bool plan_with_frontier(AmrMission *m, float tx, float ty)
{
    bool has_prev = (m->path.count > 0);
    float prev_x = has_prev ? m->path.x[m->path.count - 1] : 0.0f;
    float prev_y = has_prev ? m->path.y[m->path.count - 1] : 0.0f;
    amr_service_work(true);
    amr_map_rebuild_distance(&m->map);
    m->path_idx = 0;
    if (!amr_plan_maze_path_guided(&m->map, m->pose.x, m->pose.y, m->pose.theta,
                                   tx, ty, has_prev, prev_x, prev_y, &m->path)) {
        return false;
    }
    /* Skip snapped start cell path[0] when direct sight to path[1] is clear or
     * we are already standing inside path[0]'s cell so mid-run replans never
     * spin sideways/backward to chase our current cell. */
    m->path_idx = (m->path.count > 1u &&
                   (amr_map_segment_free(&m->map, m->pose.x, m->pose.y,
                                         m->path.x[1], m->path.y[1]) ||
                    dist_pose(m->pose.x, m->pose.y, m->path.x[0], m->path.y[0]) < 0.16f))
                      ? 1u
                      : 0u;
    ++m->replans;
    return true;
}

static bool path_target(AmrMission *m, float *tx, float *ty)
{
    if (m->path.count == 0) return false;

    /* Progress index only moves forward: once a vertex has been reached or
     * passed longitudinally within the same corridor width, never spin back
     * sideways to chase it. */
    while (m->path_idx + 1u < m->path.count) {
        float wx = m->path.x[m->path_idx];
        float wy = m->path.y[m->path_idx];
        float d = dist_pose(m->pose.x, m->pose.y, wx, wy);
        if (d < AMR_WAYPOINT_TOL_M) {
            ++m->path_idx;
            continue;
        }
        if (d < 0.28f) {
            float sx = m->path.x[m->path_idx + 1u] - wx;
            float sy = m->path.y[m->path_idx + 1u] - wy;
            if ((m->pose.x - wx) * sx + (m->pose.y - wy) * sy > 0.003f) {
                ++m->path_idx;
                continue;
            }
        }
        break;
    }

    /* Look ahead along the next few vertices (up to +4 steps / 0.54 m) and pick
     * the furthest one with a clear, ratchet-safe line of sight. Scanning past
     * a single off-axis recovery vertex prevents spinning sideways in corners. */
    uint16_t j = m->path_idx;
    uint16_t max_k = m->path_idx + 4u;
    if (max_k >= m->path.count) {
        max_k = (uint16_t)(m->path.count - 1u);
    }
    for (uint16_t k = (uint16_t)(m->path_idx + 1u); k <= max_k; ++k) {
        if (dist_pose(m->pose.x, m->pose.y, m->path.x[k], m->path.y[k]) > 0.54f) {
            break;
        }
        if (amr_map_segment_free(&m->map, m->pose.x, m->pose.y, m->path.x[k], m->path.y[k])) {
            j = k;
        }
    }
    *tx = m->path.x[j];
    *ty = m->path.y[j];
    return true;
}

static void remember_range(float *nearest, float range)
{
    if (*nearest == 0.0f || range < *nearest) {
        *nearest = range;
    }
}

void amr_clearance_observe(AmrClearance *clearance, float angle_rad, float range)
{
    if (range < AMR_LIDAR_MIN_M || range > AMR_LIDAR_MAX_M) {
        return;
    }
    float angle = amr_wrap_pi(angle_rad);
    int sector = (int)((angle + 3.14159265f) * (AMR_CLEARANCE_SECTORS / 6.2831853f));
    if (sector >= AMR_CLEARANCE_SECTORS) sector = 0;
    remember_range(&clearance->sectors[sector], range);

    if (amr_absf(angle) < 0.42f) {
        remember_range(&clearance->front, range);
    } else if (angle > 0.42f && angle < 1.75f) {
        remember_range(&clearance->left, range);
    } else if (angle < -0.42f && angle > -1.75f) {
        remember_range(&clearance->right, range);
    }
}

AmrCmd amr_mission_step_with_clearance(AmrMission *m, const AmrScanPoint *scan, int count,
                                      const AmrClearance *completed_sweep, float dt)
{
    AmrCmd cmd = { 0.0f, 0.0f };
    m->t += dt;
    m->replan_timer += dt;
    m->map_timer += dt;
    bool do_map = m->map_timer >= 0.10f;
    if (do_map) {
        m->map_timer = 0.0f;
    }

    /* Localisation: odometry prediction refined by scan matching. */
    float dx = m->odom.x - m->last_odom.x;
    float dy = m->odom.y - m->last_odom.y;
    float dth = amr_wrap_pi(m->odom.theta - m->last_odom.theta);

    AmrPose predicted;
    predicted.x = m->pose.x + dx;
    predicted.y = m->pose.y + dy;
    predicted.theta = amr_wrap_pi(m->pose.theta + dth);
    m->last_odom = m->odom;
    m->pose = predicted;

#if AMR_ENABLE_ICP
    m->icp_timer += dt;
    if (scan && count > 0 && m->icp_timer >= AMR_ICP_PERIOD_S) {
        m->icp_timer = 0.0f;
        (void)amr_mission_apply_icp(m, scan, count, NULL, 0u,
                                    amr_absf(m->last_cmd.v) * 0.10f,
                                    amr_absf(m->last_cmd.w) * 0.10f);
    }
#else
    m->icp.valid = false;
#endif

    /* Mapping runs at 10 Hz; the control loop may call this faster. */
    if (do_map) {
        if (scan && count > 0) {
            amr_map_integrate_scan(&m->map, m->pose.x, m->pose.y, m->pose.theta, scan, count);
        }
        m->map_updates++;
    }

    /* Use the completed sweep for coverage and incorporate closer new returns immediately. */
    AmrClearance clearance;
    if (completed_sweep) {
        clearance = *completed_sweep;
    } else {
        memset(&clearance, 0, sizeof clearance);
    }
    for (int i = 0; i < count; ++i) {
        amr_clearance_observe(&clearance, scan[i].angle_rad, scan[i].range_m);
    }
    float front = clearance.front > 0.0f ? clearance.front : 3.9f;
    float left = clearance.left > 0.0f ? clearance.left : 3.9f;
    float right = clearance.right > 0.0f ? clearance.right : 3.9f;
    m->dbg_front = front;
    m->dbg_left = left;
    m->dbg_right = right;

    /* Arrival checks. Fresh runs automatically transition into AMR_STATE_RETURN
     * with the full occupancy map preserved so return begins immediately even if
     * Bluetooth is momentarily silent behind maze walls. If cumulative odometry
     * drift shifts the mapped target cell centre into a wall boundary (<= 16 cm),
     * accept arrival within 0.28 m (still strictly inside the 0.70 m target cell,
     * since the wrong side of any dividing wall is >= 0.45 m away). */
    {
        float d_goal = dist_pose(m->pose.x, m->pose.y, m->goal.x, m->goal.y);
        uint8_t g_dist = amr_map_xy_dist(&m->map, m->goal.x, m->goal.y);
        bool goal_reached = (d_goal < AMR_GOAL_TOL_M) ||
                            (d_goal < 0.28f && m->map_updates >= 10u &&
                             (g_dist <= 16u || g_dist == 255u));
        if (m->state == AMR_STATE_TO_EXIT && goal_reached) {
            m->exit_reached = true;
            m->exit_time = m->t;
            m->return_time = 0.0f;
            m->path.count = 0;
            m->path_idx = 0;
            m->replan_timer = 0.0f;
            m->no_path_timer = 0.0f;
            m->stuck_timer = 0.0f;
            m->block_timer = 0.0f;
            if (m->auto_return) {
                m->state = AMR_STATE_RETURN;
                m->replan_now = true;
            } else {
                m->state = AMR_STATE_DONE;
            }
            m->last_cmd = cmd;
            return cmd;
        }
        float d_start = dist_pose(m->pose.x, m->pose.y, m->start.x, m->start.y);
        uint8_t s_dist = amr_map_xy_dist(&m->map, m->start.x, m->start.y);
        bool start_reached = (d_start < AMR_GOAL_TOL_M) ||
                             (d_start < 0.28f && m->map_updates >= 10u &&
                              (s_dist <= 16u || s_dist == 255u));
        if (m->state == AMR_STATE_RETURN && start_reached) {
            m->return_time = m->t - m->exit_time;
            m->state = AMR_STATE_DONE;
            m->path.count = 0;
            m->last_cmd = cmd;
            return cmd;
        }
    }
    if (m->state == AMR_STATE_FAULT || m->state == AMR_STATE_DONE) {
        return cmd;
    }

    /* Planning. Give the first scans time to land: planning on an empty map
     * produces a straight line through unmapped walls. Commit to a clear active
     * frontier until it is blocked, explored, nearly reached, or the actual goal
     * enters known free space — this eliminates 2.5 s frontier ping-ponging. */
    float target_x = (m->state == AMR_STATE_RETURN) ? m->start.x : m->goal.x;
    float target_y = (m->state == AMR_STATE_RETURN) ? m->start.y : m->goal.y;
    bool reaches_goal = path_reaches_target_clear(m, target_x, target_y);
    bool active_clear = (m->path.count > 0) && path_remaining_clear(m);
    float end_remain = (m->path.count > 0)
                           ? dist_pose(m->pose.x, m->pose.y,
                                       m->path.x[m->path.count - 1], m->path.y[m->path.count - 1])
                           : 0.0f;
    bool reactive_replan = false;
    bool pivoting = (m->path.count > 0 && amr_absf(m->last_cmd.v) < 0.05f && front > AMR_FRONT_STOP_M);
    bool turning = (m->path.count > 0 && amr_absf(m->last_cmd.w) > 0.35f && front > AMR_FRONT_STOP_M);
    bool side_opening = (left > 0.55f || right > 0.55f);
    if (m->path.count > 0 && do_map) {
        if (!active_clear && m->replan_timer >= 1.20f) {
            reactive_replan = true;
        } else if (!reaches_goal && !pivoting &&
                   !(turning && active_clear && end_remain >= 0.30f)) {
            if (m->replan_timer >= 0.75f && !endpoint_has_unknown(m)) {
                /* Active frontier is already fully mapped (dead-end pocket just
                 * closed off ahead): bail out promptly instead of driving deeper. */
                reactive_replan = true;
            } else if (m->replan_timer >= 1.50f && m->path.count >= 5u && end_remain < 0.35f) {
                reactive_replan = true;
            } else if (m->replan_timer >= 1.50f && goal_known_free(m, target_x, target_y)) {
                reactive_replan = true;
            } else if (!turning && side_opening && m->replan_timer >= 1.20f) {
                /* Side intersection just opened while cruising straight: replan
                 * promptly so we turn into goal-ward doorways instead of
                 * overshooting into a straight-ahead dead-end pocket. */
                reactive_replan = true;
            }
        }
    }
    bool periodic_replan = (m->replan_timer >= AMR_REPLAN_PERIOD);
    if (periodic_replan) {
        if (reaches_goal) {
            m->replan_timer = 0.0f;
            periodic_replan = false;
        } else if (pivoting) {
            periodic_replan = false;
        } else if (turning && active_clear && end_remain >= 0.40f && m->replan_timer < 4.5f) {
            periodic_replan = false;
        } else if (active_clear && endpoint_has_unknown(m) && end_remain >= 0.40f &&
                   !side_opening && m->replan_timer < 3.2f) {
            periodic_replan = false;
        }
    }
    bool need_plan = ((m->path.count == 0) || m->replan_now || reactive_replan || periodic_replan) &&
                     (m->map_updates >= 4u);

    if (m->path.count > 0 && m->path_idx + 1 >= m->path.count && end_remain < AMR_WAYPOINT_TOL_M) {
        need_plan = true;
    }

    if (need_plan) {
        m->replan_timer = 0.0f;
        m->replan_now = false;
        bool ok = false;
        if (m->state == AMR_STATE_TO_EXIT) {
            /* Only corridors that are already known to be free may be used.
             * Optimistic planning through unseen space is what sent the base
             * diagonally into wall corners at the start of every run. */
            ok = plan_with_frontier(m, m->goal.x, m->goal.y);
        } else if (m->state == AMR_STATE_RETURN) {
            ok = plan_with_frontier(m, m->start.x, m->start.y);
        }
        if (!ok) {
            m->no_path_timer += dt;
            if (m->no_path_timer > 2.0f) {
                m->state = AMR_STATE_FAULT;
            }
        } else {
            m->no_path_timer = 0.0f;
        }
    }

    if (m->path.count == 0) {
        cmd.v = 0.0f;
        cmd.w = 0.0f; /* the LiDAR is 360 degrees: turning only smears the map */
        m->last_cmd = cmd;
        return cmd;
    }

    float tx = 0.0f;
    float ty = 0.0f;
    if (!path_target(m, &tx, &ty)) {
        cmd.v = 0.0f;
        cmd.w = 0.0f;
        m->last_cmd = cmd;
        return cmd;
    }

    float bearing = atan2f(ty - m->pose.y, tx - m->pose.x);
    float heading_error = amr_wrap_pi(bearing - m->pose.theta);
    float end_dist = dist_pose(m->pose.x, m->pose.y,
                               m->path.x[m->path.count - 1], m->path.y[m->path.count - 1]);

    /* Pure pursuit with a short lookahead keeps the cut inside the planned
     * corridor; a front-sector gate stops the base before it touches a wall. */

    /* Never chase a waypoint behind the base: rotating in place is both
     * faster and safer than creeping round a circle when there is clearance. */
    if (front > AMR_FRONT_STOP_M && amr_absf(heading_error) > 1.10f) {
        cmd.v = 0.0f;
        cmd.w = amr_clampf(3.0f * heading_error, -3.1f, 3.1f);
        m->last_cmd = cmd;
        return cmd;
    }

    if (front <= AMR_FRONT_STOP_M) {
        /* A missing return is not a gap. Prefer a measured opening near the path bearing. */
        float best_score = -1.0e9f;
        float best_angle = 0.0f;
        for (int s = 0; s < AMR_CLEARANCE_SECTORS; ++s) {
            float clear = clearance.sectors[s];
            if (clear < 0.30f) continue;
            float angle = -3.14159265f + ((float)s + 0.5f) * (6.2831853f / AMR_CLEARANCE_SECTORS);
            float opening = clear < 0.70f ? clear : 0.70f;
            float score = opening - 0.70f * amr_absf(amr_wrap_pi(angle - heading_error));
            if (score > best_score) {
                best_score = score;
                best_angle = angle;
            }
        }
        float w = 0.0f;
        if (best_score > -1.0e8f) {
            w = amr_clampf(2.2f * best_angle, -1.4f, 1.4f);
            if (amr_absf(w) < 0.65f) {
                float dir = (best_angle > 0.05f) ? 1.0f : ((best_angle < -0.05f) ? -1.0f : (left >= right ? 1.0f : -1.0f));
                w = 0.65f * dir;
            }
        }
        cmd.w = w;
        m->block_timer += dt;
        if (m->block_timer > 0.8f) {
            m->block_timer = 0.0f;
            m->replan_now = true;
        }
        m->last_cmd = cmd;
        return cmd;
    }
    m->block_timer = 0.0f;
    m->blocking = false;

    float v_des = 2.2f * end_dist + 0.14f;
    float v_cap = AMR_V_MAX;
    float abs_err = amr_absf(heading_error);
    bool open_curve = (clearance.front > 0.48f && clearance.left > 0.25f && clearance.right > 0.25f);
    float stop_err = open_curve ? 1.00f : 0.55f;
    if (abs_err > stop_err) {
        /* Pivot cleanly inside the corridor centreline instead of carrying
         * high forward speed diagonally into corner walls. */
        v_cap = 0.0f;
    } else if (abs_err > 0.18f) {
        float frac = (abs_err - 0.18f) / (stop_err - 0.18f);
        float min_frac = open_curve ? 0.48f : 0.35f;
        v_cap *= 1.0f - (1.0f - min_frac) * frac;
    }
    if (v_des > v_cap) {
        v_des = v_cap;
    }
    if (front < 0.60f) {
        v_des *= amr_clampf((front - AMR_FRONT_STOP_M) / (0.60f - AMR_FRONT_STOP_M), 0.0f, 1.0f);
    }
    cmd.v = v_des;
    cmd.w = amr_clampf(3.0f * heading_error, -3.0f, 3.0f);

    /* Side scrape guard: keep the rover away from corridor walls and block
     * early corner-cutting turns toward a wall that is already within 20 cm. */
    {
        float flank = left < right ? left : right;
        if (flank < 0.24f && amr_absf(heading_error) < 0.70f) {
            float push = amr_clampf(5.0f * (0.24f - flank) + 0.35f, 0.35f, 0.95f);
            bool wall_left = left < right;
            cmd.w = amr_clampf(cmd.w + (wall_left ? -push : push), -3.0f, 3.0f);
            if (flank < 0.20f) {
                if (wall_left && right > left + 0.05f && cmd.w > -0.25f) {
                    cmd.w = -0.25f;
                } else if (!wall_left && left > right + 0.05f && cmd.w < 0.25f) {
                    cmd.w = 0.25f;
                }
            }
            float max_v = (flank < 0.20f) ? 0.14f : 0.30f;
            if (cmd.v > max_v) {
                cmd.v = max_v;
            }
        }
    }

    if (cmd.v < 0.05f && front > 0.30f) {
        m->stuck_timer += dt;
        if (m->stuck_timer > 1.2f) {
            m->stuck_timer = 0.0f;
            m->replan_now = true;
        }
    } else {
        m->stuck_timer = 0.0f;
    }

    m->last_cmd = cmd;
    return cmd;
}

AmrCmd amr_mission_step(AmrMission *m, const AmrScanPoint *scan, int count, float dt)
{
    return amr_mission_step_with_clearance(m, scan, count, NULL, dt);
}
