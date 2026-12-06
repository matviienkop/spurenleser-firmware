#include "motion_policy.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

#define S UINT64_C(1000000)

static motion_state_t observe(motion_tracker_t *tracker, unsigned seconds, double east_m, double speed)
{
    return motion_observe(tracker, (uint64_t)seconds * S, true, 52.0, 21.0 + east_m / 68000.0, speed);
}

static motion_state_t observe_ms(motion_tracker_t *tracker, uint64_t milliseconds, double east_m, double speed)
{
    return motion_observe(tracker, milliseconds * 1000, true, 52.0, 21.0 + east_m / 68000.0, speed);
}

int main(void)
{
    motion_tracker_t tracker;
    motion_reset(&tracker);
    assert(motion_observe(&tracker, 0, true, 52, 21, 0) == MOTION_UNKNOWN);
    assert(observe(&tracker, 30, 0, 0) == MOTION_UNKNOWN);
    assert(observe(&tracker, 60, 2, 0.2) == MOTION_STATIONARY);
    assert(!motion_probe_active(&tracker));

    motion_reset(&tracker);
    assert(observe_ms(&tracker, 0, 0, 0) == MOTION_UNKNOWN);
    assert(observe_ms(&tracker, 29900, 0, 0) == MOTION_UNKNOWN);
    assert(observe_ms(&tracker, 59800, 0, 0) == MOTION_UNKNOWN);
    assert(observe_ms(&tracker, 89700, 0, 0) == MOTION_STATIONARY);

    motion_reset(&tracker);
    observe(&tracker, 0, 0, 0);
    assert(observe(&tracker, 30, 12, 2.0) == MOTION_UNKNOWN);
    assert(observe(&tracker, 60, 25, 2.0) == MOTION_MOVING);
    assert(motion_probe_active(&tracker));

    motion_reset(&tracker);
    observe(&tracker, 0, 0, 0);
    assert(observe(&tracker, 30, 12, 2.0) == MOTION_UNKNOWN);
    assert(observe(&tracker, 60, 1, 0.2) == MOTION_UNKNOWN);
    assert(observe(&tracker, 90, 2, 0.2) == MOTION_UNKNOWN);
    assert(observe(&tracker, 120, 3, 0.2) == MOTION_STATIONARY);

    motion_reset(&tracker);
    observe(&tracker, 0, 0, 0);
    assert(observe(&tracker, 30, 0, 0) == MOTION_UNKNOWN);
    assert(motion_observe(&tracker, 45 * S, true, NAN, 21, 0) == MOTION_UNKNOWN);
    assert(observe(&tracker, 60, 0, 0) == MOTION_UNKNOWN);
    assert(observe(&tracker, 90, 0, 0) == MOTION_UNKNOWN);
    assert(observe(&tracker, 120, 0, 0) == MOTION_STATIONARY);

    motion_reset(&tracker);
    observe(&tracker, 0, 0, 0);
    observe(&tracker, 30, 12, 2.0);
    assert(observe(&tracker, 60, 25, 2.0) == MOTION_MOVING);
    assert(motion_observe(&tracker, 90 * S, false, 0, 0, 0) == MOTION_MOVING);
    assert(observe(&tracker, 120, 25, 0.1) == MOTION_MOVING);
    assert(observe(&tracker, 240, 26, 0.1) == MOTION_MOVING);
    assert(observe(&tracker, 300, 27, 0.1) == MOTION_MOVING);
    assert(observe(&tracker, 360, 28, 0.1) == MOTION_MOVING);
    assert(observe(&tracker, 420, 29, 0.1) == MOTION_STATIONARY);

    motion_reset(&tracker);
    observe(&tracker, 0, 0, 0);
    assert(observe(&tracker, 30, 12, 2.0) == MOTION_UNKNOWN);
    assert(observe(&tracker, 150, 25, 2.0) == MOTION_UNKNOWN);
    assert(observe(&tracker, 180, 26, 0.1) == MOTION_UNKNOWN);

    motion_reset(&tracker);
    observe(&tracker, 0, 0, 0);
    assert(motion_observe(&tracker, 30 * S, true, 60.0, 40.0, 2.0) == MOTION_UNKNOWN);
    assert(observe(&tracker, 60, 12, 2.0) == MOTION_UNKNOWN);
    assert(observe(&tracker, 90, 25, 2.0) == MOTION_MOVING);

    motion_reset(&tracker);
    observe(&tracker, 0, 0, 0);
    assert(observe(&tracker, 30, 12, 2.0) == MOTION_UNKNOWN);
    assert(observe(&tracker, 60, 25, 2.0) == MOTION_MOVING);
    assert(observe(&tracker, 60, 40, 4.0) == MOTION_MOVING);
    assert(observe(&tracker, 90, 40, 0.1) == MOTION_MOVING);
    puts("motion policy tests passed");
}
