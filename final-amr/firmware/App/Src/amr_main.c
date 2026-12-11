#include "amr_board.h"
#include "amr_bt.h"
#include "amr_config.h"
#include "amr_i2c.h"
#include "amr_knob.h"
#include "amr_lidar.h"
#include "amr_oled.h"
#include "amr_rtos.h"
#include "amr_safety.h"
#include "imu_heading.h"
#include "lidar_scan.h"
#include "mission.h"
#include "motor_startup.h"
#include "sensor_time.h"

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#include "stm32f4xx_hal.h"

#include <math.h>
#include <string.h>

enum {
    CORE_HZ = 16000000,
    IMU_ADDRESS = 0x68,
    IMU_PERIOD_MS = 10,
    SENSOR_MS = 5,
    DRIVE_MS = 10,
    COMM_MS = 10,
    CONTROL_MS = 20,
    REPORT_MS = 1000,
    SCAN_BINS = 240,
    KNOB_BENCH_HEARTBEAT_MS = 1200,
    KNOB_BENCH_MIN_DUTY = 250,
    KNOB_BENCH_MAX_DUTY = 550
};

/* Task priorities (0 = Idle, 7 = Max) and stack depths (in 32-bit words). */
enum {
    PRIO_DISPLAY     = 1,
    PRIO_NAV         = 2,
    PRIO_COMM        = 3,
    PRIO_SENSOR      = 4,
    PRIO_SAFETY_CTRL = 5,

    STACK_DISPLAY     = 256,
    STACK_NAV         = 768,
    STACK_COMM        = 512,
    STACK_SENSOR      = 384,
    STACK_SAFETY_CTRL = 384
};

static volatile uint32_t dbg_loops;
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

/* FreeRTOS primitives and task handles. */
static QueueHandle_t xCmdQueue;
static QueueHandle_t xNavCmdQueue;
static QueueHandle_t xScanQueue;
static SemaphoreHandle_t xI2cMutex;
static SemaphoreHandle_t xStateMutex;
static SemaphoreHandle_t xVcpMutex;
static SemaphoreHandle_t xScanMutex;

static TaskHandle_t xSafetyTaskHandle;
static TaskHandle_t xSensorTaskHandle;
static TaskHandle_t xCommTaskHandle;
static TaskHandle_t xNavTaskHandle;
static TaskHandle_t xDisplayTaskHandle;

static AmrRtosStats rtos_stats;
static volatile uint32_t estop_isr_us;
static volatile bool urgent_stop_requested;
static volatile bool rtos_info_requested;

/* Nav-owned mission & map buffers. */
static AmrMission mission;
#define BT_MAP_N (AMR_MAP_W / 2)
static int8_t dump_map_lo[AMR_MAP_W * AMR_MAP_H];
static AmrPose dump_pose;
static AmrPose dump_goal;

/* Sensor/sweep state shared via atomic critical sections or xScanMutex. */
static volatile float scan_range[SCAN_BINS];
static float sweep_scan_in_progress[SCAN_BINS];
static AmrScanPoint completed_scan[SCAN_BINS];
static int completed_scan_n;
static uint32_t completed_scan_seq;
static uint32_t completed_sweep_started_at;
static AmrPose sweep_start_odom;
static AmrPose sweep_end_odom;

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
static bool lidar_cut;
static uint32_t front_sample_at;
static uint32_t front_obstacle_at;
static uint32_t front_below_min_count;
static uint8_t front_obstacle_hits;
static bool front_sample_seen;
static bool front_obstacle_seen;

/* Shared telemetry snapshot updated by NavTask for CommTask & DisplayTask. */
typedef struct {
    AmrPose pose;
    AmrPose goal;
    AmrState state;
    AmrIcpResult icp;
    AmrCmd last_cmd;
    uint16_t map_occ;
    uint16_t path_count;
    float no_path_timer;
    float dbg_front;
    float dbg_left;
    float dbg_right;
    int glo;
    uint8_t gd;
    float exit_time;
    float return_time;
    uint32_t icp_attempts;
    uint32_t icp_accepted;
    uint32_t icp_rejected;
    bool mission_fault;
} TelemSnapshot;

static TelemSnapshot telem_snap;

static volatile bool started;
static volatile float imu_theta;
static volatile uint32_t imu_samples, imu_errors, imu_bad;
static float imu_gz_dps, imu_gz_peak;
static ImuHeading imu;
static unsigned imu_pending_config;
static bool imu_configured;
static uint32_t imu_resume_at;
static uint32_t imu_due;
static volatile int dump_row = -1;
static bool dump_mirror;
static volatile int bt_map_row = -1;
static volatile bool navigation_paused;
static AmrCmd nav_cmd;
static uint32_t nav_seq;
static float nav_yaw_trim;
static float nav_v_ramp;
static uint32_t drive_last_ms;
static uint8_t oled_flush_left;
static volatile bool bench_active;
static volatile bool wheels_still = true;
/* A nonnegative duty marks the dedicated, non-navigation demo. */
static volatile int knob_bench_duty = -1;
static volatile uint32_t knob_bench_seen_at;

static AmrPose odom_pose = { 0.35f, 1.05f, 0.0f };
static float theta_prev;
static float theta_ref;
static uint32_t imu_seen_samples, lidar_seen_bytes;
static uint32_t imu_alive_at, lidar_alive_at;

static uint32_t map_tick_at;
static AmrScanPoint map_pend[AMR_SCAN_MAX];
static int map_pend_n, map_pend_i;
static float map_px, map_py, map_pth;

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

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    (void)pcTaskName;
    panic("STKOVF\r\n");
}

void vApplicationMallocFailedHook(void)
{
    panic("MALLOC\r\n");
}

static void vcp_lock_cb(void)
{
    if (xVcpMutex != NULL &&
        xTaskGetSchedulerState() == taskSCHEDULER_RUNNING &&
        !xPortIsInsideInterrupt()) {
        (void)xSemaphoreTake(xVcpMutex, portMAX_DELAY);
    }
}

static void vcp_unlock_cb(void)
{
    if (xVcpMutex != NULL &&
        xTaskGetSchedulerState() == taskSCHEDULER_RUNNING &&
        !xPortIsInsideInterrupt()) {
        (void)xSemaphoreGive(xVcpMutex);
    }
}

static void estop_isr_notify(void)
{
    BaseType_t woken = pdFALSE;
    estop_isr_us = TIM7->CNT;
    if (xSafetyTaskHandle != NULL &&
        xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        vTaskNotifyGiveFromISR(xSafetyTaskHandle, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static AmrPose read_odom_snapshot(void)
{
    AmrPose copy;
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && !xPortIsInsideInterrupt()) {
        taskENTER_CRITICAL();
        copy = odom_pose;
        taskEXIT_CRITICAL();
    } else {
        copy = odom_pose;
    }
    return copy;
}

static void write_odom_snapshot(const AmrPose *p)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && !xPortIsInsideInterrupt()) {
        taskENTER_CRITICAL();
        odom_pose = *p;
        theta_prev = p->theta;
        taskEXIT_CRITICAL();
    } else {
        odom_pose = *p;
        theta_prev = p->theta;
    }
}

static void publish_nav_setpoint(AmrCmd cmd, bool pause, float cap_v)
{
    AmrNavSetpoint sp;
    sp.cmd = cmd;
    sp.seq = ++nav_seq;
    sp.tick_ms = HAL_GetTick();
    sp.replan_pause = pause;
    sp.replan_cap_v = cap_v;
    if (xNavCmdQueue != NULL) {
        (void)xQueueOverwrite(xNavCmdQueue, &sp);
    }
}

static void publish_telem_snapshot(void)
{
    TelemSnapshot snap;
    int gcx = 0, gcy = 0;

    snap.pose = mission.pose;
    snap.goal = mission.goal;
    snap.state = mission.state;
    snap.icp = mission.icp;
    snap.last_cmd = mission.last_cmd;
    snap.map_occ = amr_map_occupied_count(&mission.map);
    snap.path_count = mission.path.count;
    snap.no_path_timer = mission.no_path_timer;
    snap.dbg_front = mission.dbg_front;
    snap.dbg_left = mission.dbg_left;
    snap.dbg_right = mission.dbg_right;
    snap.glo = 0;
    if (amr_map_xy_to_cell(mission.goal.x, mission.goal.y, &gcx, &gcy)) {
        snap.glo = (int)mission.map.lo[gcy * AMR_MAP_W + gcx];
    }
    snap.gd = amr_map_xy_dist(&mission.map, mission.goal.x, mission.goal.y);
    snap.exit_time = mission.exit_time;
    snap.return_time = mission.return_time;
    snap.icp_attempts = mission.icp_attempts;
    snap.icp_accepted = mission.icp_accepted;
    snap.icp_rejected = mission.icp_rejected;
    snap.mission_fault = (mission.state == AMR_STATE_FAULT);

    if (xStateMutex != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        if (xSemaphoreTake(xStateMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
            telem_snap = snap;
            (void)xSemaphoreGive(xStateMutex);
        }
    } else {
        telem_snap = snap;
    }
}

static bool forward_clear(void)
{
    /* Keep obstacle hold crisp while tolerating brief LiDAR sweep jitter. */
    const int32_t sample_window_ms = 320;
    const int32_t obstacle_window_ms = 180;
    uint32_t now = HAL_GetTick();
    bool ok;

    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && !xPortIsInsideInterrupt()) {
        taskENTER_CRITICAL();
        ok = front_sample_seen && (int32_t)(now - front_sample_at) < sample_window_ms &&
             (!front_obstacle_seen || (int32_t)(now - front_obstacle_at) >= obstacle_window_ms);
        taskEXIT_CRITICAL();
    } else {
        ok = front_sample_seen && (int32_t)(now - front_sample_at) < sample_window_ms &&
             (!front_obstacle_seen || (int32_t)(now - front_obstacle_at) >= obstacle_window_ms);
    }
    return ok;
}

static bool recent_sweep(uint32_t now)
{
    bool ok;
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && !xPortIsInsideInterrupt()) {
        taskENTER_CRITICAL();
        ok = sweep_available && (int32_t)(now - sweep_completed_at) < 400;
        taskEXIT_CRITICAL();
    } else {
        ok = sweep_available && (int32_t)(now - sweep_completed_at) < 400;
    }
    return ok;
}

static void keep_closer(float *dst, float src)
{
    if (src > 0.0f && (*dst == 0.0f || src < *dst)) *dst = src;
}

static bool live_clearance(uint32_t now, AmrClearance *out)
{
    bool ok = false;
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && !xPortIsInsideInterrupt()) {
        taskENTER_CRITICAL();
    }
    if (sweep_available && (int32_t)(now - sweep_completed_at) < 400) {
        *out = completed_sweep;
        if (sweep_started && sweep_has_return) {
            for (int i = 0; i < AMR_CLEARANCE_SECTORS; ++i) {
                keep_closer(&out->sectors[i], sweep_in_progress.sectors[i]);
            }
            keep_closer(&out->front, sweep_in_progress.front);
            keep_closer(&out->left, sweep_in_progress.left);
            keep_closer(&out->right, sweep_in_progress.right);
        }
        ok = true;
    }
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && !xPortIsInsideInterrupt()) {
        taskEXIT_CRITICAL();
    }
    return ok;
}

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

    /* Wrap from the end of one revolution to the start of the next. */
    if ((uint32_t)point->angle_q6 + 180u * 64u < previous_scan_angle) {
        if (sweep_started && sweep_has_return && (uint32_t)(now - sweep_started_at) <= 350u) {
            AmrPose odom_now = read_odom_snapshot();
            int n_pts = 0;

            if (xScanMutex != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
                if (xSemaphoreTake(xScanMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
                    for (int i = 0; i < SCAN_BINS; ++i) {
                        float sr = sweep_scan_in_progress[i];
                        if (sr > 0.0f) {
                            float deg = (i + 0.5f) * (360.0f / SCAN_BINS);
                            completed_scan[n_pts].angle_rad = amr_wrap_pi(-deg * 0.017453293f);
                            completed_scan[n_pts].range_m = sr;
                            ++n_pts;
                        }
                    }
                    completed_scan_n = n_pts;
                    completed_sweep_started_at = sweep_started_at;
                    sweep_end_odom = odom_now;
                    ++completed_scan_seq;
                    (void)xSemaphoreGive(xScanMutex);
                }
            }

            taskENTER_CRITICAL();
            completed_sweep = sweep_in_progress;
            memcpy(done_rays36, sweep_rays36, sizeof(done_rays36));
            sweep_completed_at = now;
            sweep_available = true;
            taskEXIT_CRITICAL();

            if (xScanQueue != NULL && n_pts > 0) {
                AmrSweepNotice notice;
                notice.seq = completed_scan_seq;
                notice.started_ms = completed_sweep_started_at;
                notice.completed_ms = now;
                (void)xQueueOverwrite(xScanQueue, &notice);
            }
        }
        memset(&sweep_in_progress, 0, sizeof(sweep_in_progress));
        memset(sweep_rays36, 0, sizeof(sweep_rays36));
        memset(sweep_scan_in_progress, 0, sizeof(sweep_scan_in_progress));
        sweep_has_return = false;
        sweep_started_at = now;
        sweep_start_odom = read_odom_snapshot();
        sweep_started = true;
    }
    previous_scan_angle = point->angle_q6;

    if (range < AMR_LIDAR_MIN_M) {
        if (in_front) ++front_below_min_count;
        return;
    }

    if (in_front) {
        taskENTER_CRITICAL();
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
        taskEXIT_CRITICAL();
    }

    if (index < 0) index = 0;
    if (index >= SCAN_BINS) index = SCAN_BINS - 1;
    if (range > AMR_LIDAR_MAX_M) range = AMR_LIDAR_MAX_M;
    if (sweep_started) {
        float ccw_deg = 360.0f - degrees;
        int b36;
        float sc;
        if (ccw_deg >= 360.0f) ccw_deg -= 360.0f;
        b36 = (int)((ccw_deg + 5.0f) * 0.1f);
        if (b36 < 0 || b36 >= 36) b36 = 0;
        keep_closer(&sweep_rays36[b36], range);
        amr_clearance_observe(&sweep_in_progress, -degrees * 0.017453293f, range);
        sc = sweep_scan_in_progress[index];
        if (sc == 0.0f || range < sc) sweep_scan_in_progress[index] = range;
        sweep_has_return = true;
    }
    taskENTER_CRITICAL();
    current = scan_range[index];
    if (current == 0.0f || range < current) scan_range[index] = range;
    taskEXIT_CRITICAL();
}

static int take_scan(AmrScanPoint *out)
{
    int count = 0;
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && !xPortIsInsideInterrupt()) {
        taskENTER_CRITICAL();
    }
    for (int i = 0; i < SCAN_BINS; ++i) {
        float range = scan_range[i];
        if (range > 0.0f) {
            float degrees = (i + 0.5f) * (360.0f / SCAN_BINS);
            out[count].angle_rad = amr_wrap_pi(-degrees * 0.017453293f);
            out[count].range_m = range;
            ++count;
            scan_range[i] = 0.0f;
        }
    }
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && !xPortIsInsideInterrupt()) {
        taskEXIT_CRITICAL();
    }
    return count;
}

static void drive_resync(void)
{
    uint32_t now = HAL_GetTick();
    int32_t l, r;
    AmrPose p = read_odom_snapshot();

    amr_motor_read(&l, &r);
    drive_last_ms = now;
    imu_due = now + IMU_PERIOD_MS;
    p.theta = amr_wrap_pi(imu_theta - theta_ref);
    write_odom_snapshot(&p);
    nav_cmd = (AmrCmd){ 0.0f, 0.0f };
    nav_yaw_trim = 0.0f;
    nav_v_ramp = 0.0f;
    publish_nav_setpoint(nav_cmd, false, 0.0f);
}

static void knob_bench_stop(void)
{
    knob_bench_duty = -1;
    amr_motor_hold();
    amr_vcp_write("BT: BENCH OFF\r\n");
}

static void drive_sample(uint32_t now)
{
    int32_t left_counts, right_counts;
    uint32_t elapsed = now - drive_last_ms;
    float dt, dl, dr, distance, rel, dth, mid_theta;
    AmrCmd cmd;
    AmrNavSetpoint sp = { { 0.0f, 0.0f }, 0u, 0u, false, 0.0f };
    bool hold_motor = true;
    bool sensor_fault;

    if (elapsed < DRIVE_MS) return;
    drive_last_ms = now;
    amr_rtos_stats_record_ctrl_dt(&rtos_stats, elapsed);

    dt = (float)elapsed / 1000.0f;
    if (dt < 0.005f) dt = 0.005f;

    amr_motor_read(&left_counts, &right_counts);
    wheels_still = (left_counts == 0 && right_counts == 0);
    dl = (float)left_counts / AMR_LEFT_COUNTS_PER_M;
    dr = (float)right_counts / AMR_RIGHT_COUNTS_PER_M;
    dbg_dl_sum += dl;
    dbg_dr_sum += dr;

    if (knob_bench_duty >= 0) {
        if (amr_estop_latched() || amr_knob_errors() ||
            (uint32_t)(now - knob_bench_seen_at) >= KNOB_BENCH_HEARTBEAT_MS) {
            knob_bench_stop();
        } else {
            int level = amr_knob_raw() <= 82u ? 0 : amr_knob_permille();
            knob_bench_duty = level == 0 ? 0 : KNOB_BENCH_MIN_DUTY +
                level * (KNOB_BENCH_MAX_DUTY - KNOB_BENCH_MIN_DUTY) / 1000;
            amr_motor_raw(AMR_LEFT_MOTOR_SIGN * knob_bench_duty,
                          AMR_RIGHT_MOTOR_SIGN * knob_bench_duty);
        }
        return;
    }

    distance = 0.5f * (dl + dr);
    rel = amr_wrap_pi(imu_theta - theta_ref);
    taskENTER_CRITICAL();
    dth = amr_wrap_pi(rel - theta_prev);
    mid_theta = theta_prev + 0.5f * dth;
    odom_pose.x += distance * cosf(mid_theta);
    odom_pose.y += distance * sinf(mid_theta);
    odom_pose.theta = rel;
    theta_prev = rel;
    taskEXIT_CRITICAL();

    if (bench_active) {
        return;
    }

    if (xNavCmdQueue != NULL) {
        (void)xQueuePeek(xNavCmdQueue, &sp, 0);
    }

    sensor_fault = ((amr_fault_bits() & (AMR_FAULT_IMU | AMR_FAULT_LIDAR | AMR_FAULT_MISSION)) != 0u);
    if (started && !recent_sweep(now)) {
        ++dbg_scan_ms;
    }

    cmd = amr_rtos_select_drive_cmd(&sp, amr_estop_latched(), sensor_fault,
                                    recent_sweep(now), forward_clear(), started, &hold_motor);
    if (sp.cmd.v > 0.0f && !forward_clear()) {
        ++dbg_reb_ms;
    }
    if (hold_motor) {
        nav_v_ramp = 0.0f;
        amr_motor_hold();
        return;
    }

    if (cmd.v > nav_v_ramp) {
        nav_v_ramp += 3.60f * dt;
        if (nav_v_ramp > cmd.v) nav_v_ramp = cmd.v;
        cmd.v = nav_v_ramp;
    } else {
        nav_v_ramp = cmd.v;
    }

    {
        float gain = amr_knob_scale();
        float cap = AMR_MAX_WHEEL_MPS * gain;
        float left, right;

        cmd.v *= gain;
        cmd.w *= gain;
        cmd = amr_navigation_feedback_step(cmd, dth / dt, dt, &nav_yaw_trim);
        left = amr_clampf(cmd.v - cmd.w * AMR_WHEEL_BASE_M * 0.5f, -cap, cap);
        right = amr_clampf(cmd.v + cmd.w * AMR_WHEEL_BASE_M * 0.5f, -cap, cap);
        amr_motor_set_dt(left, right, dl / dt, dr / dt, dt);
    }
}

static void service_stop(uint32_t now)
{
    bool cut_requested = amr_bt_take_lidar_cut();
    bool driving = started && telem_snap.state != AMR_STATE_DONE && !telem_snap.mission_fault;

    amr_safety_step(now);

    if (cut_requested || ((driving || knob_bench_duty >= 0) && !recent_sweep(now))) {
        amr_estop_lidar(cut_requested);
    }
    if (urgent_stop_requested) {
        urgent_stop_requested = false;
        if (knob_bench_duty >= 0) knob_bench_stop();
        amr_knob_set_enabled(false);
        started = false;
        nav_cmd = (AmrCmd){ 0.0f, 0.0f };
        nav_v_ramp = 0.0f;
        nav_yaw_trim = 0.0f;
        amr_motor_hold();
        publish_nav_setpoint(nav_cmd, true, 0.0f);
    }
    if (amr_estop_latched()) {
        if (knob_bench_duty >= 0) knob_bench_stop();
        amr_knob_set_enabled(false);
        started = false;
        nav_cmd = (AmrCmd){ 0.0f, 0.0f };
        nav_v_ramp = 0.0f;
        nav_yaw_trim = 0.0f;
        amr_motor_hold();
        publish_nav_setpoint(nav_cmd, true, 0.0f);
    }
    if (cut_requested && !lidar_cut) {
        uint32_t lat_us = (uint32_t)(uint16_t)(TIM7->CNT - (uint16_t)estop_isr_us);
        amr_rtos_stats_record_estop_us(&rtos_stats, lat_us);
        lidar_cut = true;
        taskENTER_CRITICAL();
        sweep_available = false;
        sweep_started = false;
        front_sample_seen = front_obstacle_seen = false;
        front_obstacle_hits = 0u;
        for (int i = 0; i < SCAN_BINS; ++i) scan_range[i] = 0.0f;
        taskEXIT_CRITICAL();
        map_pend_n = map_pend_i = 0;
        amr_lidar_stop();
        amr_vcp_write("BT: LIDAR CUT\r\n");
    }
}

static void navigation_service(bool planning)
{
    if (!started) return;
    if (planning) {
        if (forward_clear() && mission.dbg_front > 0.56f &&
            mission.dbg_left > 0.24f && mission.dbg_right > 0.24f &&
            mission.dbg_left < 0.55f && mission.dbg_right < 0.55f &&
            nav_cmd.v > 0.05f && amr_absf(nav_cmd.w) < 0.35f) {
            float cap = (mission.dbg_front > 0.68f) ? 0.44f : 0.34f;
            navigation_paused = false;
            publish_nav_setpoint(nav_cmd, false, cap);
        } else {
            amr_motor_hold();
            nav_cmd = (AmrCmd){ 0.0f, 0.0f };
            mission.last_cmd = nav_cmd;
            navigation_paused = true;
            publish_nav_setpoint(nav_cmd, true, 0.0f);
        }
    }
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        taskYIELD();
    }
}

static void map_tick(void)
{
    int slice;
    uint32_t now = HAL_GetTick();
    AmrPose cur_odom = read_odom_snapshot();

    if (map_pend_i >= map_pend_n && (uint32_t)(now - map_tick_at) >= 100u) {
        const AmrPose *pose = started ? &mission.pose : &cur_odom;
        map_tick_at = now;
        map_pend_n = take_scan(map_pend);
        map_pend_i = 0;
        map_px = pose->x;
        map_py = pose->y;
        map_pth = pose->theta;
        if (!started) {
            amr_mission_set_odom(&mission, &cur_odom);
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

static void nav_process_icp(void)
{
#if AMR_ENABLE_ICP
    static AmrScanPoint local_scan[SCAN_BINS];
    AmrSweepNotice notice;

    if (!started || bench_active || knob_bench_duty >= 0) {
        return;
    }
    if (xScanQueue == NULL || xQueueReceive(xScanQueue, &notice, 0) != pdTRUE) {
        return;
    }

    int local_n = 0;
    AmrPose end_odom = { 0 };
    AmrPose start_odom = { 0 };
    uint32_t completed_ms = notice.completed_ms;

    if (xScanMutex != NULL && xSemaphoreTake(xScanMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
        local_n = completed_scan_n;
        if (local_n > SCAN_BINS) local_n = SCAN_BINS;
        if (local_n > 0) {
            memcpy(local_scan, completed_scan, (size_t)local_n * sizeof(AmrScanPoint));
        }
        end_odom = sweep_end_odom;
        start_odom = sweep_start_odom;
        (void)xSemaphoreGive(xScanMutex);
    }
    if (local_n <= 0) return;

    AmrPose cur_odom = read_odom_snapshot();
    AmrDelta odom_since;
    odom_since.x = cur_odom.x - end_odom.x;
    odom_since.y = cur_odom.y - end_odom.y;
    odom_since.theta = amr_wrap_pi(cur_odom.theta - end_odom.theta);

    float move_m = amr_hypotf(end_odom.x - start_odom.x, end_odom.y - start_odom.y);
    float turn_rad = amr_absf(amr_wrap_pi(end_odom.theta - start_odom.theta));
    uint32_t age_ms = (uint32_t)(HAL_GetTick() - completed_ms);

    (void)amr_mission_apply_icp(&mission, local_scan, local_n, &odom_since,
                                age_ms, move_m, turn_rad);
#endif
}

static void control_step(float dt)
{
    static bool previous_button;
    AmrClearance clearance;
    const AmrClearance *sweep;
    bool button = amr_button_down();
    AmrPose cur_odom = read_odom_snapshot();
    AmrCmd cmd;

    if (amr_estop_latched() ||
        (started && (amr_fault_bits() & (AMR_FAULT_IMU | AMR_FAULT_LIDAR)) != 0u)) {
        started = false;
        previous_button = button;
        nav_cmd = (AmrCmd){ 0.0f, 0.0f };
        nav_yaw_trim = 0.0f;
        amr_motor_hold();
        publish_nav_setpoint(nav_cmd, false, 0.0f);
        amr_mission_set_odom(&mission, &cur_odom);
        return;
    }
    if (knob_bench_duty >= 0) {
        if (button) knob_bench_stop();
        previous_button = button;
        return;
    }
    if (button && !previous_button && (started || recent_sweep(HAL_GetTick()))) {
        started = !started;
        if (!started) {
            nav_cmd = (AmrCmd){ 0.0f, 0.0f };
            nav_yaw_trim = 0.0f;
            publish_nav_setpoint(nav_cmd, false, 0.0f);
        }
    }
    previous_button = button;

    if (!started) {
        nav_cmd = (AmrCmd){ 0.0f, 0.0f };
        amr_motor_hold();
        publish_nav_setpoint(nav_cmd, false, 0.0f);
        amr_mission_set_odom(&mission, &cur_odom);
        return;
    }

    amr_mission_set_odom(&mission, &cur_odom);
    sweep = live_clearance(HAL_GetTick(), &clearance) ? &clearance : NULL;
    if (!sweep || (nav_cmd.v > 0.0f && !forward_clear())) {
        nav_cmd.v = 0.0f;
        if (!sweep) nav_cmd.w = 0.0f;
        publish_nav_setpoint(nav_cmd, false, 0.0f);
    }
    navigation_paused = false;
    cmd = amr_mission_step_with_clearance(&mission, NULL, 0, sweep, dt);

    if (navigation_paused || !started || !recent_sweep(HAL_GetTick())) {
        cmd = (AmrCmd){ 0.0f, 0.0f };
        mission.last_cmd = cmd;
        navigation_paused = false;
    } else if (cmd.v > 0.0f && !forward_clear()) {
        cmd.v = 0.0f;
        mission.last_cmd.v = 0.0f;
    }

    nav_cmd = cmd;
    publish_nav_setpoint(nav_cmd, false, 0.0f);
    if (mission.state == AMR_STATE_DONE || mission.state == AMR_STATE_FAULT) {
        started = false;
        nav_cmd = (AmrCmd){ 0.0f, 0.0f };
        nav_yaw_trim = 0.0f;
        amr_motor_hold();
        publish_nav_setpoint(nav_cmd, false, 0.0f);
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
        AmrPose p;

        if (amr_estop_latched()) break;
        map_tick();
        amr_motor_read(&left_counts, &right_counts);
        dl = (float)left_counts / AMR_LEFT_COUNTS_PER_M;
        dr = (float)right_counts / AMR_RIGHT_COUNTS_PER_M;
        left_total += dl;
        right_total += dr;
        step = 0.5f * (dl + dr);
        travelled += step * sign;
        rel = amr_wrap_pi(imu_theta - theta_ref);
        p = read_odom_snapshot();
        p.x += step * cosf(rel);
        p.y += step * sinf(rel);
        p.theta = rel;
        write_odom_snapshot(&p);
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
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    amr_motor_hold();
    {
        AmrPose p = read_odom_snapshot();
        amr_vcp_printf("BENCH fwd=%.3f t=%lu L=%.3f R=%.3f th=%.1f wi=%.2f od=%.2f,%.2f,%.1f\r\n",
                       travelled, (unsigned long)(HAL_GetTick() - started_at), left_total,
                       right_total, amr_wrap_pi(imu_theta - theta_ref) * 57.2958f, heading_i,
                       p.x, p.y, p.theta * 57.2958f);
    }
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
    float prev_th = imu_theta;
    float w_trim = 0.0f;
    int32_t left_counts, right_counts;

    while (amr_absf(degrees) > 0.1f) {
        uint32_t tick = HAL_GetTick();
        float dl, dr, dt, remain, w, w_meas, taper, left, right, theta_now;
        AmrPose p;

        if (amr_estop_latched()) break;
        map_tick();
        theta_now = imu_theta;
        amr_motor_read(&left_counts, &right_counts);
        dl = (float)left_counts / AMR_LEFT_COUNTS_PER_M;
        dr = (float)right_counts / AMR_RIGHT_COUNTS_PER_M;
        dt = (tick - last_tick) / 1000.0f;
        last_tick = tick;
        if (dt < 0.005f) dt = 0.005f;
        if (dt > 0.200f) dt = 0.200f;
        {
            float dth = amr_wrap_pi(theta_now - prev_th);
            p = read_odom_snapshot();
            p.theta = amr_wrap_pi(p.theta + dth);
            write_odom_snapshot(&p);
            w_meas = dth / dt;
            prev_th = theta_now;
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
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    amr_motor_hold();
    {
        AmrPose p = read_odom_snapshot();
        amr_vcp_printf("TURN cmd=%.0f got=%.1f t=%lu wt=%.2f od=%.0f\r\n", degrees,
                       turned * 57.2958f, (unsigned long)(HAL_GetTick() - started_at), w_trim,
                       p.theta * 57.2958f);
    }
}

static void bench_course(float metres, float degrees)
{
    if (amr_absf(metres) > 0.01f) bench_drive(metres);
    if (!amr_estop_latched() && amr_absf(degrees) > 0.1f) bench_turn(degrees);
}

static void bench_view(void)
{
    AmrClearance scan;
    if (!live_clearance(HAL_GetTick(), &scan)) {
        amr_vcp_write("VIEW no fresh scan\r\n");
        return;
    }
    amr_vcp_write("VIEW2");
    for (int i = 0; i < AMR_CLEARANCE_SECTORS; i += 2) {
        float range = scan.sectors[i];
        keep_closer(&range, scan.sectors[i + 1]);
        amr_vcp_printf(" %.2f", range > 0.0f ? range : 9.9f);
    }
    amr_vcp_write("\r\n");
    amr_vcp_printf("FWD clear=%u below_min=%lu\r\n", (unsigned)forward_clear(),
                   (unsigned long)front_below_min_count);
}

static void bench_pulse(int left_duty, int right_duty, unsigned ms)
{
    unsigned elapsed = 0;

    while (elapsed < ms) {
        if (amr_estop_latched()) break;
        amr_motor_raw(left_duty, right_duty);
        vTaskDelay(pdMS_TO_TICKS(10));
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
    vTaskDelay(pdMS_TO_TICKS(60));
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
    vTaskDelay(pdMS_TO_TICKS(400));

    amr_motor_read(&left, &right);
    bench_pulse(-600, 0, 400);
    amr_motor_read(&left, &right);
    amr_vcp_printf("CAL L- d=%ld\r\n", (long)left);
    vTaskDelay(pdMS_TO_TICKS(400));

    amr_motor_read(&left, &right);
    bench_pulse(0, 600, 400);
    amr_motor_read(&left, &right);
    amr_vcp_printf("CAL R+ d=%ld\r\n", (long)right);
    vTaskDelay(pdMS_TO_TICKS(400));

    amr_motor_read(&left, &right);
    bench_pulse(0, -600, 400);
    amr_motor_read(&left, &right);
    amr_vcp_printf("CAL R- d=%ld\r\n", (long)right);
    vTaskDelay(pdMS_TO_TICKS(300));

    amr_motor_hold();
    amr_vcp_printf("CAL th=%.3f\r\n", imu_theta);
}

static void report(void)
{
    static uint16_t last_faults;
    TelemSnapshot snap = { 0 };
    uint16_t faults = amr_fault_bits();

    if (xStateMutex != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        if (xSemaphoreTake(xStateMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
            snap = telem_snap;
            (void)xSemaphoreGive(xStateMutex);
        }
    } else {
        snap = telem_snap;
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
                   "fs=0x%02x knob=%u/%u/%u bs=%d es=%d e1=%d lf=%d hz=%lu oz=%lu iz=%lu sk=%lu mp=%lu rb=%lu "
                   "wd=%.3f,%.3f rst=%s et=%.1f rt=%.1f icpa=%lu/%lu heap=%lu\r\n",
                   amr_state_name(snap.state), started ? 1 : 0,
                   snap.pose.x, snap.pose.y, snap.pose.theta, snap.icp.valid ? 1 : 0,
                   snap.map_occ, snap.path_count,
                   snap.no_path_timer, amr_plan_diag,
                   snap.dbg_front, snap.dbg_left, snap.dbg_right,
                   snap.glo, (unsigned)snap.gd,
                   (unsigned long)amr_lidar_stats.valid,
                   snap.last_cmd.v, snap.last_cmd.w,
                   (unsigned long)imu_samples, (unsigned long)imu_errors,
                   imu_gz_dps, imu_gz_peak, (unsigned long)imu_bad,
                   (unsigned long)amr_lidar_stats.bytes,
                   (unsigned long)amr_lidar_stats.scans,
                   (unsigned long)amr_lidar_stats.bad,
                   (unsigned long)amr_lidar_stats.gaps,
                   (unsigned long)amr_lidar_stats.faults,
                   (unsigned long)amr_lidar_stats.restarts,
                   faults, amr_knob_raw(), amr_knob_permille(), (unsigned)amr_knob_enabled(),
                   knob_bench_duty,
                   amr_estop_latched() ? 1 : 0, amr_estop_ext_present() ? 1 : 0,
                   lidar_cut ? 1 : 0,
                   (unsigned long)(dbg_loops - dbg_loops_last),
                   (unsigned long)dbg_oled_ms, (unsigned long)dbg_int_ms,
                   (unsigned long)dbg_scan_ms, (unsigned long)dbg_map_ms,
                   (unsigned long)dbg_reb_ms,
                   dbg_dl_sum - dbg_dl_last, dbg_dr_sum - dbg_dr_last,
                   amr_reset_cause(), snap.exit_time, snap.return_time,
                   (unsigned long)snap.icp_accepted, (unsigned long)snap.icp_attempts,
                   (unsigned long)rtos_stats.free_heap_bytes);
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

static void report_rtos_info(void)
{
    TelemSnapshot snap = telem_snap;
    if (xStateMutex != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        if (xSemaphoreTake(xStateMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
            snap = telem_snap;
            (void)xSemaphoreGive(xStateMutex);
        }
    }
    amr_vcp_printf("RTOS heap=%lu min=%lu jit=%lu estop_us=%lu hwm=%u,%u,%u,%u,%u icp=%lu/%lu/%lu\r\n",
                   (unsigned long)rtos_stats.free_heap_bytes,
                   (unsigned long)rtos_stats.min_free_heap_bytes,
                   (unsigned long)rtos_stats.ctrl_max_dt_ms,
                   (unsigned long)rtos_stats.estop_max_us,
                   (unsigned)rtos_stats.stack_hwm_words[0],
                   (unsigned)rtos_stats.stack_hwm_words[1],
                   (unsigned)rtos_stats.stack_hwm_words[2],
                   (unsigned)rtos_stats.stack_hwm_words[3],
                   (unsigned)rtos_stats.stack_hwm_words[4],
                   (unsigned long)snap.icp_accepted,
                   (unsigned long)snap.icp_attempts,
                   (unsigned long)snap.icp_rejected);
}

static void oled_status(const TelemSnapshot *snap)
{
    if (!amr_oled_present()) return;
    amr_oled_text(0, "EBU6470U RTOS");
    amr_oled_text(1, amr_state_name(snap->state));
    amr_oled_value(2, "X ", snap->pose.x, 2);
    amr_oled_value(3, "Y ", snap->pose.y, 2);
    amr_oled_value(4, "H ", snap->pose.theta, 2);
    amr_oled_value(5, "LID ", (float)amr_lidar_stats.scans, 0);
    amr_oled_value(6, "MAP ", (float)snap->map_occ, 0);
    if (amr_lidar_stop_latched()) {
        amr_oled_text(7, "LIDAR STOP");
    } else if (amr_estop_latched()) {
        amr_oled_text(7, "ESTOP  X=CLR");
    } else if (amr_fault_bits() != 0u) {
        amr_oled_text(7, "FAULT  SEE VCP");
    } else {
        amr_oled_text(7, started ? "RUN  BT:GO/X" : "IDLE BT:S/E/GO");
    }
    oled_flush_left = 8u;
}

/* Re-seat the run at a new start cell and initial heading. */
static void mission_restart(float sx, float sy, float start_deg, float gx, float gy)
{
    float rad = amr_wrap_pi(start_deg * 0.0174532925f);
    AmrPose start = { sx, sy, rad };
    AmrPose goal = { gx, gy, 0.0f };

    if (imu_configured && wheels_still && amr_absf(imu.gyro_dps[2]) < 5.0f) {
        imu.bias_dps = imu.gyro_dps[2];
        imu_gz_dps = 0.0f;
    }
    amr_mission_init(&mission, &start, &goal);
    theta_ref = amr_wrap_pi(imu_theta - rad);
    write_odom_snapshot(&start);
    map_pend_n = 0;
    map_pend_i = 0;
    navigation_paused = false;
    started = false;
    amr_motor_hold();
    drive_resync();
    publish_telem_snapshot();
}

/* ------------------- FreeRTOS Application Tasks ------------------- */

static void SafetyCtrlTask(void *argument)
{
    TickType_t next_wake = xTaskGetTickCount() + pdMS_TO_TICKS(DRIVE_MS);
    (void)argument;

    for (;;) {
        TickType_t now_tick = xTaskGetTickCount();
        TickType_t wait_ticks = (next_wake > now_tick) ? (next_wake - now_tick) : 0u;
        uint32_t notified = ulTaskNotifyTake(pdTRUE, wait_ticks);
        uint32_t now = HAL_GetTick();

        amr_wdg_kick();
        service_stop(now);
        drive_sample(now);
        ++dbg_loops;

        if (notified == 0u) {
            next_wake += pdMS_TO_TICKS(DRIVE_MS);
            if ((int32_t)(xTaskGetTickCount() - next_wake) > (int32_t)pdMS_TO_TICKS(20)) {
                next_wake = xTaskGetTickCount() + pdMS_TO_TICKS(DRIVE_MS);
            }
        }
    }
}

static void SensorTask(void *argument)
{
    TickType_t last_wake = xTaskGetTickCount();
    (void)argument;

    for (;;) {
        uint32_t now = HAL_GetTick();

        amr_knob_step(now);
        if (!imu_configured) {
            if ((int32_t)(now - imu_resume_at) >= 0) {
                if (xSemaphoreTake(xI2cMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
                    imu_step();
                    (void)xSemaphoreGive(xI2cMutex);
                }
            }
        } else if ((int32_t)(now - imu_due) >= 0) {
            imu_due = now + IMU_PERIOD_MS;
            if (xSemaphoreTake(xI2cMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
                imu_step();
                (void)xSemaphoreGive(xI2cMutex);
            }
        }

        amr_lidar_poll(lidar_point, NULL);

        if ((uint32_t)imu_samples != imu_seen_samples) {
            imu_seen_samples = imu_samples;
            imu_alive_at = now;
        }
        if (amr_lidar_stats.bytes != lidar_seen_bytes) {
            lidar_seen_bytes = amr_lidar_stats.bytes;
            lidar_alive_at = now;
        }
        amr_safety_health((uint32_t)(now - imu_alive_at) < 500u,
                          !lidar_cut && (uint32_t)(now - lidar_alive_at) < 3000u,
                          telem_snap.mission_fault);

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(SENSOR_MS));
    }
}

static void CommTask(void *argument)
{
    TickType_t last_wake = xTaskGetTickCount();
    uint32_t report_due = HAL_GetTick() + REPORT_MS;
    uint32_t rays_due = HAL_GetTick() + 650u;
    (void)argument;

    for (;;) {
        float cx = 0.0f, cy = 0.0f, cz = 0.0f;
        AmrBtCommand command;
        uint32_t now = HAL_GetTick();

        while ((command = amr_bt_poll(&cx, &cy, &cz)) != AMR_BT_NONE) {
            AmrBtMsg msg;

            if (command == AMR_BT_STOP) {
                urgent_stop_requested = true;
                if (xSafetyTaskHandle != NULL) {
                    (void)xTaskNotifyGive(xSafetyTaskHandle);
                }
            } else if (command == AMR_BT_RTOS_INFO) {
                rtos_info_requested = true;
                continue;
            }

            msg.cmd = command;
            msg.x = cx;
            msg.y = cy;
            msg.z = cz;
            msg.rx_tick_ms = now;
            if (xCmdQueue != NULL) {
                (void)xQueueSend(xCmdQueue, &msg, 0);
            }
        }

        if (rtos_info_requested) {
            rtos_info_requested = false;
            report_rtos_info();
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
                    int8_t v = dump_map_lo[dump_row * AMR_MAP_W + x];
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
                        int8_t v = dump_map_lo[(y * 2 + dy) * AMR_MAP_W + x * 2 + dx];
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

        if ((int32_t)(now - report_due) >= 0) {
            report_due += REPORT_MS;
            report();
        }

        if (recent_sweep(now) && bt_map_row < 0 && dump_row < 0 &&
            (int32_t)(now - rays_due) >= 0) {
            rays_due = now + 650u;
            if (amr_bt_tx_free() > 400u) {
                static const char hex[] = "0123456789abcdef";
                float local_rays[36];
                char lbuf[80];
                int p = 0;

                taskENTER_CRITICAL();
                memcpy(local_rays, done_rays36, sizeof(local_rays));
                taskEXIT_CRITICAL();

                lbuf[p++] = 'L';
                lbuf[p++] = ' ';
                for (int k = 0; k < 36; ++k) {
                    float r = local_rays[k];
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

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(COMM_MS));
    }
}

static void NavTask(void *argument)
{
    TickType_t last_wake = xTaskGetTickCount();
    uint32_t last_control = HAL_GetTick();
    float goal_x = GOAL_X;
    float goal_y = GOAL_Y;
    (void)argument;

    for (;;) {
        AmrBtMsg msg;
        uint32_t now = HAL_GetTick();

        while (xCmdQueue != NULL && xQueueReceive(xCmdQueue, &msg, 0) == pdTRUE) {
            if (knob_bench_duty >= 0 && msg.cmd != AMR_BT_NONE &&
                msg.cmd != AMR_BT_STOP && msg.cmd != AMR_BT_KNOB_BENCH) {
                amr_vcp_write("BT: BENCH LOCK\r\n");
                continue;
            }
            switch (msg.cmd) {
            case AMR_BT_KNOB_BENCH:
                if (msg.x == 0.0f && knob_bench_duty >= 0) {
                    knob_bench_stop();
                } else if (msg.x == 2.0f && knob_bench_duty >= 0) {
                    knob_bench_seen_at = now;
                } else if (msg.x == 1.0f && knob_bench_duty < 0) {
                    if (!started && !amr_estop_latched() && wheels_still && recent_sweep(now) &&
                        amr_knob_samples() && !amr_knob_errors() &&
                        amr_knob_permille() == 0u && amr_knob_raw() <= 82u) {
                        knob_bench_seen_at = now;
                        knob_bench_duty = 0;
                        amr_knob_set_enabled(false);
                        amr_vcp_write("BT: BENCH ON\r\n");
                    } else {
                        amr_vcp_write("BT: BENCH REFUSED\r\n");
                    }
                }
                break;
            case AMR_BT_GO:
                if (amr_estop_latched()) {
                    amr_vcp_write("ESTOP: X\r\n");
                    break;
                }
                if (!recent_sweep(HAL_GetTick())) {
                    amr_vcp_write("LIDAR: WAIT SCAN\r\n");
                    break;
                }
                started = true;
                amr_vcp_write("BT: GO\r\n");
                break;
            case AMR_BT_STOP:
                if (knob_bench_duty >= 0) knob_bench_stop();
                amr_knob_set_enabled(false);
                started = false;
                nav_cmd = (AmrCmd){ 0.0f, 0.0f };
                nav_yaw_trim = 0.0f;
                amr_motor_hold();
                publish_nav_setpoint(nav_cmd, false, 0.0f);
                if (amr_lidar_stop_latched() && !recent_sweep(HAL_GetTick())) {
                    amr_vcp_write("BT: STOP, LIDAR locked\r\n");
                    break;
                }
                if (amr_estop_latched()) {
                    amr_estop_clear();
                    amr_vcp_write("BT: STOP, cleared\r\n");
                } else {
                    amr_vcp_write("BT: STOP\r\n");
                }
                break;
            case AMR_BT_RESET: {
                AmrPose p = read_odom_snapshot();
                mission_restart(p.x, p.y, 0.0f, goal_x, goal_y);
                amr_vcp_write("BT: RESET\r\n");
                break;
            }
            case AMR_BT_SET_START:
                mission_restart(msg.x, msg.y, msg.z, goal_x, goal_y);
                amr_vcp_printf("BT: START %.2f,%.2f,%.0f\r\n", msg.x, msg.y, msg.z);
                break;
            case AMR_BT_SET_GOAL:
                goal_x = msg.x;
                goal_y = msg.y;
                started = false;
                nav_cmd = (AmrCmd){ 0.0f, 0.0f };
                nav_yaw_trim = 0.0f;
                amr_motor_hold();
                publish_nav_setpoint(nav_cmd, false, 0.0f);
                write_odom_snapshot(&mission.pose);
                theta_ref = amr_wrap_pi(imu_theta - mission.pose.theta);
                mission.odom = mission.pose;
                mission.last_odom = mission.pose;
                amr_mission_set_goal(&mission, goal_x, goal_y);
                amr_vcp_printf("BT: GOAL %.2f,%.2f\r\n", msg.x, msg.y);
                break;
            case AMR_BT_FORWARD:
                started = false;
                amr_vcp_printf("BT: FORWARD %.3f\r\n", msg.x);
                bench_active = true;
                bench_drive(msg.x);
                bench_active = false;
                drive_resync();
                break;
            case AMR_BT_TURN:
                started = false;
                amr_vcp_printf("BT: TURN %.0f\r\n", msg.x);
                bench_active = true;
                bench_turn(msg.x);
                bench_active = false;
                drive_resync();
                break;
            case AMR_BT_COURSE:
                started = false;
                amr_vcp_printf("BT: COURSE %.2f %.0f\r\n", msg.x, msg.y);
                bench_active = true;
                bench_course(msg.x, msg.y);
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
                bench_active = true;
                bench_cal();
                bench_active = false;
                drive_resync();
                break;
            case AMR_BT_PULSE:
                started = false;
                bench_active = true;
                bench_duty((int)msg.x, (int)msg.y, 1200);
                bench_active = false;
                drive_resync();
                break;
            case AMR_BT_KNOB:
                if (!started && !amr_estop_latched()) amr_knob_set_enabled(!amr_knob_enabled());
                break;
            case AMR_BT_LIDAR_RESTORE:
                if (lidar_cut && amr_lidar_start()) lidar_cut = false;
                if (lidar_cut) amr_lidar_stop();
                amr_vcp_write(lidar_cut ? "BT: LIDAR RETRY\r\n" : "BT: LIDAR ON\r\n");
                break;
            case AMR_BT_DUMP:
                if (dump_row < 0) {
                    memcpy(dump_map_lo, mission.map.lo, sizeof(dump_map_lo));
                    dump_pose = mission.pose;
                    dump_goal = mission.goal;
                    dump_mirror = amr_bt_mirror();
                    amr_bt_set_mirror(false);
                    dump_row = 0;
                    amr_vcp_printf("MAP %d %d %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f\r\n", AMR_MAP_W, AMR_MAP_H,
                                   (double)AMR_MAP_OX, (double)AMR_MAP_OY, (double)AMR_MAP_RES,
                                   (double)dump_goal.x, (double)dump_goal.y,
                                   (double)dump_pose.x, (double)dump_pose.y,
                                   (double)dump_pose.theta);
                }
                break;
            case AMR_BT_MAPBT:
                if (bt_map_row < 0) {
                    AmrPose p = read_odom_snapshot();
                    memcpy(dump_map_lo, mission.map.lo, sizeof(dump_map_lo));
                    bt_map_row = 0;
                    amr_vcp_printf("MB %d x=%.2f y=%.2f th=%.1f res=%.2f\r\n", BT_MAP_N,
                                   (double)p.x, (double)p.y,
                                   (double)(p.theta * 57.2958f), (double)AMR_MAP_RES);
                }
                break;
            default:
                break;
            }
        }

        if (knob_bench_duty < 0) {
            nav_process_icp();
            map_tick();
        }

        now = HAL_GetTick();
        {
            float dt = (float)(now - last_control) / 1000.0f;
            last_control = now;
            if (dt < 0.005f) dt = 0.005f;
            if (dt > 0.100f) dt = 0.100f;
            control_step(dt);
        }
        publish_telem_snapshot();

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(CONTROL_MS));
    }
}

static void DisplayTask(void *argument)
{
    uint32_t oled_due = HAL_GetTick();
    (void)argument;

    for (;;) {
        uint32_t now = HAL_GetTick();
        TelemSnapshot snap = telem_snap;

        if (xStateMutex != NULL && xSemaphoreTake(xStateMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
            snap = telem_snap;
            (void)xSemaphoreGive(xStateMutex);
        }

        if ((int32_t)(now - oled_due) >= 0) {
            oled_due = now + (started ? 1000u : 250u);
            oled_status(&snap);
        }

        if (oled_flush_left > 0u) {
            if (xSemaphoreTake(xI2cMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
                uint32_t t_o0 = HAL_GetTick();
                amr_oled_flush();
                (void)xSemaphoreGive(xI2cMutex);
                --oled_flush_left;
                {
                    uint32_t d = HAL_GetTick() - t_o0;
                    if (d > dbg_oled_ms) dbg_oled_ms = d;
                }
            }
        }

        rtos_stats.free_heap_bytes = (uint32_t)xPortGetFreeHeapSize();
        rtos_stats.min_free_heap_bytes = (uint32_t)xPortGetMinimumEverFreeHeapSize();
        rtos_stats.stack_hwm_words[AMR_RTOS_TASK_SAFETY] = (uint16_t)uxTaskGetStackHighWaterMark(xSafetyTaskHandle);
        rtos_stats.stack_hwm_words[AMR_RTOS_TASK_SENSOR] = (uint16_t)uxTaskGetStackHighWaterMark(xSensorTaskHandle);
        rtos_stats.stack_hwm_words[AMR_RTOS_TASK_COMM]   = (uint16_t)uxTaskGetStackHighWaterMark(xCommTaskHandle);
        rtos_stats.stack_hwm_words[AMR_RTOS_TASK_NAV]    = (uint16_t)uxTaskGetStackHighWaterMark(xNavTaskHandle);
        rtos_stats.stack_hwm_words[AMR_RTOS_TASK_DISP]   = (uint16_t)uxTaskGetStackHighWaterMark(xDisplayTaskHandle);

        vTaskDelay(pdMS_TO_TICKS(15));
    }
}

int main(void)
{
    block4_motor_hold_low();
    amr_vcp_init();
    amr_vcp_write("\r\nEBU6470U AMR RTOS\r\n");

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

    amr_rtos_stats_init(&rtos_stats);
    xCmdQueue    = xQueueCreate(8u, sizeof(AmrBtMsg));
    xNavCmdQueue = xQueueCreate(1u, sizeof(AmrNavSetpoint));
    xScanQueue   = xQueueCreate(1u, sizeof(AmrSweepNotice));
    xI2cMutex    = xSemaphoreCreateMutex();
    xStateMutex  = xSemaphoreCreateMutex();
    xVcpMutex    = xSemaphoreCreateMutex();
    xScanMutex   = xSemaphoreCreateMutex();

    if (!xCmdQueue || !xNavCmdQueue || !xScanQueue ||
        !xI2cMutex || !xStateMutex || !xVcpMutex || !xScanMutex) {
        panic("RTOSQ\r\n");
    }

    amr_board_set_vcp_lock(vcp_lock_cb, vcp_unlock_cb);
    amr_bt_set_estop_isr_hook(estop_isr_notify);

    mission_restart(START_X, START_Y, 0.0f, GOAL_X, GOAL_Y);
    if (!amr_lidar_start()) panic("C1\r\n");

    imu_alive_at = HAL_GetTick();
    lidar_alive_at = imu_alive_at;
    imu_due = imu_alive_at;
    drive_last_ms = imu_alive_at;
    amr_wdg_start();
    amr_vcp_printf("RST %s\r\n", amr_reset_cause());
    amr_vcp_write("READY: G (FreeRTOS+ICP)\r\n");
    amr_set_work_service(navigation_service);

    if (xTaskCreate(SafetyCtrlTask, "SafetyCtrl", STACK_SAFETY_CTRL, NULL, PRIO_SAFETY_CTRL, &xSafetyTaskHandle) != pdPASS ||
        xTaskCreate(SensorTask,     "Sensor",     STACK_SENSOR,      NULL, PRIO_SENSOR,      &xSensorTaskHandle) != pdPASS ||
        xTaskCreate(CommTask,       "Comm",       STACK_COMM,        NULL, PRIO_COMM,        &xCommTaskHandle)   != pdPASS ||
        xTaskCreate(NavTask,        "Nav",        STACK_NAV,         NULL, PRIO_NAV,         &xNavTaskHandle)    != pdPASS ||
        xTaskCreate(DisplayTask,    "Display",    STACK_DISPLAY,     NULL, PRIO_DISPLAY,     &xDisplayTaskHandle)!= pdPASS) {
        panic("RTOST\r\n");
    }

    vTaskStartScheduler();
    panic("SCHED\r\n");
    return 0;
}
