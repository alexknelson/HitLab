// Manual exposure for USB (UVC) cameras. AVFoundation usually does not offer it for
// external cameras on macOS, so send the standard UVC control request over IOKit.
#pragma once
#include <stdint.h>

typedef struct {
    int found;              // camera's control interface was located
    int kern_return;        // last IOKit result, 0 = success
    uint32_t requested, applied, minimum, maximum;  // exposure in 100 us units; gain in camera units
} UVCResult;

/// location: USB locationID, the top 32 bits of AVCaptureDevice.uniqueID for UVC cameras.
UVCResult uvc_set_exposure(uint32_t location, uint32_t exposure_100us);
/// Restore automatic exposure.
UVCResult uvc_set_auto_exposure(uint32_t location);
/// Sensor gain as a percentage of the camera's range. -1 restores the default.
UVCResult uvc_set_gain(uint32_t location, int percent);
