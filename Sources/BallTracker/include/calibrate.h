// Lens calibration (once per camera) and floor markers (every setup).
#pragma once
#include "vision.h"

#ifdef __cplusplus
extern "C" {
#endif

// Printed sizes, metres. Both prints fit US Letter.
#define HL_BOARD_COLS 7
#define HL_BOARD_ROWS 5
#define HL_BOARD_SQUARE 0.035
#define HL_MARKER_SIZE 0.18

typedef enum { HL_PRINT_LENS_BOARD = 0, HL_PRINT_TEE_MARKER = 1, HL_PRINT_FRONT_MARKER = 2 } HLPrint;
/// Fill width*height grayscale pixels with a printable target.
void hl_print_pixels(HLPrint kind, uint8_t *out, int width, int height);

typedef struct HLLens HLLens;
HLLens *hl_lens_create(int width, int height);
void hl_lens_destroy(HLLens *lens);
/// Returns corners found, or 0 when the view was unusable. Usable views are kept.
int hl_lens_add(HLLens *lens, const uint8_t *gray, int stride);
int hl_lens_views(const HLLens *lens);
/// Returns RMS error in pixels, or -1. Needs at least 8 views.
double hl_lens_solve(HLLens *lens, HLCamera *camera);

/// Find both floor markers and set the camera's pose. `spacing` is the measured distance
/// between marker centres. Returns RMS error in pixels; -1 tee marker missing, -2 front
/// marker missing, -3 no solution.
double hl_place_camera(const uint8_t *gray, int stride, double spacing, HLCamera *camera);

/// Find the resting ball near a click; sets the tee position and camera->radius_scale.
/// Returns 1 on success.
int hl_find_tee(const uint8_t *gray, int stride, double click_u, double click_v,
                HLCamera *camera, double tee[3]);

/// Pixels between the resting ball and where it should be; -1 if no ball is found.
/// A large value means a camera or the tee was bumped.
double hl_tee_shift(const uint8_t *gray, int stride, const HLCamera *camera, const double tee[3]);

/// Rendered-marker check. Returns 1 when all recovered values are within tolerance.
int hl_calibration_test(double *lens_error_pct, double *angle_error_deg, double *position_error_mm);

#ifdef __cplusplus
}
#endif
