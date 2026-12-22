#pragma once

#include <cstdint>

// Battery logging + support JSON export (CrossInk port).
namespace support_export {

// Call from the main loop; cheap when logging is off. Appends a CSV row
// (epoch,uptime_s,percent,usb) to /.crosspoint/battery-log.csv at most
// every 5 minutes and on USB state change. The log restarts past 256KB.
void batteryLogTick(uint16_t percent, bool usbConnected);

// Write /crosspoint-support.json: device, firmware, build, battery and
// a non-secret settings summary. No credentials, tokens or MAC address.
bool exportSupportJson(uint16_t batteryPercent, bool usbConnected);

}  // namespace support_export
