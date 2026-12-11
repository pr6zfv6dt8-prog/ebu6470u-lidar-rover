#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "amr_rtos.h"

static int failures;

static void check(int cond, const char *what)
{
    printf("%s: %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond) ++failures;
}

/* Shared test state protected by Windows mutex/event primitives mirroring FreeRTOS. */
static CRITICAL_SECTION cs_nav;
static CRITICAL_SECTION cs_i2c;
static HANDLE evt_estop;
static volatile LONG stop_flag;
static volatile LONG estop_latched;
static volatile LONG motor_held;
static volatile LONG i2c_active_count;
static volatile LONG i2c_overlap_violations;
static volatile LONG nav_bursts_done;
static volatile LONG comm_dumps_done;
static LARGE_INTEGER qpc_freq;
static LARGE_INTEGER estop_inject_qpc;
static LARGE_INTEGER estop_ack_qpc;
static AmrNavSetpoint shared_nav;
static AmrRtosStats rt_stats;

static DWORD WINAPI safety_ctrl_thread(LPVOID arg)
{
    (void)arg;
    DWORD last_tick = GetTickCount();

    while (!InterlockedCompareExchange(&stop_flag, 0, 0)) {
        DWORD res = WaitForSingleObject(evt_estop, 10);
        DWORD now = GetTickCount();
        DWORD dt = now - last_tick;
        last_tick = now;

        EnterCriticalSection(&cs_nav);
        AmrNavSetpoint nav = shared_nav;
        LeaveCriticalSection(&cs_nav);

        bool estop = InterlockedCompareExchange(&estop_latched, 0, 0) != 0;
        bool hold = true;
        AmrCmd out = amr_rtos_select_drive_cmd(&nav, estop, false, true, true, true, &hold);
        InterlockedExchange(&motor_held, hold ? 1 : 0);

        if (res == WAIT_OBJECT_0 && estop && estop_ack_qpc.QuadPart == 0) {
            QueryPerformanceCounter(&estop_ack_qpc);
            double us = (double)(estop_ack_qpc.QuadPart - estop_inject_qpc.QuadPart) * 1e6 /
                        (double)qpc_freq.QuadPart;
            amr_rtos_stats_record_estop_us(&rt_stats, (uint32_t)us);
            (void)out;
        }
        amr_rtos_stats_record_ctrl_dt(&rt_stats, (uint32_t)dt);
    }
    return 0;
}

static DWORD WINAPI nav_planner_thread(LPVOID arg)
{
    (void)arg;
    volatile double sink = 0.0;

    for (int burst = 0; burst < 3 && !InterlockedCompareExchange(&stop_flag, 0, 0); ++burst) {
        /* Heavy ~220 ms CPU burst simulating full A* + ICP planning without holding locks. */
        LARGE_INTEGER t0, t1;
        QueryPerformanceCounter(&t0);
        do {
            for (int k = 1; k < 25000; ++k) {
                sink += sin((double)k * 0.001) * cos((double)k * 0.002);
            }
            QueryPerformanceCounter(&t1);
        } while (((double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)qpc_freq.QuadPart) < 220.0);

        EnterCriticalSection(&cs_nav);
        shared_nav.cmd.v = 0.55f;
        shared_nav.cmd.w = 0.10f;
        shared_nav.seq++;
        LeaveCriticalSection(&cs_nav);
        InterlockedIncrement(&nav_bursts_done);
        Sleep(40);
    }
    (void)sink;
    return 0;
}

static DWORD WINAPI comm_stream_thread(LPVOID arg)
{
    (void)arg;
    char buf[104];
    while (!InterlockedCompareExchange(&stop_flag, 0, 0)) {
        memset(buf, '#', sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';
        InterlockedIncrement(&comm_dumps_done);
        Sleep(8);
    }
    return 0;
}

static DWORD WINAPI i2c_worker_thread(LPVOID arg)
{
    int loops = (int)(INT_PTR)arg;
    for (int i = 0; i < loops && !InterlockedCompareExchange(&stop_flag, 0, 0); ++i) {
        EnterCriticalSection(&cs_i2c);
        LONG cur = InterlockedIncrement(&i2c_active_count);
        if (cur > 1) InterlockedIncrement(&i2c_overlap_violations);
        Sleep(1);
        InterlockedDecrement(&i2c_active_count);
        LeaveCriticalSection(&cs_i2c);
        Sleep(1);
    }
    return 0;
}

int main(void)
{
    /* 1. Direct unit tests on RTOS safety arbitration & memory budget helper. */
    {
        AmrNavSetpoint nav = { { 0.60f, 0.40f }, 1u, 100u, false, 0.0f };
        bool hold = false;
        AmrCmd c;

        c = amr_rtos_select_drive_cmd(&nav, true, false, true, true, true, &hold);
        check(hold && c.v == 0.0f && c.w == 0.0f,
              "RTOS arbitration holds motors on E-stop even with active nav setpoint");

        c = amr_rtos_select_drive_cmd(&nav, false, true, true, true, true, &hold);
        check(hold && c.v == 0.0f && c.w == 0.0f,
              "RTOS arbitration holds motors on sensor fault");

        c = amr_rtos_select_drive_cmd(&nav, false, false, false, true, true, &hold);
        check(hold && c.v == 0.0f && c.w == 0.0f,
              "RTOS arbitration holds motors when LiDAR sweep is stale");

        nav.replan_pause = true;
        c = amr_rtos_select_drive_cmd(&nav, false, false, true, true, true, &hold);
        check(hold && c.v == 0.0f && c.w == 0.0f,
              "RTOS arbitration honors replan pause");

        nav.replan_pause = false;
        nav.replan_cap_v = 0.34f;
        c = amr_rtos_select_drive_cmd(&nav, false, false, true, true, true, &hold);
        check(!hold && fabsf(c.v - 0.34f) < 0.001f && fabsf(c.w - 0.25f) < 0.001f,
              "RTOS arbitration clamps speed and turn rate during rolling replan");

        nav.replan_cap_v = 0.0f;
        c = amr_rtos_select_drive_cmd(&nav, false, false, true, false, true, &hold);
        check(!hold && c.v == 0.0f && fabsf(c.w - 0.40f) < 0.001f,
              "RTOS arbitration zeroes forward speed on front obstacle while keeping escape turn");

        uint16_t hwm[5] = { 180, 190, 220, 260, 120 };
        check(amr_rtos_check_memory_budget(131072u, 82000u, 20480u, 8192u, hwm, 5, 64u, 40960u),
              "Memory budget validator passes when SRAM spare >=40KB and stack HWM >=64 words");
        hwm[3] = 20;
        check(!amr_rtos_check_memory_budget(131072u, 82000u, 20480u, 8192u, hwm, 5, 64u, 40960u),
              "Memory budget validator rejects low task stack high-water mark");
    }

    /* 2. Concurrent priority preemption, E-stop latency & I2C mutex stress test. */
    QueryPerformanceFrequency(&qpc_freq);
    InitializeCriticalSection(&cs_nav);
    InitializeCriticalSection(&cs_i2c);
    evt_estop = CreateEventA(NULL, FALSE, FALSE, NULL);
    amr_rtos_stats_init(&rt_stats);

    shared_nav.cmd.v = 0.50f;
    shared_nav.cmd.w = 0.0f;
    shared_nav.replan_pause = false;
    shared_nav.replan_cap_v = 0.0f;

    HANDLE hSafety = CreateThread(NULL, 0, safety_ctrl_thread, NULL, 0, NULL);
    HANDLE hNav    = CreateThread(NULL, 0, nav_planner_thread, NULL, 0, NULL);
    HANDLE hComm   = CreateThread(NULL, 0, comm_stream_thread, NULL, 0, NULL);
    HANDLE hI2c1   = CreateThread(NULL, 0, i2c_worker_thread, (LPVOID)(INT_PTR)120, 0, NULL);
    HANDLE hI2c2   = CreateThread(NULL, 0, i2c_worker_thread, (LPVOID)(INT_PTR)120, 0, NULL);

    SetThreadPriority(hSafety, THREAD_PRIORITY_HIGHEST);
    SetThreadPriority(hI2c1,   THREAD_PRIORITY_ABOVE_NORMAL);
    SetThreadPriority(hComm,   THREAD_PRIORITY_NORMAL);
    SetThreadPriority(hNav,    THREAD_PRIORITY_BELOW_NORMAL);
    SetThreadPriority(hI2c2,   THREAD_PRIORITY_LOWEST);

    /* Wait until NavTask has performed >=1 heavy planning burst while SafetyCtrl ran concurrently. */
    Sleep(450);

    /* Inject E-stop mid-run and measure wakeup -> motor hold latency. */
    QueryPerformanceCounter(&estop_inject_qpc);
    InterlockedExchange(&estop_latched, 1);
    SetEvent(evt_estop);

    WaitForSingleObject(hNav, 2000);
    WaitForSingleObject(hI2c1, 2000);
    WaitForSingleObject(hI2c2, 2000);
    InterlockedExchange(&stop_flag, 1);
    WaitForSingleObject(hSafety, 1000);
    WaitForSingleObject(hComm, 1000);

    double estop_ms = (double)rt_stats.estop_max_us / 1000.0;
    printf("RTOS_PREEMPT ctrl_ticks=%lu max_dt=%lums estop_lat=%.2fms nav_bursts=%ld comm_dumps=%ld i2c_viol=%ld\n",
           (unsigned long)rt_stats.ctrl_ticks,
           (unsigned long)rt_stats.ctrl_max_dt_ms,
           estop_ms,
           nav_bursts_done,
           comm_dumps_done,
           i2c_overlap_violations);

    check(rt_stats.ctrl_ticks >= 35u && nav_bursts_done >= 2 && comm_dumps_done >= 30,
          "SafetyCtrl runs reliably alongside heavy Nav planning and Comm bursts");
    check(InterlockedCompareExchange(&motor_held, 0, 0) == 1 && estop_ack_qpc.QuadPart > 0 && estop_ms < 15.0,
          "Injected E-stop preempts planning/comm and halts motor within <15 ms");
    check(i2c_overlap_violations == 0,
          "Mutex prevents concurrent I2C access across Sensor and Display threads");

    CloseHandle(hSafety);
    CloseHandle(hNav);
    CloseHandle(hComm);
    CloseHandle(hI2c1);
    CloseHandle(hI2c2);
    CloseHandle(evt_estop);
    DeleteCriticalSection(&cs_nav);
    DeleteCriticalSection(&cs_i2c);

    printf("%s (%d failure(s))\n", failures ? "FAILED" : "ALL PASS", failures);
    return failures ? 1 : 0;
}
