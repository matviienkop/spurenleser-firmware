#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    MOTION_UNKNOWN,
    MOTION_STATIONARY,
    MOTION_MOVING
} motion_state_t;

typedef struct {
    motion_state_t state;
    bool have_point;
    uint64_t last_time_us;
    double last_latitude;
    double last_longitude;
    bool have_anchor;
    double anchor_latitude;
    double anchor_longitude;
    uint64_t quiet_start_us;
    unsigned quiet_fixes;
    unsigned moving_segments;
} motion_tracker_t;

void motion_reset(motion_tracker_t *tracker);
motion_state_t motion_observe(motion_tracker_t *tracker, uint64_t now_us, bool valid,
                              double latitude, double longitude, double speed_kmh);
bool motion_probe_active(const motion_tracker_t *tracker);
