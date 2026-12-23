// HitLab measurement core. C API so Swift can call it.
//
// World frame (metres): origin on the ground under the tee, +x toward centre
// field, +y toward left field, +z up. Spray angle is positive toward right field.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Pinhole camera with OpenCV-style distortion. World to camera: Xc = R*Xw + t.
typedef struct {
    double fx, fy, cx, cy;
    double k1, k2, p1, p2, k3;
    double R[9];            // row major
    double t[3];
    double radius_scale;    // measured / predicted ball radius; 1 if unknown
    int width, height;
} HLCamera;

typedef struct {
    int cam;
    double t;               // middle of the exposure, seconds
    double u, v, r;         // ball centre and radius, pixels
} HLSighting;

typedef enum { HL_REJECTED = 0, HL_APPROXIMATE = 1, HL_GOOD = 2 } HLQuality;

typedef struct {
    double exit_mph, launch_deg, spray_deg;
    double carry_ft;        // where it first lands
    double total_ft;        // including bounce and roll
    double hang_s;
    double rms_px, clock_offset_ms;
    double p0[3], velocity[3];
    int used;               // sightings used in the fit
    int direction_measured; // 0 when only one camera saw the ball
    int quality;            // HLQuality
    char reason[96];        // why it was rejected or ignored
    int seen[2];            // frames each camera saw the ball in flight
    double contrast[2];     // ball brightness above its surroundings on the tee
} HLHit;

typedef enum { HL_WAITING = 0, HL_ARMED = 1, HL_TRACKING = 2 } HLState;
typedef enum { HL_NOTHING = 0, HL_HIT = 1, HL_MISSED = 2, HL_IGNORED = 3 } HLEvent;

typedef struct HLEngine HLEngine;

/// cameras: 1 or 2. tee: position of the ball resting on the tee.
HLEngine *hl_engine_create(const HLCamera *cameras, int count, const double tee[3]);
void hl_engine_destroy(HLEngine *engine);
/// Feed one 8-bit grayscale frame. Anything but HL_NOTHING fills `hit`: a hit, a swing
/// that could not be measured, or a ball that left the tee without being hit.
HLEvent hl_engine_push(HLEngine *engine, int cam, const uint8_t *gray, int stride, double t, HLHit *hit);
HLState hl_engine_state(const HLEngine *engine);

/// Fit a ball path to sightings. Exposed for testing.
void hl_fit(const HLCamera *cameras, int count, const double tee[3],
            const HLSighting *sightings, int n, HLHit *hit);

/// Fly a ball from a launch condition. Fills up to max_points (x,y,z,t) rows.
/// Returns the number of rows written. carry/total/hang may be NULL.
int hl_flight(double exit_mph, double launch_deg, double spray_deg, double start_height_m,
              double *points, int max_points, double *carry_ft, double *total_ft, double *hang_s);

/// Project a world point. Returns 0 if it is behind the camera.
int hl_project(const HLCamera *cam, const double world[3], double *u, double *v, double *depth);
/// Camera at `eye` looking at `target`, level horizon, given horizontal field of view.
HLCamera hl_camera_look_at(const double eye[3], const double target[3], double hfov_deg, int width, int height);

// --- synthetic tests ---
typedef struct {
    int hits, cameras;
    double min_mph, max_mph, max_spray_deg;
    unsigned seed;
} HLTestConfig;

typedef struct {
    int hits, detected, missed, silent;
    double speed_p50, speed_p95, launch_p50, launch_p95, spray_p50, spray_p95; // absolute errors
    double within_target;   // fraction of all hits within 1.5 mph and 1.5 deg
    double reported_bad;    // fraction of reported hits off by more than 5 mph or 5 deg
} HLTestResult;

void hl_selftest(const HLTestConfig *config, HLTestResult *result);
typedef void (*HLFrameSink)(void *context, int cam, const uint8_t *gray, int width, int height, double t);
/// Render one hit and hand over every frame, for sample clips.
void hl_synthetic_hit(double mph, double launch_deg, double spray_deg, int cameras, unsigned seed,
                      HLCamera *out_cameras, double out_tee[3], HLFrameSink sink, void *context);
/// Practice swings, tee bumps and ball removals. Returns the number of false hits.
int hl_false_trigger_test(int trials, int cameras, unsigned seed);

#ifdef __cplusplus
}
#endif
