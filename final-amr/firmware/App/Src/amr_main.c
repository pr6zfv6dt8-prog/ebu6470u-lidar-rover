#include "amr_board.h"
#include "amr_bt.h"
#include "amr_config.h"
#include "amr_i2c.h"
#include "amr_knob.h"
#include "amr_lidar.h"
#include "amr_oled.h"
#include "amr_safety.h"
#include "imu_heading.h"
#include "lidar_scan.h"
#include "mission.h"
#include "motor_startup.h"
#include "sensor_time.h"

#include "stm32f4xx_hal.h"

#include <math.h>
#include <string.h>

enum {
    CORE_HZ = 16000000,
    IMU_ADDRESS = 0x68,
    IMU_PERIOD_MS = 10,
    DRIVE_MS = 10,
    CONTROL_MS = 20,
    REPORT_MS = 1000,
    SCAN_BINS = 240
};

static uint32_t dbg_loops;
static uint32_t dbg_loops_last;
static uint32_t dbg_oled_ms;
static uint32_t dbg_int_ms;
static uint32_t dbg_scan_ms;
static uint32_t dbg_map_ms;
static uint32_t dbg_reb_ms;
static float dbg_dl_sum;
static float dbg_dr_sum;
static float dbg_dl_last;
static float dbg_dr_last;

/* Arena frame: metres, origin at the (0,0) field corner, +x right, +y up.
 * Known trial: start cell (0,1) centre, exit cell (2,3) centre. Both can be
 * overridden over Bluetooth before the run: "S x y" and "E x y". */
static const float START_X = 0.35f, START_Y = 1.05f;
static const float GOAL_X = 1.75f, GOAL_Y = 3.15f;

static AmrMission mission;
static volatile float scan_range[SCAN_BINS];
static AmrClearance sweep_in_progress;
static AmrClearance completed_sweep;
static float sweep_rays36[36];
static float done_rays36[36];
static uint32_t sweep_started_at;
static uint32_t sweep_completed_at;
static uint16_t previous_scan_angle;
static bool sweep_started;
static bool sweep_available;
static bool sweep_has_return;
static uint32_t front_sample_at;
static uint32_t front_obstacle_at;
static uint32_t front_below_min_count;
static uint8_t front_obstacle_hits;
static bool front_sample_seen;
static bool front_obstacle_seen;

static bool forward_clear(void)
{
    /* Keep obstacle hold crisp while tolerating brief LiDAR sweep jitter. */
    const int32_t sample_window_ms = 320;
    const int32_t obstacle_window_ms = 180;
    uint32_t now = HAL_GetTick();
    return front_sample_seen && (int32_t)(now - front_sample_at) < sample_window_ms &&
           (!front_obstacle_seen || (int32_t)(now - front_obstacle_at) >= obstacle_window_ms);
}

static const AmrClearance *recent_sweep(uint32_t now)
{
    return sweep_available && (int32_t)(now - sweep_completed_at) < 400 ? &completed_sweep : NULL;
}

static void keep_closer(float *dst, float src)
{
    if (src > 0.0f && (*dst == 0.0f || src < *dst)) *dst = src;
}

static bool live_clearance(uint32_t now, AmrClearance *out)
{
    const AmrClearance *base = recent_sweep(now);
    if (!base) return false;
    *out = *base;
    if (sweep_started && sweep_has_return) {
        for (int i = 0; i < AMR_CLEARANCE_SECTORS; ++i) {
            keep_closer(&out->sectors[i], sweep_in_progress.sectors[i]);
        }
        keep_closer(&out->front, sweep_in_progress.front);
        keep_closer(&out->left, sweep_in_progress.left);
        keep_closer(&out->right, sweep_in_progress.right);
    }
    return true;
}

static volatile bool started;
static volatile float imu_theta;
static volatile uint32_t imu_samples, imu_errors, imu_bad;
static float imu_gz_dps, imu_gz_peak;
static ImuHeading imu;
static unsigned imu_pending_config;
static bool imu_configured;
static uint32_t imu_resume_at;
static uint32_t imu_due;
static int dump_row = -1;
static bool dump_mirror;
#define BT_MAP_N (AMR_MAP_W / 2)
static int bt_map_row = -1;
#define PATH_MAX 8
static float path_m[PATH_MAX];
static float path_d[PATH_MAX];
static int path_n;
static bool navigation_paused;
static AmrCmd nav_cmd;
static float nav_yaw_trim;
static float nav_v_ramp;
static uint32_t drive_last_ms;
static uint8_t oled_flush_left;
static bool bench_active;
static bool wheels_still = true;

static void panic(const char *tag)
{
    __disable_irq();
    amr_motor_hold();
    while (*tag) {
        while (!(USART2->SR & USART_SR_TXE)) { __NOP(); }
        USART2->DR = (uint8_t)*tag++;
    }
    for (;;) { __NOP(); }
}

void block4_kernel_assert(void) { panic("ASSERT\r\n"); }
void HardFault_Handler(void) { panic("HARDFAULT\r\n"); }
void MemManage_Handler(void) { panic("MEMMANAGE\r\n"); }
void BusFault_Handler(void) { panic("BUSFAULT\r\n"); }
void UsageFault_Handler(void) { panic("USAGEFAULT\r\n"); }

HAL_StatusTypeDef HAL_InitTick(uint32_t priority)
{
    if (priority >= (1u << __NVIC_PRIO_BITS)) return HAL_ERROR;
    __HAL_RCC_TIM6_CLK_ENABLE();
    TIM6->CR1 = 0;
    TIM6->PSC = CORE_HZ / 1000000u - 1u;
    TIM6->ARR = (uint32_t)uwTickFreq * 1000u - 1u;
    TIM6->EGR = TIM_EGR_UG;
    TIM6->SR = 0;
    TIM6->DIER = TIM_DIER_UIE;
    NVIC_SetPriority(TIM6_DAC_IRQn, priority);
    NVIC_ClearPendingIRQ(TIM6_DAC_IRQn);
    NVIC_EnableIRQ(TIM6_DAC_IRQn);
    uwTickPrio = priority;
    TIM6->CR1 = TIM_CR1_CEN;
    return HAL_OK;
}

void TIM6_DAC_IRQHandler(void)
{
    if (TIM6->SR & TIM_SR_UIF) {
        TIM6->SR = 0;
        HAL_IncTick();
    }
}

static bool imu_write(uint8_t reg, uint8_t value)
{
    return amr_i2c_write(IMU_ADDRESS, reg, &value, 1);
}

static void imu_step(void)
{
    static const uint8_t config[][2] = {
        {0x6B, 0x01}, {0x6C, 0}, {0x1A, 3}, {0x19, 9}, {0x1B, 0}, {0x1C, 0}
    };
    uint32_t now = HAL_GetTick();
    uint8_t data[14];

    if (!imu_configured) {
        if (imu_write(config[imu_pending_config][0], config[imu_pending_config][1])) {
            if (++imu_pending_config >= sizeof config / sizeof config[0]) imu_configured = true;
            imu_resume_at = now + 20u;
        } else {
            ++imu_errors;
            imu_resume_at = now + 100u;
        }
        return;
    }
    if (amr_i2c_read(IMU_ADDRESS, 0x3B, data, sizeof data)) {
        static int16_t hist[3];
        int16_t gz = (int16_t)(((uint16_t)data[12] << 8) | (uint16_t)data[13]);
        float rate = gz / 131.0f;
        float peak = (rate >= 0.0f) ? rate : -rate;
        int16_t median;
        int16_t filtered;

        imu_gz_dps = rate;
        if (peak > imu_gz_peak) imu_gz_peak = peak;
        /* A corrupt I2C frame shows up as a plausible-looking but wrong rate.
           Reject absurd values, then median-filter the three most recent samples
           so an isolated bad frame cannot enter the heading integrator. */
        if (rate > 286.0f || rate < -286.0f) {
            ++imu_bad;
            return;
        }
        hist[2] = hist[1];
        hist[1] = hist[0];
        hist[0] = gz;
        {
            int16_t a = hist[0];
            int16_t b = hist[1];
            int16_t c = hist[2];

            if (a > b) {
                median = (b > c) ? b : ((a > c) ? c : a);
            } else {
                median = (a > c) ? a : ((b > c) ? c : b);
            }
        }
        filtered = median;
        data[12] = (uint8_t)((uint16_t)filtered >> 8);
        data[13] = (uint8_t)((uint16_t)filtered & 0xFFu);
        {
            float prev_deg = imu.degrees;
            int updated = imu_heading_update(&imu, data, now);
            if (updated) {
                float corr = imu.gyro_dps[2] - imu.bias_dps;
                if (!started && !bench_active && wheels_still && amr_absf(corr) < 1.5f) {
                    imu.bias_dps += 0.02f * corr;
                    imu.degrees = prev_deg;
                    corr = 0.0f;
                }
                imu_gz_dps = corr;
            }
        }
        imu_theta = imu.degrees * 0.017453293f;
        ++imu_samples;
    } else {
        ++imu_errors;
        imu_configured = false;
        imu_pending_config = 0;
        imu_resume_at = now + 100u;
    }
}

static void lidar_point(const LidarPoint *point, void *context)
{
    float degrees = point->angle_q6 / 64.0f;
    float range = point->distance_q2 / 4000.0f;
    int index = (int)(degrees * (SCAN_BINS / 360.0f));
    bool in_front = degrees < 20.0f || degrees > 340.0f;
    uint32_t now = HAL_GetTick();
    float current;
    (void)context;

    /* Wrap from the end of one revolution to the start of the next. The first
     * partial sweep and any sweep interrupted by a long gap are skipped. */
    if ((uint32_t)point->angle_q6 + 180u * 64u < previous_scan_angle) {
        if (sweep_started && sweep_has_return && (uint32_t)(now - sweep_started_at) <= 350u) {
            completed_sweep = sweep_in_progress;
            memcpy(done_rays36, sweep_rays36, sizeof(done_rays36));
            sweep_completed_at = now;
            sweep_available = true;
        }
        memset(&sweep_in_progress, 0, sizeof(sweep_in_progress));
        memset(sweep_rays36, 0, sizeof(sweep_rays36));
        sweep_has_return = false;
        sweep_started_at = now;
        sweep_started = true;
    }
    previous_scan_angle = point->angle_q6;

    if (range < AMR_LIDAR_MIN_M) {
        if (in_front) ++front_below_min_count;
        return;
    }

    /* Keep forward clearance across the partial scans drained by take_scan().
     * Require two consecutive hits <= 0.25 m so a single stray glint cannot
     * false-brake the rover on an open straightaway. */
    if (in_front) {
        front_sample_at = now;
        front_sample_seen = true;
        if (range <= AMR_FRONT_STOP_M) {
            if (front_obstacle_hits < 2u) ++front_obstacle_hits;
            if (front_obstacle_hits >= 2u) {
                front_obstacle_at = front_sample_at;
                front_obstacle_seen = true;
            }
        } else {
            front_obstacle_hits = 0u;
        }
    }

    if (index < 0) index = 0;
    if (index >= SCAN_BINS) index = SCAN_BINS - 1;
    if (range > AMR_LIDAR_MAX_M) range = AMR_LIDAR_MAX_M;
    if (sweep_started) {
        float ccw_deg = 360.0f - degrees;
        int b36;
        if (ccw_deg >= 360.0f) ccw_deg -= 360.0f;
        b36 = (int)((ccw_deg + 5.0f) * 0.1f);
        if (b36 < 0 || b36 >= 36) b36 = 0;
        keep_closer(&sweep_rays36[b36], range);
        amr_clearance_observe(&sweep_in_progress, -degrees * 0.017453293f, range);
        sweep_has_return = true;
    }
    current = scan_range[index];
    if (current == 0.0f || range < current) scan_range[index] = range;
}

static int take_scan(AmrScanPoint *out)
{
    int count = 0;
    for (int i = 0; i < SCAN_BINS; ++i) {
        float range = scan_range[i];
        if (range > 0.0f) {
            float degrees = (i + 0.5f) * (360.0f / SCAN_BINS);
            /* The unit reports angles clockwise positive; the rest of the stack
               (map, ICP, planner) uses the CCW-positive robot frame. */
            out[count].angle_rad = amr_wrap_pi(-degrees * 0.017453293f);
            out[count].range_m = range;
            ++count;
            scan_range[i] = 0.0f;
        }
    }
    return count;
}

static AmrPose odom_pose = { 0.35f, 1.05f, 0.0f };
static float theta_prev;
static float theta_ref;
static uint32_t imu_seen_samples, lidar_seen_bytes;
static uint32_t imu_alive_at, lidar_alive_at;

static uint32_t map_tick_at;
static AmrScanPoint map_pend[AMR_SCAN_MAX];
static int map_pend_n, map_pend_i;
static float map_px, map_py, map_pth;

static void drive_resync(void)
{
    uint32_t now = HAL_GetTick();
    int32_t l, r;

    amr_motor_read(&l, &r);
    drive_last_ms = now;
    imu_due = now + IMU_PERIOD_MS;
    theta_prev = amr_wrap_pi(imu_theta - theta_ref);
    odom_pose.theta = theta_prev;
    nav_cmd = (AmrCmd){ 0.0f, 0.0f };
    nav_yaw_trim = 0.0f;
    nav_v_ramp = 0.0f;
}

static void drive_sample(uint32_t now)
{
    int32_t left_counts, right_counts;
    uint32_t elapsed = now - drive_last_ms;
    float dt, dl, dr, distance, rel, dth, mid_theta;
    AmrCmd cmd;

    if (elapsed < DRIVE_MS) return;
    drive_last_ms = now;
    dt = (float)elapsed / 1000.0f;
    if (dt < 0.005f) dt = 0.005f;

    amr_motor_read(&left_counts, &right_counts);
    wheels_still = (left_counts == 0 && right_counts == 0);
    dl = (float)left_counts / AMR_LEFT_COUNTS_PER_M;
    dr = (float)right_counts / AMR_RIGHT_COUNTS_PER_M;
    dbg_dl_sum += dl;
    dbg_dr_sum += dr;
    distance = 0.5f * (dl + dr);
    rel = amr_wrap_pi(imu_theta - theta_ref);
    dth = amr_wrap_pi(rel - theta_prev);
    mid_theta = theta_prev + 0.5f * dth;
    odom_pose.x += distance * cosf(mid_theta);
    odom_pose.y += distance * sinf(mid_theta);
    odom_pose.theta = rel;
    theta_prev = rel;

    if (!started || navigation_paused || amr_estop_latched() ||
        mission.state == AMR_STATE_DONE || mission.state == AMR_STATE_FAULT ||
        (amr_fault_bits() & (AMR_FAULT_IMU | AMR_FAULT_LIDAR)) != 0u ||
        !recent_sweep(now)) {
        if (started && !recent_sweep(now)) ++dbg_scan_ms;
        mission.last_cmd = (AmrCmd){ 0.0f, 0.0f };
        nav_v_ramp = 0.0f;
        amr_motor_hold();
        return;
    }

    cmd = nav_cmd;
    if (cmd.v > 0.0f && !forward_clear()) {
        ++dbg_reb_ms;
        cmd.v = 0.0f;
        nav_cmd.v = 0.0f;
        nav_v_ramp = 0.0f;
    }
    if (cmd.v == 0.0f && cmd.w == 0.0f) {
        mission.last_cmd = cmd;
        nav_v_ramp = 0.0f;
        amr_motor_hold();
        return;
    }
    if (cmd.v > nav_v_ramp) {
        nav_v_ramp += 2.40f * dt;
        if (nav_v_ramp > cmd.v) nav_v_ramp = cmd.v;
        cmd.v = nav_v_ramp;
    } else {
        nav_v_ramp = cmd.v;
    }

    cmd = amr_navigation_feedback_step(cmd, dth / dt, dt, &nav_yaw_trim);
    mission.last_cmd = cmd;
    {
        float left = cmd.v - cmd.w * AMR_WHEEL_BASE_M * 0.5f;
        float right = cmd.v + cmd.w * AMR_WHEEL_BASE_M * 0.5f;
        float cap = AMR_MAX_WHEEL_MPS * amr_knob_scale();
        left = amr_clampf(left, -cap, cap);
        right = amr_clampf(right, -cap, cap);
        amr_motor_set_dt(left, right, dl / dt, dr / dt, dt);
    }
}

static void service_sensors(uint32_t now)
{
    amr_wdg_kick();
    amr_safety_step(now);
    if (amr_estop_latched()) {
        started = false;
        nav_cmd = (AmrCmd){ 0.0f, 0.0f };
        nav_yaw_trim = 0.0f;
        amr_motor_hold();
    }
    if (!imu_configured) {
        if ((int32_t)(now - imu_resume_at) >= 0) imu_step();
    } else if ((int32_t)(now - imu_due) >= 0) {
        imu_due = now + IMU_PERIOD_MS;
        imu_step();
    }
    amr_lidar_poll(lidar_point, NULL);
    drive_sample(HAL_GetTick());
}

static void navigation_service(bool planning)
{
    static uint32_t sampled_at;
    uint32_t now = HAL_GetTick();
    if (!started) return;
    if (planning) {
        if (forward_clear() && mission.dbg_front > 0.40f &&
            nav_cmd.v > 0.05f && amr_absf(nav_cmd.w) < 0.65f) {
            if (nav_cmd.v > 0.26f) nav_cmd.v = 0.26f;
            nav_cmd.w = amr_clampf(nav_cmd.w, -0.35f, 0.35f);
            navigation_paused = false;
        } else {
            amr_motor_hold();
            nav_cmd = (AmrCmd){ 0.0f, 0.0f };
            mission.last_cmd = nav_cmd;
            nav_v_ramp = 0.0f;
            navigation_paused = true;
        }
    } else if ((uint32_t)(now - sampled_at) < 5u) {
        return;
    }
    sampled_at = now;
    service_sensors(now);
}

/* Fold the current sweep into the map incrementally so ray-casting never stalls
   the 10 ms wheel and heading control loop. */
static void map_tick(void)
{
    int slice;
    uint32_t now = HAL_GetTick();

    if (map_pend_i >= map_pend_n && (uint32_t)(now - map_tick_at) >= 100u) {
        const AmrPose *pose = started ? &mission.pose : &odom_pose;
        map_tick_at = now;
        map_pend_n = take_scan(map_pend);
        map_pend_i = 0;
        map_px = pose->x;
        map_py = pose->y;
        map_pth = pose->theta;
        if (!started) {
            amr_mission_set_odom(&mission, &odom_pose);
            if (map_pend_n > 0) mission.map_updates++;
        }
    }
    if (map_pend_i >= map_pend_n) return;

    slice = map_pend_n - map_pend_i;
    if (slice > 20) slice = 20;
    {
        uint32_t t0 = HAL_GetTick();
        amr_map_integrate_scan(&mission.map, map_px, map_py, map_pth, map_pend + map_pend_i,
                               slice);
        {
            uint32_t d = HAL_GetTick() - t0;
            if (d > dbg_int_ms) dbg_int_ms = d;
            dbg_map_ms = d;
        }
    }
    map_pend_i += slice;
}

static void control_step(float dt)
{
    static bool previous_button;
    AmrClearance clearance;
    const AmrClearance *sweep;
    bool button = amr_button_down();
    AmrCmd cmd;

    if (amr_estop_latched()) {
        started = false;
        previous_button = button;
        nav_cmd = (AmrCmd){ 0.0f, 0.0f };
        nav_yaw_trim = 0.0f;
        amr_motor_hold();
        amr_mission_set_odom(&mission, &odom_pose);
        return;
    }
    /* Stop before planning again if a navigation sensor has gone offline. */
    if (started && (amr_fault_bits() & (AMR_FAULT_IMU | AMR_FAULT_LIDAR)) != 0u) {
        started = false;
        previous_button = button;
        nav_cmd = (AmrCmd){ 0.0f, 0.0f };
        nav_yaw_trim = 0.0f;
        amr_motor_hold();
        amr_mission_set_odom(&mission, &odom_pose);
        return;
    }
    if (button && !previous_button) {
        started = !started;
        if (!started) {
            nav_cmd = (AmrCmd){ 0.0f, 0.0f };
            nav_yaw_trim = 0.0f;
        }
    }
    previous_button = button;

    if (!started) {
        nav_cmd = (AmrCmd){ 0.0f, 0.0f };
        amr_motor_hold();
        amr_mission_set_odom(&mission, &odom_pose);
        return;
    }

    amr_mission_set_odom(&mission, &odom_pose);
    sweep = live_clearance(HAL_GetTick(), &clearance) ? &clearance : NULL;
    if (!sweep || (nav_cmd.v > 0.0f && !forward_clear())) {
        nav_cmd.v = 0.0f;
        if (!sweep) nav_cmd.w = 0.0f;
        amr_motor_hold();
    }
    navigation_paused = false;
    cmd = amr_mission_step_with_clearance(&mission, NULL, 0, sweep, dt);

    /* Re-read encoder motion and the serviced gyro on the next control tick
     * before driving a newly computed route. Emergency stops take precedence. */
    if (navigation_paused || !started || !recent_sweep(HAL_GetTick())) {
        cmd = (AmrCmd){ 0.0f, 0.0f };
        mission.last_cmd = cmd;
        navigation_paused = false;
    } else if (cmd.v > 0.0f && !forward_clear()) {
        cmd.v = 0.0f;
        mission.last_cmd.v = 0.0f;
    }

    nav_cmd = cmd;
    if (mission.state == AMR_STATE_DONE || mission.state == AMR_STATE_FAULT) {
        nav_cmd = (AmrCmd){ 0.0f, 0.0f };
        nav_yaw_trim = 0.0f;
        amr_motor_hold();
    }
}

static void bench_drive(float metres)
{
    float target = amr_absf(metres);
    float sign = (metres < 0.0f) ? -1.0f : 1.0f;
    float travelled = 0.0f;
    float speed = AMR_BENCH_SPEED_MPS;
    float start_theta = imu_theta;
    uint32_t started_at = HAL_GetTick();
    uint32_t last_tick = started_at;
    float left_total = 0.0f, right_total = 0.0f;
    float heading_i = AMR_BENCH_TRIM_RATE * speed;
    int32_t left_counts, right_counts;

    while (travelled < target) {
        uint32_t tick = HAL_GetTick();
        float dl, dr, step, err, w, left, right, dt, limit, rel;

        if (amr_estop_latched()) break;
        amr_wdg_kick();
        amr_lidar_poll(lidar_point, NULL);
        map_tick();
        imu_step();
        amr_motor_read(&left_counts, &right_counts);
        dl = (float)left_counts / AMR_LEFT_COUNTS_PER_M;
        dr = (float)right_counts / AMR_RIGHT_COUNTS_PER_M;
        left_total += dl;
        right_total += dr;
        step = 0.5f * (dl + dr);
        travelled += step * sign;
        rel = amr_wrap_pi(imu_theta - theta_ref);
        odom_pose.x += step * cosf(rel);
        odom_pose.y += step * sinf(rel);
        odom_pose.theta = rel;
        theta_prev = rel;
        if ((HAL_GetTick() - started_at) > 12000u) break;
        dt = (tick - last_tick) / 1000.0f;
        last_tick = tick;
        if (dt < 0.005f) dt = 0.005f;
        if (dt > 0.060f) dt = 0.060f;
        err = amr_wrap_pi(start_theta - imu_theta);
        limit = 0.25f * speed / (0.5f * AMR_WHEEL_BASE_M);
        heading_i += AMR_BENCH_HEADING_I * err * dt;
        if (heading_i > limit) heading_i = limit;
        if (heading_i < -limit) heading_i = -limit;
        w = AMR_BENCH_HEADING_GAIN * err + heading_i;
        if (w > limit) w = limit;
        if (w < -limit) w = -limit;
        left = sign * speed - w * AMR_WHEEL_BASE_M * 0.5f;
        right = sign * speed + w * AMR_WHEEL_BASE_M * 0.5f;
        amr_motor_set(left, right, dl / dt, dr / dt);
        HAL_Delay(10);
    }
    amr_motor_hold();
    amr_vcp_printf("BENCH fwd=%.3f t=%lu L=%.3f R=%.3f th=%.1f wi=%.2f od=%.2f,%.2f,%.1f\r\n",
                   travelled, (unsigned long)(HAL_GetTick() - started_at), left_total,
                   right_total, amr_wrap_pi(imu_theta - theta_ref) * 57.2958f, heading_i,
                   odom_pose.x, odom_pose.y, odom_pose.theta * 57.2958f);
}

static void bench_turn(float degrees)
{
    float target = amr_absf(degrees) * 0.01745329f * AMR_BENCH_TURN_SCALE;
    float dir = (degrees < 0.0f) ? -1.0f : 1.0f;
    float speed = AMR_BENCH_TURN_SPEED_MPS;
    float w_base = speed / AMR_BENCH_TURN_RADIUS_M;
    float start_theta = imu_theta;
    uint32_t started_at = HAL_GetTick();
    uint32_t last_tick = started_at;
    float turned = 0.0f;
    float theta_prev = imu_theta;
    float w_trim = 0.0f;
    int32_t left_counts, right_counts;

    while (amr_absf(degrees) > 0.1f) {
        uint32_t tick = HAL_GetTick();
        float dl, dr, dt, remain, w, w_meas, taper, left, right, theta_now;

        if (amr_estop_latched()) break;
        amr_wdg_kick();
        amr_lidar_poll(lidar_point, NULL);
        map_tick();
        imu_step();
        theta_now = imu_theta;
        amr_motor_read(&left_counts, &right_counts);
        dl = (float)left_counts / AMR_LEFT_COUNTS_PER_M;
        dr = (float)right_counts / AMR_RIGHT_COUNTS_PER_M;
        dt = (tick - last_tick) / 1000.0f;
        last_tick = tick;
        if (dt < 0.005f) dt = 0.005f;
        if (dt > 0.200f) dt = 0.200f;
        {
            float dth = amr_wrap_pi(theta_now - theta_prev);

            odom_pose.theta = amr_wrap_pi(odom_pose.theta + dth);
            w_meas = dth / dt;
            theta_prev = theta_now;
        }

        turned = amr_wrap_pi(theta_now - start_theta);
        remain = target - dir * turned;
        if (remain <= AMR_BENCH_TURN_TOL) break;
        if ((tick - started_at) > 8000u) break;

        taper = remain / 0.15f;
        if (taper > 1.0f) taper = 1.0f;
        w = dir * w_base;
        if ((tick - started_at) > 250u && dt < 0.080f) {
            w_trim += AMR_BENCH_TURN_RATE_GAIN * (w * taper - w_meas) * dt;
            if (w_trim > 0.40f) w_trim = 0.40f;
            if (w_trim < -0.40f) w_trim = -0.40f;
        }
        w += w_trim;
        if (dir > 0.0f && w < 0.05f) w = 0.05f;
        if (dir < 0.0f && w > -0.05f) w = -0.05f;
        w *= taper;
        if (w > w_base * 2.0f) w = w_base * 2.0f;
        if (w < -w_base * 2.0f) w = -w_base * 2.0f;
        left = speed - w * AMR_WHEEL_BASE_M * 0.5f;
        right = speed + w * AMR_WHEEL_BASE_M * 0.5f;
        if (left < 0.0f) left = 0.0f;
        if (right < 0.0f) right = 0.0f;
        amr_motor_set(left, right, dl / dt, dr / dt);
        HAL_Delay(10);
    }
    amr_motor_hold();
    amr_vcp_printf("TURN cmd=%.0f got=%.1f t=%lu wt=%.2f od=%.0f\r\n", degrees,
                   turned * 57.2958f, (unsigned long)(HAL_GetTick() - started_at), w_trim,
                   odom_pose.theta * 57.2958f);
}

static void bench_course(float metres, float degrees)
{
    float target = amr_absf(metres);
    float sign = (metres < 0.0f) ? -1.0f : 1.0f;
    float speed = AMR_BENCH_SPEED_MPS;
    float start_theta = imu_theta;
    float heading_i = AMR_BENCH_TRIM_RATE * speed;
    float travelled = 0.0f;
    float limit = 0.25f * speed / (0.5f * AMR_WHEEL_BASE_M);
    uint32_t started_at = HAL_GetTick();
    uint32_t last_tick = started_at;
    int32_t left_counts, right_counts;

    while (travelled < target) {
        uint32_t tick = HAL_GetTick();
        float dl, dr, dt, err, w, left, right;

        if (amr_estop_latched() || (tick - started_at) > 12000u) {
            amr_motor_hold();
            return;
        }
        amr_wdg_kick();
        amr_lidar_poll(lidar_point, NULL);
        map_tick();
        imu_step();
        amr_motor_read(&left_counts, &right_counts);
        dl = (float)left_counts / AMR_LEFT_COUNTS_PER_M;
        dr = (float)right_counts / AMR_RIGHT_COUNTS_PER_M;
        travelled += 0.5f * (dl + dr) * sign;
        {
            float stp = 0.5f * (dl + dr) * sign;

            odom_pose.x += stp * cosf(odom_pose.theta);
            odom_pose.y += stp * sinf(odom_pose.theta);
        }
        dt = (tick - last_tick) / 1000.0f;
        last_tick = tick;
        if (dt < 0.005f) dt = 0.005f;
        if (dt > 0.060f) dt = 0.060f;

        err = amr_wrap_pi(start_theta - imu_theta);
        heading_i += AMR_BENCH_HEADING_I * err * dt;
        if (heading_i > limit) heading_i = limit;
        if (heading_i < -limit) heading_i = -limit;
        w = AMR_BENCH_HEADING_GAIN * err + heading_i;
        if (w > limit) w = limit;
        if (w < -limit) w = -limit;
        left = sign * speed - w * AMR_WHEEL_BASE_M * 0.5f;
        right = sign * speed + w * AMR_WHEEL_BASE_M * 0.5f;
        amr_motor_set(left, right, dl / dt, dr / dt);
        HAL_Delay(10);
    }

    {
        float ttarget = amr_absf(degrees) * 0.01745329f * AMR_BENCH_TURN_SCALE;
        float dir = (degrees < 0.0f) ? -1.0f : 1.0f;
        float tspeed = AMR_BENCH_TURN_SPEED_MPS;
        float w_base = tspeed / AMR_BENCH_TURN_RADIUS_M;
        float turn_start = imu_theta;
        float theta_prev = imu_theta;
        float w_trim = 0.0f;
        float turned = 0.0f;
        uint32_t t0 = HAL_GetTick();

        while (amr_absf(degrees) > 0.1f) {
            uint32_t tick = HAL_GetTick();
            float dl, dr, dt, remain, w, w_meas, taper, left, right, theta_now;

            if (amr_estop_latched() || (tick - t0) > 8000u) break;
            amr_wdg_kick();
            amr_lidar_poll(lidar_point, NULL);
            map_tick();
            imu_step();
            theta_now = imu_theta;
            amr_motor_read(&left_counts, &right_counts);
            dl = (float)left_counts / AMR_LEFT_COUNTS_PER_M;
            dr = (float)right_counts / AMR_RIGHT_COUNTS_PER_M;
            dt = (tick - last_tick) / 1000.0f;
            last_tick = tick;
            if (dt < 0.005f) dt = 0.005f;
            if (dt > 0.200f) dt = 0.200f;
            {
                float dth = amr_wrap_pi(theta_now - theta_prev);

                odom_pose.theta = amr_wrap_pi(odom_pose.theta + dth);
                w_meas = dth / dt;
                theta_prev = theta_now;
            }

            turned = amr_wrap_pi(theta_now - turn_start);
            remain = ttarget - dir * turned;
            if (remain <= AMR_BENCH_TURN_TOL) break;

            taper = remain / 0.15f;
            if (taper > 1.0f) taper = 1.0f;
            w = dir * w_base;
            if ((tick - t0) > 250u && dt < 0.080f) {
                w_trim += AMR_BENCH_TURN_RATE_GAIN * (w * taper - w_meas) * dt;
                if (w_trim > 0.40f) w_trim = 0.40f;
                if (w_trim < -0.40f) w_trim = -0.40f;
            }
            w += w_trim;
            if (dir > 0.0f && w < 0.05f) w = 0.05f;
            if (dir < 0.0f && w > -0.05f) w = -0.05f;
            w *= taper;
            if (w > w_base * 2.0f) w = w_base * 2.0f;
            if (w < -w_base * 2.0f) w = -w_base * 2.0f;
            left = tspeed - w * AMR_WHEEL_BASE_M * 0.5f;
            right = tspeed + w * AMR_WHEEL_BASE_M * 0.5f;
            if (left < 0.0f) left = 0.0f;
            if (right < 0.0f) right = 0.0f;
            amr_motor_set(left, right, dl / dt, dr / dt);
            HAL_Delay(10);
        }
        amr_motor_hold();
        amr_vcp_printf("COURSE m=%.2f deg=%.0f got=%.1f t=%lu t2=%lu wt=%.2f pose=%.2f,%.2f,%.0f\r\n",
                       metres, degrees, turned * 57.2958f,
                       (unsigned long)(HAL_GetTick() - started_at),
                       (unsigned long)(HAL_GetTick() - t0), w_trim, odom_pose.x, odom_pose.y,
                       odom_pose.theta * 57.2958f);
    }
}

static void bench_view(void)
{
    AmrScanPoint scan[AMR_SCAN_MAX];
    int count, i, s, b;
    float front = 3.9f, left = 3.9f, right = 3.9f;
    float nearest = 9.9f, near_deg = 0.0f;
    float sect[12];

    for (s = 0; s < 12; ++s) sect[s] = 9.9f;
    for (i = 0; i < 40; ++i) {
        amr_lidar_poll(lidar_point, NULL);
        amr_wdg_kick();
        HAL_Delay(10);
    }
    count = take_scan(scan);
    for (i = 0; i < count; ++i) {
        float a = amr_wrap_pi(scan[i].angle_rad);
        float r = scan[i].range_m;
        float deg = a * 57.2958f;

        b = (int)((deg + 180.0f) / 30.0f);
        if (b < 0) b = 0;
        if (b > 11) b = 11;
        if (r < sect[b]) sect[b] = r;
        if (r < nearest) {
            nearest = r;
            near_deg = deg;
        }
        if (r <= 0.01f || r >= 3.9f) continue;
        if (amr_absf(a) < 0.35f && r < front) front = r;
        if (a > 0.40f && a < 1.50f && r < left) left = r;
        if (a < -0.40f && a > -1.50f && r < right) right = r;
    }
    amr_vcp_printf("VIEW n=%d front=%.2f left=%.2f right=%.2f near=%.2f@%.0f\r\n",
                   count, front, left, right, nearest, near_deg);
    amr_vcp_write("VIEW2");
    for (s = 0; s < 12; ++s) amr_vcp_printf(" %.2f", sect[s]);
    amr_vcp_write("\r\n");
    amr_vcp_printf("FWD clear=%u below_min=%lu\r\n",
                   (unsigned)(recent_sweep(HAL_GetTick()) && forward_clear()),
                   (unsigned long)front_below_min_count);
}

static void bench_pulse(int left_duty, int right_duty, unsigned ms)
{
    unsigned elapsed = 0;

    while (elapsed < ms && !amr_estop_latched()) {
        amr_motor_raw(left_duty, right_duty);
        HAL_Delay(10);
        amr_wdg_kick();
        elapsed += 10;
    }
    amr_motor_raw(0, 0);
}

static void bench_duty(int left_duty, int right_duty, unsigned ms)
{
    int32_t left, right;
    float dl, dr;

    amr_motor_read(&left, &right);
    bench_pulse(left_duty, right_duty, ms);
    HAL_Delay(60);
    amr_motor_read(&left, &right);
    dl = (float)left / AMR_LEFT_COUNTS_PER_M;
    dr = (float)right / AMR_RIGHT_COUNTS_PER_M;
    amr_vcp_printf("PULSE l=%d r=%d ms=%u dL=%.3f dR=%.3f\r\n",
                   left_duty, right_duty, ms, dl, dr);
}

static void bench_cal(void)
{
    int32_t left, right;

    amr_motor_read(&left, &right);
    bench_pulse(600, 0, 400);
    amr_motor_read(&left, &right);
    amr_vcp_printf("CAL L+ d=%ld\r\n", (long)left);
    HAL_Delay(400);

    amr_motor_read(&left, &right);
    bench_pulse(-600, 0, 400);
    amr_motor_read(&left, &right);
    amr_vcp_printf("CAL L- d=%ld\r\n", (long)left);
    HAL_Delay(400);

    amr_motor_read(&left, &right);
    bench_pulse(0, 600, 400);
    amr_motor_read(&left, &right);
    amr_vcp_printf("CAL R+ d=%ld\r\n", (long)right);
    HAL_Delay(400);

    amr_motor_read(&left, &right);
    bench_pulse(0, -600, 400);
    amr_motor_read(&left, &right);
    amr_vcp_printf("CAL R- d=%ld\r\n", (long)right);
    HAL_Delay(300);

    amr_motor_hold();
    amr_vcp_printf("CAL th=%.3f\r\n", imu_theta);
}

static void report(void)
{
    AmrPose pose = mission.pose;
    static uint16_t last_faults;
    uint16_t faults = amr_fault_bits();
    int gcx = 0;
    int gcy = 0;
    int glo = 0;

    if (amr_map_xy_to_cell(mission.goal.x, mission.goal.y, &gcx, &gcy)) {
        glo = (int)mission.map.lo[gcy * AMR_MAP_W + gcx];
    }

    if (faults != last_faults) {
        amr_vcp_printf("FAULT fs=0x%02x was=0x%02x es=%s\r\n", faults, last_faults,
                       amr_estop_source());
        last_faults = faults;
    }

    amr_vcp_printf("AMR st=%s run=%d pose=%.2f,%.2f,%.2f icp=%d map=%u path=%u "
                   "np=%.1f diag=%d front=%.2f left=%.2f right=%.2f "
                   "glo=%d gd=%u "
                   "scan=%lu "
                   "cmd=%.2f,%.2f imu=%lu/%lu gz=%.1f gpk=%.1f bad=%lu lid=%lu/%lu/%lu gaps=%lu flt=%lu rty=%lu "
                   "fs=0x%02x knob=%u/%u es=%d e1=%d hz=%lu oz=%lu iz=%lu sk=%lu mp=%lu rb=%lu "
                   "wd=%.3f,%.3f rst=%s\r\n",
                   amr_state_name(mission.state), started ? 1 : 0,
                   pose.x, pose.y, pose.theta, mission.icp.valid ? 1 : 0,
                   amr_map_occupied_count(&mission.map), mission.path.count,
                   mission.no_path_timer, amr_plan_diag,
                   mission.dbg_front, mission.dbg_left, mission.dbg_right,
                   glo, (unsigned)amr_map_xy_dist(&mission.map, mission.goal.x, mission.goal.y),
                   (unsigned long)amr_lidar_stats.valid,
                   mission.last_cmd.v, mission.last_cmd.w,
                   (unsigned long)imu_samples, (unsigned long)imu_errors,
                   imu_gz_dps, imu_gz_peak, (unsigned long)imu_bad,
                   (unsigned long)amr_lidar_stats.bytes,
                   (unsigned long)amr_lidar_stats.scans,
                   (unsigned long)amr_lidar_stats.bad,
                   (unsigned long)amr_lidar_stats.gaps,
                   (unsigned long)amr_lidar_stats.faults,
                   (unsigned long)amr_lidar_stats.restarts,
                   faults, amr_knob_raw(), amr_knob_permille(),
                   amr_estop_latched() ? 1 : 0, amr_estop_ext_present() ? 1 : 0,
                   (unsigned long)(dbg_loops - dbg_loops_last),
                   (unsigned long)dbg_oled_ms, (unsigned long)dbg_int_ms,
                   (unsigned long)dbg_scan_ms, (unsigned long)dbg_map_ms,
                   (unsigned long)dbg_reb_ms,
                   dbg_dl_sum - dbg_dl_last, dbg_dr_sum - dbg_dr_last,
                   amr_reset_cause());
    dbg_dl_last = dbg_dl_sum;
    dbg_dr_last = dbg_dr_sum;
    dbg_loops_last = dbg_loops;
    dbg_oled_ms = 0;
    dbg_int_ms = 0;
    dbg_scan_ms = 0;
    dbg_map_ms = 0;
    dbg_reb_ms = 0;
    imu_gz_peak = 0.0f;
}

static void oled_status(void)
{
    if (!amr_oled_present()) return;
    amr_oled_text(0, "EBU6470U AMR");
    amr_oled_text(1, amr_state_name(mission.state));
    amr_oled_value(2, "X ", mission.pose.x, 2);
    amr_oled_value(3, "Y ", mission.pose.y, 2);
    amr_oled_value(4, "H ", mission.pose.theta, 2);
    amr_oled_value(5, "LID ", (float)amr_lidar_stats.scans, 0);
    amr_oled_value(6, "MAP ", (float)amr_map_occupied_count(&mission.map), 0);
    if (amr_estop_latched()) {
        amr_oled_text(7, "ESTOP  X=CLR");
    } else if (amr_fault_bits() != 0u) {
        amr_oled_text(7, "FAULT  SEE VCP");
    } else {
        amr_oled_text(7, started ? "RUN  BT:GO/X" : "IDLE BT:S/E/GO");
    }
    oled_flush_left = 8u;
}

/* Re-seat the run at a new start cell, keeping the arena frame. */
static void mission_restart(float sx, float sy, float gx, float gy)
{
    AmrPose start = { sx, sy, 0.0f };
    AmrPose goal = { gx, gy, 0.0f };

    /* If the rover is seated motionless when S x y arrives, snap out any
     * gyro bias polluted while carrying the robot during power-on. */
    if (imu_configured && wheels_still && amr_absf(imu.gyro_dps[2]) < 5.0f) {
        imu.bias_dps = imu.gyro_dps[2];
        imu_gz_dps = 0.0f;
    }
    amr_mission_init(&mission, &start, &goal);
    theta_ref = imu_theta;
    odom_pose.x = sx;
    odom_pose.y = sy;
    odom_pose.theta = 0.0f;
    theta_prev = 0.0f;
    map_pend_n = 0;
    map_pend_i = 0;
    navigation_paused = false;
    started = false;
    amr_motor_hold();
    drive_resync();
}

int main(void)
{
    uint32_t control_due, report_due, oled_due, last_control;
    float goal_x = GOAL_X;
    float goal_y = GOAL_Y;

    block4_motor_hold_low();
    amr_vcp_init();
    amr_vcp_write("\r\nEBU6470U AMR\r\n");

    SystemCoreClockUpdate();
    if (SystemCoreClock != CORE_HZ) panic("CLK\r\n");
    if (HAL_Init() != HAL_OK) panic("HAL\r\n");
    amr_micros_init();
    if (!amr_i2c_init()) panic("I2C\r\n");
    if (!amr_lidar_init()) panic("LIDAR\r\n");
    amr_motor_init();
    amr_bt_init();
    amr_cmd_init_vcp();
    (void)amr_oled_init();
    amr_knob_init();
    amr_safety_init();

    mission_restart(START_X, START_Y, goal_x, goal_y);
    if (!amr_lidar_start()) panic("C1\r\n");

    imu_alive_at = HAL_GetTick();
    lidar_alive_at = imu_alive_at;
    amr_wdg_start();
    amr_vcp_printf("RST %s\r\n", amr_reset_cause());
    amr_vcp_write("READY: G\r\n");
    imu_due = HAL_GetTick();
    drive_last_ms = imu_due;
    control_due = imu_due;
    report_due = imu_due;
    oled_due = imu_due;
    last_control = imu_due;
    amr_set_work_service(navigation_service);

    for (;;) {
        uint32_t now = HAL_GetTick();
        float cx = 0.0f, cy = 0.0f;

        amr_knob_step(now);
        service_sensors(now);

        if ((uint32_t)imu_samples != imu_seen_samples) {
            imu_seen_samples = imu_samples;
            imu_alive_at = now;
        }
        if (amr_lidar_stats.bytes != lidar_seen_bytes) {
            lidar_seen_bytes = amr_lidar_stats.bytes;
            lidar_alive_at = now;
        }
        amr_safety_health((uint32_t)(now - imu_alive_at) < 500u,
                          (uint32_t)(now - lidar_alive_at) < 3000u,
                          mission.state == AMR_STATE_FAULT,
                          amr_knob_errors() == 0u);

        switch (amr_bt_poll(&cx, &cy)) {
        case AMR_BT_GO:
            if (amr_estop_latched()) {
                amr_vcp_write("ESTOP: X\r\n");
                break;
            }
            started = true;
            amr_vcp_write("BT: GO\r\n");
            break;
        case AMR_BT_STOP:
            started = false;
            nav_cmd = (AmrCmd){ 0.0f, 0.0f };
            nav_yaw_trim = 0.0f;
            amr_motor_hold();
            if (amr_estop_latched()) {
                amr_estop_clear();
                amr_vcp_write("BT: STOP, cleared\r\n");
            } else {
                amr_vcp_write("BT: STOP\r\n");
            }
            break;
        case AMR_BT_RESET:
            mission_restart(odom_pose.x, odom_pose.y, goal_x, goal_y);
            amr_vcp_write("BT: RESET\r\n");
            break;
        case AMR_BT_SET_START:
            mission_restart(cx, cy, goal_x, goal_y);
            amr_vcp_printf("BT: START %.2f,%.2f\r\n", cx, cy);
            break;
        case AMR_BT_SET_GOAL:
            goal_x = cx;
            goal_y = cy;
            started = false;
            nav_cmd = (AmrCmd){ 0.0f, 0.0f };
            nav_yaw_trim = 0.0f;
            amr_motor_hold();
            odom_pose = mission.pose;
            theta_ref = amr_wrap_pi(imu_theta - mission.pose.theta);
            theta_prev = mission.pose.theta;
            mission.odom = mission.pose;
            mission.last_odom = mission.pose;
            amr_mission_set_goal(&mission, goal_x, goal_y);
            amr_vcp_printf("BT: GOAL %.2f,%.2f\r\n", cx, cy);
            break;
        case AMR_BT_FORWARD:
            started = false;
            amr_vcp_printf("BT: FORWARD %.3f\r\n", cx);
            bench_active = true;
            bench_drive(cx);
            bench_active = false;
            drive_resync();
            break;
        case AMR_BT_TURN:
            started = false;
            amr_vcp_printf("BT: TURN %.0f\r\n", cx);
            bench_active = true;
            bench_turn(cx);
            bench_active = false;
            drive_resync();
            break;
        case AMR_BT_COURSE:
            started = false;
            amr_vcp_printf("BT: COURSE %.2f %.0f\r\n", cx, cy);
            bench_active = true;
            bench_course(cx, cy);
            bench_active = false;
            drive_resync();
            break;
        case AMR_BT_VIEW:
            amr_vcp_write("BT: VIEW\r\n");
            bench_view();
            drive_resync();
            break;
        case AMR_BT_CAL:
            started = false;
            amr_vcp_write("BT: CAL\r\n");
            bench_cal();
            drive_resync();
            break;
        case AMR_BT_PULSE:
            started = false;
            bench_duty((int)cx, (int)cy, 1200);
            drive_resync();
            break;
        case AMR_BT_KNOB:
            amr_knob_set_enabled(!amr_knob_enabled());
            amr_vcp_printf("BT: KNOB %s raw=%u permille=%u\r\n",
                           amr_knob_enabled() ? "on" : "off",
                           amr_knob_raw(), amr_knob_permille());
            break;
        case AMR_BT_DUMP:
            dump_mirror = amr_bt_mirror();
            amr_bt_set_mirror(false);
            dump_row = 0;
            amr_vcp_printf("MAP %d %d %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f\r\n", AMR_MAP_W, AMR_MAP_H,
                           (double)AMR_MAP_OX, (double)AMR_MAP_OY, (double)AMR_MAP_RES,
                           (double)mission.goal.x, (double)mission.goal.y,
                           (double)mission.pose.x, (double)mission.pose.y,
                           (double)mission.pose.theta);
            break;
        case AMR_BT_MAPBT:
            bt_map_row = 0;
            amr_vcp_printf("MB %d x=%.2f y=%.2f th=%.1f res=%.2f\r\n", BT_MAP_N,
                           (double)odom_pose.x, (double)odom_pose.y,
                           (double)(odom_pose.theta * 57.2958f), (double)AMR_MAP_RES);
            break;
        case AMR_BT_QPUSH:
            if (path_n < PATH_MAX) {
                float metres = 0.0f;
                float degrees = 0.0f;

                if ((int)cy == 0) {
                    metres = cx;
                } else if ((int)cy == 1) {
                    degrees = cx;
                } else {
                    degrees = -cx;
                }
                path_m[path_n] = metres;
                path_d[path_n] = degrees;
                ++path_n;
                amr_vcp_printf("BT: Q%d m=%.2f d=%.0f\r\n", path_n, (double)metres,
                               (double)degrees);
            } else {
                amr_vcp_printf("BT: Q full\r\n");
            }
            break;
        case AMR_BT_QCLEAR:
            path_n = 0;
            amr_vcp_printf("BT: Q clear\r\n");
            break;
        case AMR_BT_QRUN:
            amr_vcp_printf("BT: Q run n=%d\r\n", path_n);
            bench_active = true;
            for (int i = 0; i < path_n; ++i) {
                if (amr_estop_latched()) break;
                bench_course(path_m[i], path_d[i]);
            }
            bench_active = false;
            amr_motor_hold();
            drive_resync();
            amr_vcp_printf("BT: Q done pose=%.2f,%.2f,%.1f\r\n", (double)odom_pose.x,
                           (double)odom_pose.y, (double)(odom_pose.theta * 57.2958f));
            break;
        default:
            break;
        }

        if (dump_row >= 0) {
            int burst = started ? 1 : 6;
            while (burst-- > 0 && dump_row >= 0) {
                char row[AMR_MAP_W + 6];
                int n = 3;
                row[0] = "0123456789abcdef"[(unsigned)dump_row >> 4];
                row[1] = "0123456789abcdef"[(unsigned)dump_row & 15u];
                row[2] = ' ';
                for (int x = 0; x < AMR_MAP_W; ++x) {
                    int8_t v = mission.map.lo[dump_row * AMR_MAP_W + x];
                    row[n++] = (v > AMR_LO_OCCUPIED) ? '#' : ((v < -5) ? '.' : ' ');
                }
                row[n++] = '\r';
                row[n++] = '\n';
                row[n] = 0;
                amr_vcp_write(row);
                if (++dump_row >= AMR_MAP_H) {
                    dump_row = -1;
                    amr_bt_set_mirror(dump_mirror);
                }
            }
        }

        if (bt_map_row >= 0 && amr_bt_tx_free() > 48u) {
            /* 10 cm survey map over Bluetooth: one row per loop pass, only walls. */
            char row[BT_MAP_N + 6];
            int n = 0;
            int y = BT_MAP_N - 1 - bt_map_row;

            row[n++] = "0123456789abcdef"[(unsigned)y >> 4];
            row[n++] = "0123456789abcdef"[(unsigned)y & 15u];
            row[n++] = ' ';
            for (int x = 0; x < BT_MAP_N; ++x) {
                int8_t top = -100;
                for (int dy = 0; dy < 2; ++dy) {
                    for (int dx = 0; dx < 2; ++dx) {
                        int8_t v = mission.map.lo[(y * 2 + dy) * AMR_MAP_W + x * 2 + dx];
                        if (v > top) top = v;
                    }
                }
                row[n++] = (top > AMR_LO_OCCUPIED) ? '#' : ' ';
            }
            row[n++] = '\r';
            row[n++] = '\n';
            row[n] = 0;
            amr_bt_write_async(row);
            if (++bt_map_row >= BT_MAP_N) bt_map_row = -1;
        }

        now = HAL_GetTick();
        service_sensors(now);
        map_tick();

        if ((int32_t)(now - control_due) >= 0) {
            float dt = (now - last_control) / 1000.0f;
            control_due = now + CONTROL_MS;
            last_control = now;
            if (dt < 0.005f) dt = 0.005f;
            control_step(dt);
        }

        if ((int32_t)(now - report_due) >= 0) {
            report_due += REPORT_MS;
            report();
        }

        {
            static uint32_t rays_due;
            if (sweep_available && bt_map_row < 0 && dump_row < 0 &&
                (int32_t)(now - rays_due) >= 0) {
                rays_due = now + 280u;
                if (amr_bt_tx_free() > 160u) {
                    static const char hex[] = "0123456789abcdef";
                    char lbuf[80];
                    int p = 0;
                    lbuf[p++] = 'L';
                    lbuf[p++] = ' ';
                    for (int k = 0; k < 36; ++k) {
                        float r = done_rays36[k];
                        unsigned v = 255u;
                        if (r > 0.01f && r < 3.95f) {
                            int q = (int)(r * (254.0f / 3.95f) + 0.5f);
                            if (q < 0) q = 0;
                            if (q > 254) q = 254;
                            v = (unsigned)q;
                        }
                        lbuf[p++] = hex[(v >> 4) & 15u];
                        lbuf[p++] = hex[v & 15u];
                    }
                    lbuf[p++] = '\r';
                    lbuf[p++] = '\n';
                    lbuf[p] = 0;
                    amr_bt_write_async(lbuf);
                }
            }
        }

        if ((int32_t)(now - oled_due) >= 0) {
            oled_due += started ? 1000u : 250u;
            oled_status();
        }

        if (oled_flush_left > 0u) {
            uint32_t t_o0 = HAL_GetTick();
            amr_oled_flush();
            --oled_flush_left;
            {
                uint32_t d = HAL_GetTick() - t_o0;
                if (d > dbg_oled_ms) dbg_oled_ms = d;
            }
        }
        dbg_loops++;
    }
}
