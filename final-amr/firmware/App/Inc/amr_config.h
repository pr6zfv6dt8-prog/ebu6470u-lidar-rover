#ifndef AMR_CONFIG_H
#define AMR_CONFIG_H

/* 4.8 m x 4.8 m working area, 5 cm cells, origin (-0.65,-0.65).
 * The start cell centre is placed at (0.35,0.35) so the 3.5 m arena unfolds
 * into +x/+y instead of running off the edge of the grid. */
#define AMR_MAP_W 96
#define AMR_MAP_H 96
#define AMR_MAP_RES 0.05f
#define AMR_MAP_OX (-0.65f)
#define AMR_MAP_OY (-0.65f)

#define AMR_ARENA_SIZE_M 3.50f

#define AMR_ROBOT_RADIUS_M 0.110f
#define AMR_INFLATE_M 0.150f

#define AMR_LIDAR_MAX_M 4.0f
#define AMR_LIDAR_MIN_M 0.10f
#define AMR_SCAN_MAX 240
#define AMR_FRONT_STOP_M 0.25f

#define AMR_PATH_MAX 256

#define AMR_CTRL_DT 0.020f
#define AMR_REPLAN_PERIOD 2.50f
#ifndef AMR_ENABLE_ICP
#define AMR_ENABLE_ICP 1
#endif

#define AMR_ICP_PERIOD_S 0.25f
#define AMR_ICP_MAX_AGE_MS 250u
#define AMR_ICP_MAX_SWEEP_MOVE_M 0.14f
#define AMR_ICP_MAX_SWEEP_TURN_RAD 0.12f
#define AMR_ICP_MAX_RAW_XY_M 0.12f
#define AMR_ICP_MAX_RAW_TH_RAD 0.10f
#define AMR_ICP_GAIN_XY 0.35f
#define AMR_ICP_MAX_STEP_XY_M 0.025f
#define AMR_ICP_GAIN_TH 0.35f
#define AMR_ICP_MAX_STEP_TH_RAD 0.025f
#define AMR_ICP_MIN_EIG 0.045f

#define AMR_V_MAX 0.60f
#define AMR_V_MIN (-0.15f)
#define AMR_W_MAX 3.10f
#define AMR_A_MAX 1.20f
#define AMR_ALPHA_MAX 6.0f

#define AMR_GOAL_TOL_M 0.220f
#define AMR_WAYPOINT_TOL_M 0.120f

/* Log-odds update values (int8 fixed point, 100 = saturated). */
#define AMR_LO_HIT 12
#define AMR_LO_MISS (-2)
#define AMR_LO_MIN (-100)
#define AMR_LO_MAX 100
#define AMR_LO_OCCUPIED 10
#define AMR_LO_FREE (-15)

#endif
