#include "uvc.h"
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/usb/IOUSBLib.h>
#include <string.h>

enum { SET_CUR = 0x01, GET_CUR = 0x81, GET_MIN = 0x82, GET_MAX = 0x83, GET_DEF = 0x87 };
enum { CT_AE_MODE = 0x02, CT_EXPOSURE_ABSOLUTE = 0x04 };
enum { PU_GAIN = 0x04 };
enum { AE_MANUAL = 0x01, AE_AUTO = 0x02, AE_APERTURE_PRIORITY = 0x08 };

typedef struct {
    IOUSBDeviceInterface **dev;
    uint8_t interface_number, terminal_id, unit_id;   // camera terminal and processing unit
} Control;

static IOUSBDeviceInterface **open_device(uint32_t location) {
    io_iterator_t it = 0;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOUSBHostDevice"), &it)) return NULL;
    IOUSBDeviceInterface **found = NULL;
    for (io_service_t s; !found && (s = IOIteratorNext(it));) {
        uint32_t loc = 0;
        CFTypeRef n = IORegistryEntryCreateCFProperty(s, CFSTR("locationID"), kCFAllocatorDefault, 0);
        if (n) {
            CFNumberGetValue(n, kCFNumberSInt32Type, &loc);
            CFRelease(n);
        }
        if (loc == location) {
            IOCFPlugInInterface **plug = NULL;
            SInt32 score;
            if (!IOCreatePlugInInterfaceForService(s, kIOUSBDeviceUserClientTypeID, kIOCFPlugInInterfaceID,
                                                   &plug, &score) && plug) {
                (*plug)->QueryInterface(plug, CFUUIDGetUUIDBytes(kIOUSBDeviceInterfaceID), (LPVOID *)&found);
                (*plug)->Release(plug);
            }
        }
        IOObjectRelease(s);
    }
    IOObjectRelease(it);
    return found;
}

/// Walk the configuration descriptor for the camera terminal and processing unit IDs.
static int find_control(uint32_t location, Control *c) {
    c->dev = open_device(location);
    if (!c->dev) return 0;
    IOUSBConfigurationDescriptorPtr config = NULL;
    if ((*c->dev)->GetConfigurationDescriptorPtr(c->dev, 0, &config) || !config) return 0;
    const uint8_t *d = (const uint8_t *)config;
    int total = USBToHostWord(config->wTotalLength), in_control = 0;
    for (int i = 0; i + 2 < total && d[i] >= 2 && i + d[i] <= total; i += d[i]) {
        if (d[i + 1] == 0x04 && d[i] >= 9) {                       // interface
            in_control = d[i + 5] == 0x0E && d[i + 6] == 0x01;     // video, control
            if (in_control) c->interface_number = d[i + 2];
        } else if (in_control && d[i + 1] == 0x24 && d[i + 2] == 0x02 && d[i] >= 8 &&
                   (d[i + 4] | d[i + 5] << 8) == 0x0201) {         // camera input terminal
            c->terminal_id = d[i + 3];
        } else if (in_control && d[i + 1] == 0x24 && d[i + 2] == 0x05 && d[i] >= 4) {   // processing unit
            c->unit_id = d[i + 3];
        }
    }
    return c->terminal_id != 0 || c->unit_id != 0;
}

static IOReturn request(Control *c, uint8_t entity, uint8_t req, uint8_t selector, void *data, uint16_t size) {
    IOUSBDevRequest r;
    memset(&r, 0, sizeof r);
    r.bmRequestType = (req & 0x80) ? 0xA1 : 0x21;                  // class, interface
    r.bRequest = req;
    r.wValue = (uint16_t)(selector << 8);
    r.wIndex = (uint16_t)(entity << 8 | c->interface_number);
    r.wLength = size;
    r.pData = data;
    return (*c->dev)->DeviceRequest(c->dev, &r);
}

static void release(Control *c) {
    if (c->dev) (*c->dev)->Release(c->dev);
}

UVCResult uvc_set_exposure(uint32_t location, uint32_t value) {
    UVCResult out = {0};
    out.requested = value;
    Control c = {0};
    if (find_control(location, &c) && c.terminal_id) {
        out.found = 1;
        uint8_t mode = AE_MANUAL;
        out.kern_return = request(&c, c.terminal_id, SET_CUR, CT_AE_MODE, &mode, 1);
        request(&c, c.terminal_id, GET_MIN, CT_EXPOSURE_ABSOLUTE, &out.minimum, 4);
        request(&c, c.terminal_id, GET_MAX, CT_EXPOSURE_ABSOLUTE, &out.maximum, 4);
        if (!out.kern_return) out.kern_return = request(&c, c.terminal_id, SET_CUR, CT_EXPOSURE_ABSOLUTE, &value, 4);
        IOReturn got = request(&c, c.terminal_id, GET_CUR, CT_EXPOSURE_ABSOLUTE, &out.applied, 4);
        if (!out.kern_return) out.kern_return = got;
    }
    release(&c);
    return out;
}

UVCResult uvc_set_auto_exposure(uint32_t location) {
    UVCResult out = {0};
    Control c = {0};
    if (find_control(location, &c) && c.terminal_id) {
        out.found = 1;
        uint8_t mode = AE_APERTURE_PRIORITY;
        out.kern_return = request(&c, c.terminal_id, SET_CUR, CT_AE_MODE, &mode, 1);
        if (out.kern_return) {
            mode = AE_AUTO;
            out.kern_return = request(&c, c.terminal_id, SET_CUR, CT_AE_MODE, &mode, 1);
        }
    }
    release(&c);
    return out;
}

UVCResult uvc_set_gain(uint32_t location, int percent) {
    UVCResult out = {0};
    Control c = {0};
    if (find_control(location, &c) && c.unit_id) {
        uint16_t lo = 0, hi = 0, value = 0, applied = 0;
        out.found = 1;
        out.kern_return = request(&c, c.unit_id, GET_MIN, PU_GAIN, &lo, 2);
        if (!out.kern_return) out.kern_return = request(&c, c.unit_id, GET_MAX, PU_GAIN, &hi, 2);
        if (!out.kern_return) {
            if (percent < 0) {                                      // back to the camera's default
                out.kern_return = request(&c, c.unit_id, GET_DEF, PU_GAIN, &value, 2);
            } else {
                value = (uint16_t)(lo + (hi - lo) * (percent > 100 ? 100 : percent) / 100);
            }
        }
        if (!out.kern_return) out.kern_return = request(&c, c.unit_id, SET_CUR, PU_GAIN, &value, 2);
        if (!out.kern_return) out.kern_return = request(&c, c.unit_id, GET_CUR, PU_GAIN, &applied, 2);
        out.requested = value;
        out.applied = applied;
        out.minimum = lo;
        out.maximum = hi;
    }
    release(&c);
    return out;
}
