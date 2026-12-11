#include "icp.h"

#include <math.h>

#define ICP_MAX_POINTS 72
#define ICP_ITERATIONS 8
#define ICP_SEARCH_CELLS 4
#define ICP_MAX_RANGE 2.5f
#define ICP_GATE_M 0.25f

typedef struct {
    float x;
    float y;
} Point2;

static float icp_src_x[ICP_MAX_POINTS];
static float icp_src_y[ICP_MAX_POINTS];
static float icp_dst_x[ICP_MAX_POINTS];
static float icp_dst_y[ICP_MAX_POINTS];

static int nearest_occupied(const AmrMap *map, float x, float y, Point2 *out)
{
    amr_service_work(false);
    int cx;
    int cy;
    if (!amr_map_xy_to_cell(x, y, &cx, &cy)) {
        return 0;
    }
    float best = ICP_GATE_M * ICP_GATE_M;
    int found = 0;

    for (int dy = -ICP_SEARCH_CELLS; dy <= ICP_SEARCH_CELLS; ++dy) {
        for (int dx = -ICP_SEARCH_CELLS; dx <= ICP_SEARCH_CELLS; ++dx) {
            int nx = cx + dx;
            int ny = cy + dy;
            if (!amr_map_cell_occupied(map, nx, ny)) {
                continue;
            }
            float px = AMR_MAP_OX + ((float)nx + 0.5f) * AMR_MAP_RES;
            float py = AMR_MAP_OY + ((float)ny + 0.5f) * AMR_MAP_RES;
            float d2 = (px - x) * (px - x) + (py - y) * (py - y);
            if (d2 < best) {
                best = d2;
                out->x = px;
                out->y = py;
                found = 1;
            }
        }
    }
    return found;
}

bool amr_icp_update(const AmrMap *map, const AmrScanPoint *scan, int count,
                    AmrPose *pose, AmrIcpResult *result)
{
    int stride = 1;
    if (count > ICP_MAX_POINTS) {
        stride = (count + ICP_MAX_POINTS - 1) / ICP_MAX_POINTS;
    }

    float sx[ICP_MAX_POINTS];
    float sy[ICP_MAX_POINTS];
    int n = 0;

    if (result) {
        *result = (AmrIcpResult){ 0 };
    }
    if (!map || !scan || !pose || !result || count <= 0) {
        if (result) result->reject_reason = AMR_ICP_REJ_FEW_POINTS;
        return false;
    }

    for (int i = 0; i < count && n < ICP_MAX_POINTS; i += stride) {
        float r = scan[i].range_m;
        if (r < 0.08f || r > ICP_MAX_RANGE) {
            continue;
        }
        sx[n] = cosf(scan[i].angle_rad) * r;
        sy[n] = sinf(scan[i].angle_rad) * r;
        ++n;
    }

    if (n < 12) {
        result->reject_reason = AMR_ICP_REJ_FEW_POINTS;
        return false;
    }

    float entry_x = pose->x;
    float entry_y = pose->y;
    float theta_entry = pose->theta;
    float px = entry_x;
    float py = entry_y;
    float pth = theta_entry;

    /* Baseline RMSE at entry pose so ICP cannot accept a worse alignment. */
    float init_rmse = 99.0f;
    {
        float ic = cosf(pth);
        float is = sinf(pth);
        float init_sum_d2 = 0.0f;
        int init_m = 0;
        for (int i = 0; i < n; ++i) {
            float wx = px + ic * sx[i] - is * sy[i];
            float wy = py + is * sx[i] + ic * sy[i];
            Point2 hit;
            if (!nearest_occupied(map, wx, wy, &hit)) {
                continue;
            }
            float dx = hit.x - wx;
            float dy = hit.y - wy;
            init_sum_d2 += dx * dx + dy * dy;
            ++init_m;
        }
        if (init_m > 0) {
            init_rmse = sqrtf(init_sum_d2 / (float)init_m);
        }
    }

    float rmse = 99.0f;
    int matches = 0;

    for (int iter = 0; iter < ICP_ITERATIONS; ++iter) {
        float c = cosf(pth);
        float s = sinf(pth);
        float sum_a_x = 0.0f;
        float sum_a_y = 0.0f;
        float sum_b_x = 0.0f;
        float sum_b_y = 0.0f;
        int m = 0;

        for (int i = 0; i < n; ++i) {
            float wx = px + c * sx[i] - s * sy[i];
            float wy = py + s * sx[i] + c * sy[i];
            Point2 hit;
            if (!nearest_occupied(map, wx, wy, &hit)) {
                continue;
            }
            icp_src_x[m] = wx;
            icp_src_y[m] = wy;
            icp_dst_x[m] = hit.x;
            icp_dst_y[m] = hit.y;
            sum_a_x += wx;
            sum_a_y += wy;
            sum_b_x += hit.x;
            sum_b_y += hit.y;
            ++m;
        }

        if (m < 10) {
            result->reject_reason = AMR_ICP_REJ_FEW_MATCHES;
            return false;
        }

        float ca_x = sum_a_x / (float)m;
        float ca_y = sum_a_y / (float)m;
        float cb_x = sum_b_x / (float)m;
        float cb_y = sum_b_y / (float)m;

        float sxx = 0.0f;
        float sxy = 0.0f;
        for (int i = 0; i < m; ++i) {
            float ax = icp_src_x[i] - ca_x;
            float ay = icp_src_y[i] - ca_y;
            float bx = icp_dst_x[i] - cb_x;
            float by = icp_dst_y[i] - cb_y;
            sxx += ax * bx + ay * by;
            sxy += ax * by - ay * bx;
        }

        float dth = atan2f(sxy, sxx);
        float dc = cosf(dth);
        float ds = sinf(dth);
        float tx = cb_x - (dc * ca_x - ds * ca_y);
        float ty = cb_y - (ds * ca_x + dc * ca_y);

        float nx = dc * px - ds * py + tx;
        float ny = ds * px + dc * py + ty;
        float nth = amr_wrap_pi(pth + dth);

        px = nx;
        py = ny;
        pth = nth;

        if (amr_absf(dth) < 0.0008f &&
            amr_hypotf(tx, ty) < 0.0005f) {
            break;
        }
    }

    /* Final residual, inlier count, and 2D target observability covariance. */
    float c = cosf(pth);
    float s = sinf(pth);
    float sum_d2 = 0.0f;
    float sum_bx = 0.0f;
    float sum_by = 0.0f;
    float sum_bx2 = 0.0f;
    float sum_by2 = 0.0f;
    float sum_bxy = 0.0f;
    matches = 0;
    for (int i = 0; i < n; ++i) {
        float wx = px + c * sx[i] - s * sy[i];
        float wy = py + s * sx[i] + c * sy[i];
        Point2 hit;
        if (!nearest_occupied(map, wx, wy, &hit)) {
            continue;
        }
        float dx = hit.x - wx;
        float dy = hit.y - wy;
        sum_d2 += dx * dx + dy * dy;
        sum_bx += hit.x;
        sum_by += hit.y;
        sum_bx2 += hit.x * hit.x;
        sum_by2 += hit.y * hit.y;
        sum_bxy += hit.x * hit.y;
        ++matches;
    }

    rmse = (matches > 0) ? sqrtf(sum_d2 / (float)matches) : 99.0f;
    float min_eig = 0.0f;
    if (matches > 1) {
        float inv_m = 1.0f / (float)matches;
        float mx = sum_bx * inv_m;
        float my = sum_by * inv_m;
        float cxx = sum_bx2 * inv_m - mx * mx;
        float cyy = sum_by2 * inv_m - my * my;
        float cxy = sum_bxy * inv_m - mx * my;
        float tr = cxx + cyy;
        float det = cxx * cyy - cxy * cxy;
        float disc = tr * tr - 4.0f * det;
        if (disc < 0.0f) disc = 0.0f;
        min_eig = 0.5f * (tr - sqrtf(disc));
    }

    float raw_dx = px - entry_x;
    float raw_dy = py - entry_y;
    float raw_dth = amr_wrap_pi(pth - theta_entry);
    float raw_xy = amr_hypotf(raw_dx, raw_dy);

    result->correspondences = (uint8_t)(matches > 255 ? 255 : matches);
    result->rmse_m = rmse;
    result->min_eig = min_eig;
    result->dx = raw_dx;
    result->dy = raw_dy;
    result->dtheta = raw_dth;

    if (matches < 12 || matches * 2 < n) {
        result->reject_reason = AMR_ICP_REJ_FEW_MATCHES;
        return false;
    }
    if (min_eig < AMR_ICP_MIN_EIG) {
        result->reject_reason = AMR_ICP_REJ_DEGENERATE;
        return false;
    }
    if (rmse >= 0.055f) {
        result->reject_reason = AMR_ICP_REJ_HIGH_RMSE;
        return false;
    }
    if (rmse > init_rmse - 0.0005f) {
        result->reject_reason = AMR_ICP_REJ_RMSE_WORSE;
        return false;
    }
    if (raw_xy > AMR_ICP_MAX_RAW_XY_M || amr_absf(raw_dth) > AMR_ICP_MAX_RAW_TH_RAD) {
        result->reject_reason = AMR_ICP_REJ_JUMP;
        return false;
    }

    /* Damped, bounded fusion into both position and heading. */
    float step_x = raw_dx * AMR_ICP_GAIN_XY;
    float step_y = raw_dy * AMR_ICP_GAIN_XY;
    float step_xy = amr_hypotf(step_x, step_y);
    if (step_xy > AMR_ICP_MAX_STEP_XY_M && step_xy > 1.0e-6f) {
        float scale = AMR_ICP_MAX_STEP_XY_M / step_xy;
        step_x *= scale;
        step_y *= scale;
    }
    float step_th = amr_clampf(raw_dth * AMR_ICP_GAIN_TH,
                               -AMR_ICP_MAX_STEP_TH_RAD, AMR_ICP_MAX_STEP_TH_RAD);

    pose->x = entry_x + step_x;
    pose->y = entry_y + step_y;
    pose->theta = amr_wrap_pi(theta_entry + step_th);

    result->dx = step_x;
    result->dy = step_y;
    result->dtheta = step_th;
    result->valid = true;
    result->reject_reason = AMR_ICP_OK;
    return true;
}
