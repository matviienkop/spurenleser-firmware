#include "motion_policy.h"
#include <math.h>
#include <string.h>

#define MIN_SAMPLE_US UINT64_C(25000000)
#define MAX_GAP_US UINT64_C(90000000)
#define INITIAL_QUIET_US UINT64_C(60000000)
#define STOP_QUIET_US UINT64_C(180000000)
#define MAX_PLAUSIBLE_SPEED_KMH 200.0

static double distance_m(double lat1, double lon1, double lat2, double lon2)
{
    const double radians = 0.017453292519943295;
    double dlat = (lat2 - lat1) * radians;
    double dlon = (lon2 - lon1) * radians;
    double a = sin(dlat / 2) * sin(dlat / 2) + cos(lat1 * radians) * cos(lat2 * radians) *
               sin(dlon / 2) * sin(dlon / 2);
    if (a > 1) a = 1;
    return 6371000.0 * 2 * atan2(sqrt(a), sqrt(1 - a));
}

void motion_reset(motion_tracker_t *tracker)
{
    memset(tracker, 0, sizeof(*tracker));
    tracker->state = MOTION_UNKNOWN;
}

static void reset_quiet(motion_tracker_t *tracker)
{
    tracker->have_anchor = false;
    tracker->quiet_fixes = 0;
    tracker->quiet_start_us = 0;
}

static void reset_evidence(motion_tracker_t *tracker)
{
    reset_quiet(tracker);
    tracker->moving_segments = 0;
    tracker->have_point = false;
}

motion_state_t motion_observe(motion_tracker_t *tracker, uint64_t now_us, bool valid,
                              double latitude, double longitude, double speed_kmh)
{
    if (!valid) {
        reset_evidence(tracker);
        return tracker->state;
    }
    if (!isfinite(latitude) || !isfinite(longitude) || !isfinite(speed_kmh) ||
        latitude < -90 || latitude > 90 || longitude < -180 || longitude > 180 || speed_kmh < 0) {
        reset_evidence(tracker);
        return tracker->state;
    }

    if (tracker->have_point && now_us <= tracker->last_time_us) return tracker->state;
    uint64_t elapsed = tracker->have_point ? now_us - tracker->last_time_us : 0;
    if (tracker->have_point && elapsed > MAX_GAP_US) {
        reset_quiet(tracker);
        tracker->moving_segments = 0;
        tracker->have_point = false;
    }
    if (tracker->have_point && elapsed < MIN_SAMPLE_US) return tracker->state;

    double distance = tracker->have_point ? distance_m(tracker->last_latitude, tracker->last_longitude,
                                                       latitude, longitude) : 0;
    double measured_speed_kmh = tracker->have_point ? distance / ((double)elapsed / 3600000000.0) / 1000.0 : 0;
    bool plausible = !tracker->have_point || measured_speed_kmh <= MAX_PLAUSIBLE_SPEED_KMH;
    if (!plausible) {
        reset_quiet(tracker);
        tracker->moving_segments = 0;
        return tracker->state;
    }
    bool motion_evidence = tracker->have_point && plausible && speed_kmh >= 1.5 && distance >= 8.0;
    bool quiet = speed_kmh < 1.0 && (!tracker->have_point || (plausible && distance <= 20.0));

    if (motion_evidence) {
        tracker->moving_segments++;
        reset_quiet(tracker);
        if (tracker->moving_segments >= 2) tracker->state = MOTION_MOVING;
    } else {
        tracker->moving_segments = 0;
        if (quiet) {
            if (!tracker->have_anchor) {
                tracker->have_anchor = true;
                tracker->anchor_latitude = latitude;
                tracker->anchor_longitude = longitude;
                tracker->quiet_start_us = now_us;
                tracker->quiet_fixes = 1;
            } else if (distance_m(tracker->anchor_latitude, tracker->anchor_longitude,
                                  latitude, longitude) <= 20.0) {
                tracker->quiet_fixes++;
                uint64_t required = tracker->state == MOTION_MOVING ? STOP_QUIET_US : INITIAL_QUIET_US;
                if (tracker->quiet_fixes >= 3 && now_us - tracker->quiet_start_us >= required)
                    tracker->state = MOTION_STATIONARY;
            } else {
                tracker->anchor_latitude = latitude;
                tracker->anchor_longitude = longitude;
                tracker->quiet_start_us = now_us;
                tracker->quiet_fixes = 1;
            }
        } else {
            reset_quiet(tracker);
        }
    }

    tracker->have_point = true;
    tracker->last_time_us = now_us;
    tracker->last_latitude = latitude;
    tracker->last_longitude = longitude;
    return tracker->state;
}

bool motion_probe_active(const motion_tracker_t *tracker)
{
    return tracker->state != MOTION_STATIONARY;
}
