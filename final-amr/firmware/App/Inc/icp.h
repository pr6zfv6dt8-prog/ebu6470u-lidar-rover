#ifndef AMR_ICP_H
#define AMR_ICP_H

#include "amr_types.h"
#include "ogm.h"

typedef enum {
    AMR_ICP_OK = 0,
    AMR_ICP_REJ_FEW_POINTS,
    AMR_ICP_REJ_FEW_MATCHES,
    AMR_ICP_REJ_DEGENERATE,
    AMR_ICP_REJ_HIGH_RMSE,
    AMR_ICP_REJ_RMSE_WORSE,
    AMR_ICP_REJ_JUMP,
    AMR_ICP_REJ_STALE,
    AMR_ICP_REJ_MOTION,
    AMR_ICP_REJ_MAP_SPARSE
} AmrIcpReject;

typedef struct {
    bool valid;
    uint8_t correspondences;
    uint8_t reject_reason;
    float rmse_m;
    float min_eig;
    float dx;
    float dy;
    float dtheta;
} AmrIcpResult;

/*
 * Scan-to-map ICP. `pose` is the odometry prediction in world coordinates and is
 * refined in place. Returns false when the match is not trustworthy; the caller
 * should then keep the odometry pose.
 */
bool amr_icp_update(const AmrMap *map, const AmrScanPoint *scan, int count,
                    AmrPose *pose, AmrIcpResult *result);

#endif
