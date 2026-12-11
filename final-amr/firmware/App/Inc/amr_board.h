#ifndef AMR_BOARD_H
#define AMR_BOARD_H

#include <stdbool.h>
#include <stdint.h>
#include "amr_types.h"

/* Bench-confirmed wiring, see block4-rtos-navigation/wiring.md. */
#define AMR_LEFT_COUNTS_PER_M 6186.0f
#define AMR_RIGHT_COUNTS_PER_M 6880.0f
#define AMR_LEFT_ENCODER_SIGN (+1)
#define AMR_RIGHT_ENCODER_SIGN (-1)
#define AMR_LEFT_MOTOR_SIGN (+1)
#define AMR_RIGHT_MOTOR_SIGN (-1)
#define AMR_WHEEL_BASE_M 0.160f
#define AMR_MAX_WHEEL_MPS 0.74f
#define AMR_MAX_DUTY_PERMILLE 840
#define AMR_BENCH_HEADING_GAIN 1.8f
#define AMR_BENCH_HEADING_I 1.0f
#define AMR_BENCH_TRIM_RATE (-0.6f)
#define AMR_BENCH_SPEED_MPS 0.25f
#define AMR_BENCH_TURN_RADIUS_M 0.25f
#define AMR_BENCH_TURN_SCALE 1.0f
#define AMR_BENCH_TURN_SPEED_MPS 0.18f
#define AMR_BENCH_TURN_BIAS 0.10f
#define AMR_BENCH_TURN_RATE_GAIN 6.0f
#define AMR_BENCH_TURN_TOL 0.0175f

/* Navigation uses the measured yaw rate to correct unequal loaded wheel speeds.
 * Preserve zero commands so arrival, planning pauses and safety gates hold still. */
static inline AmrCmd amr_navigation_feedback_step(AmrCmd cmd, float measured_w, float dt,
                                                  float *yaw_trim)
{
    if (cmd.v != 0.0f || cmd.w != 0.0f) {
        float trim = yaw_trim ? *yaw_trim : 0.0f;
        float w_err = cmd.w - measured_w;
        float correction = AMR_BENCH_TRIM_RATE * cmd.v + trim;
        float v_abs = amr_absf(cmd.v);
        float w_lim = (v_abs > 0.48f) ? 1.0f : ((v_abs > 0.05f) ? 2.05f : 3.10f);
        float raw;
        if (dt <= 0.080f) correction += 0.5f * w_err;
        raw = cmd.w + correction;
        if (yaw_trim && dt <= 0.080f) {
            if ((w_err > 0.0f && raw < w_lim) || (w_err < 0.0f && raw > -w_lim)) {
                *yaw_trim = amr_clampf(trim + 2.5f * w_err * dt, -0.60f, 0.60f);
            }
        }
        cmd.w = amr_clampf(raw, -w_lim, w_lim);
    }
    return cmd;
}

static inline AmrCmd amr_navigation_feedback(AmrCmd cmd, float measured_w, float dt)
{
    return amr_navigation_feedback_step(cmd, measured_w, dt, 0);
}

static inline int amr_wheel_pi_duty(float target_mps, float measured_mps, float dt,
                                    float *trim, int *prev_sign)
{
    float target = target_mps * 1000.0f;
    float measured = measured_mps * 1000.0f;
    int sign = (target > 0.0f) - (target < 0.0f);
    float speed_request = (target < 0.0f) ? -target : target;
    float error, scale, candidate, output;

    if (speed_request < 7.0f) sign = 0;
    if (sign != *prev_sign) *trim = 0.0f;
    *prev_sign = sign;
    if (sign == 0) return 0;

    scale = amr_clampf(dt / 0.010f, 0.5f, 3.0f);
    error = speed_request - (float)sign * measured;
    candidate = amr_clampf(*trim + 0.12f * scale * error, -220.0f, 220.0f);
    output = amr_clampf(300.0f + 2.0f * error + candidate, 0.0f, (float)AMR_MAX_DUTY_PERMILLE);
    if (error < 0.0f || output < (float)AMR_MAX_DUTY_PERMILLE) *trim = candidate;
    return sign * (int)output;
}

void amr_vcp_init(void);
void amr_board_set_vcp_lock(void (*lock)(void), void (*unlock)(void));
void amr_vcp_write(const char *text);
void amr_vcp_printf(const char *format, ...);

/* TIM7 free-running microsecond counter used by the I2C and UART drivers. */
void amr_micros_init(void);

void amr_motor_init(void);
void amr_motor_hold(void);
void amr_motor_raw(int left_duty, int right_duty);
void amr_motor_read(int32_t *left, int32_t *right);
void amr_motor_set(float left_mps, float right_mps, float measured_left, float measured_right);
void amr_motor_set_dt(float left_mps, float right_mps, float measured_left, float measured_right,
                      float dt);
bool amr_button_down(void);

#endif
