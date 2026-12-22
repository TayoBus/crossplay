#include "BootActivity.h"

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>

#include "CrossPointSettings.h"
#include "fontIds.h"
#include "images/Logo120.h"

void BootActivity::onEnter() {
  Activity::onEnter();

  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();

  // Custom boot screen (CrossInk port): /boot.bmp on the SD root,
  // fit-centred. Any failure falls through to the default logo.
  if (SETTINGS.customBootScreen) {
    HalFile file;
    if (Storage.openFileForRead("BOOT", "/boot.bmp", file)) {
      Bitmap bitmap(file);
      if (bitmap.parseHeaders() == BmpReaderError::Ok && bitmap.getWidth() > 0 && bitmap.getHeight() > 0) {
        const float ratio = static_cast<float>(bitmap.getWidth()) / static_cast<float>(bitmap.getHeight());
        const float screenRatio = static_cast<float>(pageWidth) / static_cast<float>(pageHeight);
        int x = 0;
        int y = 0;
        if (bitmap.getWidth() > pageWidth || bitmap.getHeight() > pageHeight) {
          if (ratio > screenRatio) {
            y = static_cast<int>((pageHeight - pageWidth / ratio) / 2);
          } else {
            x = static_cast<int>((pageWidth - pageHeight * ratio) / 2);
          }
        } else {
          x = (pageWidth - bitmap.getWidth()) / 2;
          y = (pageHeight - bitmap.getHeight()) / 2;
        }
        renderer.clearScreen();
        if (renderer.drawBitmap(bitmap, x, y, pageWidth, pageHeight, 0.0f, 0.0f)) {
          renderer.displayBuffer();
          return;
        }
      } else {
        LOG_ERR("BOOT", "Custom boot image /boot.bmp did not parse");
      }
    }
  }

  renderer.clearScreen();
  renderer.drawImage(Logo120, (pageWidth - 120) / 2, (pageHeight - 120) / 2, 120, 120);
  renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 70, tr(STR_CROSSPLAY), true, EpdFontFamily::BOLD);
  renderer.drawCenteredText(SMALL_FONT_ID, pageHeight / 2 + 95, tr(STR_BOOTING));
  renderer.drawCenteredText(SMALL_FONT_ID, pageHeight - 30, CROSSPOINT_VERSION);
  renderer.displayBuffer();
}
