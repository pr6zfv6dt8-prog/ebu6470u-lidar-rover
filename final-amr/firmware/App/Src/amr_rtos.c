#include "amr_rtos.h"

#include <string.h>

void amr_rtos_stats_init(AmrRtosStats *stats)
{
    if (!stats) return;
    memset(stats, 0, sizeof(*stats));
    stats->task_count = AMR_RTOS_TASK_COUNT;
}

void amr_rtos_stats_record_ctrl_dt(AmrRtosStats *stats, uint32_t dt_ms)
{
    if (!stats) return;
    ++stats->ctrl_ticks;
    if (dt_ms > stats->ctrl_max_dt_ms) {
        stats->ctrl_max_dt_ms = dt_ms;
    }
}

void amr_rtos_stats_record_estop_us(AmrRtosStats *stats, uint32_t latency_us)
{
    if (!stats) return;
    ++stats->estop_count;
    if (latency_us > stats->estop_max_us) {
        stats->estop_max_us = latency_us;
    }
}

AmrCmd amr_rtos_select_drive_cmd(const AmrNavSetpoint *nav, bool estop_latched,
                                 bool sensor_fault, bool sweep_recent,
                                 bool forward_clear, bool started,
                                 bool *hold_motor)
{
    AmrCmd cmd = { 0.0f, 0.0f };

    if (hold_motor) *hold_motor = true;
    if (!started || estop_latched || sensor_fault || !sweep_recent || !nav) {
        return cmd;
    }
    if (nav->replan_pause) {
        return cmd;
    }

    cmd = nav->cmd;
    if (nav->replan_cap_v > 0.0f && cmd.v > nav->replan_cap_v) {
        cmd.v = nav->replan_cap_v;
        cmd.w = amr_clampf(cmd.w, -0.25f, 0.25f);
    }
    if (cmd.v > 0.0f && !forward_clear) {
        cmd.v = 0.0f;
    }
    if (cmd.v == 0.0f && cmd.w == 0.0f) {
        return cmd;
    }

    if (hold_motor) *hold_motor = false;
    return cmd;
}

bool amr_rtos_check_memory_budget(uint32_t total_ram_bytes, uint32_t static_ram_bytes,
                                  uint32_t heap_bytes, uint32_t min_free_heap,
                                  const uint16_t *hwm_words, int n_tasks,
                                  uint32_t min_hwm_words, uint32_t min_spare_ram_bytes)
{
    if (static_ram_bytes > total_ram_bytes) return false;
    if ((total_ram_bytes - static_ram_bytes) < min_spare_ram_bytes) return false;
    if (min_free_heap > heap_bytes) return false;
    if (!hwm_words || n_tasks <= 0) return false;
    for (int i = 0; i < n_tasks; ++i) {
        if ((uint32_t)hwm_words[i] < min_hwm_words) {
            return false;
        }
    }
    return true;
}
