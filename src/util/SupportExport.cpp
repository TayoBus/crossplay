#include "SupportExport.h"

#include <Arduino.h>
#include <BoardConfig.h>
#include <HalStorage.h>
#include <Logging.h>

#include <cstdio>
#include <ctime>
#include <string>

#include "CrossPointSettings.h"

#ifndef CROSSPLAY_BUILD_COMMIT
#define CROSSPLAY_BUILD_COMMIT "unknown"
#endif
#ifndef CROSSPLAY_BUILD_DATE
#define CROSSPLAY_BUILD_DATE "unknown"
#endif
#ifndef CROSSPOINT_VERSION
#define CROSSPOINT_VERSION "unknown"
#endif

namespace {
constexpr const char* kTag = "SUPPORT";
constexpr const char* kBatteryLogPath = "/.crosspoint/battery-log.csv";
constexpr size_t kBatteryLogCap = 256 * 1024;

std::string jsonEscape(const char* text) {
  std::string out;
  for (const char* p = text; *p; p++) {
    if (*p == '"' || *p == '\\') out += '\\';
    if (static_cast<unsigned char>(*p) >= 0x20) out += *p;
  }
  return out;
}
}  // namespace

namespace support_export {

void batteryLogTick(const uint16_t percent, const bool usbConnected) {
  if (!SETTINGS.batteryLogging) return;
  static unsigned long lastLogMs = 0;
  static int lastUsb = -1;
  const unsigned long now = millis();
  const bool usbChanged = lastUsb != (usbConnected ? 1 : 0);
  if (!usbChanged && lastLogMs != 0 && now - lastLogMs < 5UL * 60UL * 1000UL) return;
  lastLogMs = now;
  lastUsb = usbConnected ? 1 : 0;

  Storage.ensureDirectoryExists("/.crosspoint");
  bool needHeader = !Storage.exists(kBatteryLogPath);
  if (!needHeader) {
    HalFile existing;
    if (Storage.openFileForRead(kTag, kBatteryLogPath, existing) && existing.size() > kBatteryLogCap) {
      existing.close();
      Storage.remove(kBatteryLogPath);
      needHeader = true;
    }
  }
  HalFile file;
  if (!Storage.openFileForAppend(kTag, kBatteryLogPath, file)) return;
  char line[96];
  int len = 0;
  if (needHeader) len += snprintf(line + len, sizeof(line) - len, "epoch,uptime_s,percent,usb\n");
  const time_t epoch = time(nullptr);
  len += snprintf(line + len, sizeof(line) - len, "%lld,%lu,%u,%d\n",
                  static_cast<long long>(epoch > 1577836800 ? epoch : 0), now / 1000UL, percent, usbConnected ? 1 : 0);
  file.write(reinterpret_cast<const uint8_t*>(line), static_cast<size_t>(len));
}

bool exportSupportJson(const uint16_t batteryPercent, const bool usbConnected) {
  // Battery log summary: line count + last row.
  int logLines = 0;
  std::string lastRow;
  {
    HalFile log;
    if (Storage.openFileForRead(kTag, kBatteryLogPath, log)) {
      std::string contents;
      char buffer[512];
      while (true) {
        const int read = log.read(reinterpret_cast<uint8_t*>(buffer), sizeof(buffer));
        if (read <= 0) break;
        contents.append(buffer, static_cast<size_t>(read));
        if (contents.size() > kBatteryLogCap + 4096) break;
      }
      for (const char c : contents) {
        if (c == '\n') logLines++;
      }
      const size_t end = contents.find_last_not_of("\r\n");
      if (end != std::string::npos) {
        const size_t start = contents.rfind('\n', end);
        lastRow =
            contents.substr(start == std::string::npos ? 0 : start + 1, end - (start == std::string::npos ? 0 : start));
      }
    }
  }

  char json[1024];
  const int len =
      snprintf(json, sizeof(json),
               "{\n"
               "  \"device\": \"%s\",\n"
               "  \"firmware\": \"%s\",\n"
               "  \"buildCommit\": \"%s\",\n"
               "  \"buildDate\": \"%s\",\n"
               "  \"batteryPercent\": %u,\n"
               "  \"usbConnected\": %s,\n"
               "  \"freeHeap\": %u,\n"
               "  \"uptimeSeconds\": %lu,\n"
               "  \"settings\": {\n"
               "    \"uiTheme\": %u,\n"
               "    \"fontFamily\": %u,\n"
               "    \"fontSize\": %u,\n"
               "    \"textDarkness\": %u,\n"
               "    \"pageNumberMode\": %u,\n"
               "    \"batteryLogging\": %u,\n"
               "    \"readingStatsEnabled\": %u\n"
               "  },\n"
               "  \"batteryLog\": {\"path\": \"%s\", \"rows\": %d, \"lastRow\": \"%s\"}\n"
               "}\n",
               jsonEscape(BoardConfig::ACTIVE.name).c_str(), jsonEscape(CROSSPOINT_VERSION).c_str(),
               jsonEscape(CROSSPLAY_BUILD_COMMIT).c_str(), jsonEscape(CROSSPLAY_BUILD_DATE).c_str(), batteryPercent,
               usbConnected ? "true" : "false", static_cast<unsigned>(ESP.getFreeHeap()), millis() / 1000UL,
               SETTINGS.uiTheme, SETTINGS.fontFamily, SETTINGS.fontPointSize, SETTINGS.textDarkness,
               SETTINGS.pageNumberMode, SETTINGS.batteryLogging, SETTINGS.readingStatsEnabled, kBatteryLogPath,
               logLines > 0 ? logLines - 1 : 0, jsonEscape(lastRow.c_str()).c_str());
  if (len <= 0 || len >= static_cast<int>(sizeof(json))) return false;
  HalFile file;
  if (!Storage.openFileForWrite(kTag, "/crosspoint-support.json", file)) {
    LOG_ERR(kTag, "Could not write support JSON");
    return false;
  }
  return file.write(reinterpret_cast<const uint8_t*>(json), static_cast<size_t>(len)) == static_cast<size_t>(len);
}

}  // namespace support_export
