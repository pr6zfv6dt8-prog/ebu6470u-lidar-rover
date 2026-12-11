#ifndef AMR_RTOS_H
#define AMR_RTOS_H

#include "amr_bt.h"
#include "amr_types.h"

#include <stdbool.h>
#include <stdint.h>

enum {
    AMR_RTOS_TASK_SAFETY = 0,
    AMR_RTOS_TASK_SENSOR = 1,
    AMR_RTOS_TASK_COMM   = 2,
    AMR_RTOS_TASK_NAV    = 3,
    AMR_RTOS_TASK_DISP   = 4,
    AMR_RTOS_TASK_COUNT  = 5
};

typedef struct {
    AmrBtCommand cmd;
    float x;
    float y;
    float z;
    uint32_t rx_tick_ms;
} AmrBtMsg;

typedef struct {
    AmrCmd cmd;
    uint32_t seq;
    uint32_t tick_ms;
    bool replan_pause;
    float replan_cap_v;
} AmrNavSetpoint;

typedef struct {
    uint32_t seq;
    uint32_t started_ms;
    uint32_t completed_ms;
} AmrSweepNotice;

typedef struct {
    uint32_t ctrl_ticks;
    uint32_t ctrl_max_dt_ms;
    uint32_t estop_count;
    uint32_t estop_max_us;
    uint32_t free_heap_bytes;
    uint32_t min_free_heap_bytes;
    uint16_t stack_hwm_words[AMR_RTOS_TASK_COUNT];
    uint8_t task_count;
} AmrRtosStats;

void amr_rtos_stats_init(AmrRtosStats *stats);
void amr_rtos_stats_record_ctrl_dt(AmrRtosStats *stats, uint32_t dt_ms);
void amr_rtos_stats_record_estop_us(AmrRtosStats *stats, uint32_t latency_us);

/* Deterministic safety/motion arbitration executed by SafetyCtrlTask. */
AmrCmd amr_rtos_select_drive_cmd(const AmrNavSetpoint *nav, bool estop_latched,
                                 bool sensor_fault, bool sweep_recent,
                                 bool forward_clear, bool started,
                                 bool *hold_motor);

/* Verify static + FreeRTOS heap/stack headroom against STM32F446RE 128 KB SRAM. */
bool amr_rtos_check_memory_budget(uint32_t total_ram_bytes, uint32_t static_ram_bytes,
                                  uint32_t heap_bytes, uint32_t min_free_heap,
                                  const uint16_t *hwm_words, int n_tasks,
                                  uint32_t min_hwm_words, uint32_t min_spare_ram_bytes);

#endif
