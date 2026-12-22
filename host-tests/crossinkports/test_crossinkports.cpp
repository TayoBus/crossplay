// Host tests for the CrossInk port decision logic (src/util/CrossInkPortCore.h).
#include <cassert>
#include <cstdio>

#include "CrossInkPortCore.h"
#include "Epub/PageList.h"
#include "GlyphBitmap.h"
#include "IndonesianHyphenation.h"

using namespace crossinkport;

int main() {
  // Dark Mode Schedule: wrapping window 19:00 -> 07:00.
  assert(darkScheduleActive(19 * 60, 19 * 60, 7 * 60));
  assert(darkScheduleActive(23 * 60 + 59, 19 * 60, 7 * 60));
  assert(darkScheduleActive(0, 19 * 60, 7 * 60));
  assert(darkScheduleActive(6 * 60 + 59, 19 * 60, 7 * 60));
  assert(!darkScheduleActive(7 * 60, 19 * 60, 7 * 60));
  assert(!darkScheduleActive(12 * 60, 19 * 60, 7 * 60));
  assert(!darkScheduleActive(18 * 60 + 59, 19 * 60, 7 * 60));
  // Non-wrapping window and the equal-endpoints no-window rule.
  assert(darkScheduleActive(10 * 60, 9 * 60, 17 * 60));
  assert(!darkScheduleActive(17 * 60, 9 * 60, 17 * 60));
  assert(!darkScheduleActive(10 * 60, 10 * 60, 10 * 60));
  // Schedule off or no clock: manual toggle stands.
  assert(effectiveInverted(true, false, true, 12 * 60, 19, 7));
  assert(!effectiveInverted(false, false, true, 20 * 60, 19, 7));
  assert(effectiveInverted(true, true, false, 12 * 60, 19, 7));
  // Schedule on with clock: window decides, manual ignored.
  assert(effectiveInverted(false, true, true, 20 * 60, 19, 7));
  assert(!effectiveInverted(true, true, true, 12 * 60, 19, 7));

  // Ruled Lines dot pitch: Light sparse, Dark dense, off/invalid none.
  assert(ruledLineStep(0) == 0);
  assert(ruledLineStep(1) == 4);
  assert(ruledLineStep(2) == 2);
  assert(ruledLineStep(3) == 1);
  assert(ruledLineStep(4) == 0);

  // Long-press cover grid index (3x2 grid under the hero, 7 books max).
  assert(coverGridIndexAt(10, 10, 0, 0, 300, 200, 3, 2, 7) == 1);
  assert(coverGridIndexAt(150, 10, 0, 0, 300, 200, 3, 2, 7) == 2);
  assert(coverGridIndexAt(299, 199, 0, 0, 300, 200, 3, 2, 7) == 6);
  assert(coverGridIndexAt(299, 199, 0, 0, 300, 200, 3, 2, 4) == -1);
  assert(coverGridIndexAt(10, 10, 0, 0, 0, 200, 3, 2, 7) == -1);

  // Line spacing percent: clamp 70-200, legacy enum migration.
  assert(clampLineHeightPercent(50) == 70);
  assert(clampLineHeightPercent(120) == 120);
  assert(clampLineHeightPercent(250) == 200);
  assert(legacyLineHeightPercent(0) == 100);
  assert(legacyLineHeightPercent(2) == 120);
  assert(legacyLineHeightPercent(6) == 175);
  assert(legacyLineHeightPercent(99) == 120);
  assert(legacyLineHeightPercent(-1) == 120);
  // Margin split migration: split wins, legacy seeds, range clamped.
  assert(migratedMargin(true, 20, 5, 5, 40) == 20);
  assert(migratedMargin(false, 0, 15, 5, 40) == 15);
  assert(migratedMargin(false, 0, 100, 5, 40) == 40);
  assert(migratedMargin(true, 1, 15, 5, 40) == 5);

  // Time Left: pace from eligible pages, gated like WPM, rounds up.
  assert(timeLeftMinutes(10, 300, 5) == 10);  // 60s/page x 10 pages
  assert(timeLeftMinutes(1, 90, 3) == 1);     // 30s -> 1 min minimum
  assert(timeLeftMinutes(10, 300, 2) == 0);   // not enough samples
  assert(timeLeftMinutes(0, 300, 5) == 0);
  assert(timeLeftMinutes(10, 0, 5) == 0);
  // Book remaining pages from chapter share + progress.
  assert(bookRemainingPages(20, 0.1f, 50.0f) == 100);
  assert(bookRemainingPages(20, 0.1f, 100.0f) == 0);
  assert(bookRemainingPages(20, 0.001f, 50.0f) == 0);
  assert(bookRemainingPages(0, 0.1f, 50.0f) == 0);

  // Prepare Books While Charging: every gate must hold, budget included.
  assert(prepareBooksAllowed(true, true, 80, false, 0));
  assert(!prepareBooksAllowed(false, true, 80, false, 0));  // opt-in, default off
  assert(!prepareBooksAllowed(true, false, 80, false, 0));  // charging only
  assert(!prepareBooksAllowed(true, true, 19, false, 0));   // low battery aborts
  assert(prepareBooksAllowed(true, true, 20, false, 0));
  assert(!prepareBooksAllowed(true, true, 80, true, 0));  // never on unattended sleep
  assert(!prepareBooksAllowed(true, true, 80, false, kPrepareBooksBudgetMs));

  // Per-book override mask: only differing fields persist per book.
  {
    const uint8_t global[] = {14, 120, 5, 0};
    const uint8_t same[] = {14, 120, 5, 0};
    const uint8_t changed[] = {16, 120, 5, 1};
    assert(perBookOverrideMask(global, same, 4) == 0);
    assert(perBookOverrideMask(global, changed, 4) == ((1u << 0) | (1u << 3)));
    assert(perBookOverrideMask(global, changed, 0) == 0);
  }

  // Chord latch: fires once, re-arms only after both buttons release.
  {
    ChordLatch latch;
    assert(!latch.update(false, true));   // one button down
    assert(latch.update(true, true));     // chord fires
    assert(!latch.update(true, true));    // held: no repeat
    assert(!latch.update(false, true));   // one released: still latched
    assert(!latch.update(true, true));    // re-pressed before full release
    assert(!latch.update(false, false));  // both released: re-arm
    assert(latch.update(true, true));
  }
  // Quick Lock unlocks only via the chord that locked it.
  assert(quickLockUnlocks(true, 0, 0));
  assert(!quickLockUnlocks(true, 0, 1));
  assert(!quickLockUnlocks(false, 0, 0));

  // @font-face parsing: family/style/src, fallbacks, weight numbers.
  {
    const std::string css =
        "@font-face { font-family: 'Book Serif'; src: url(../fonts/serif.ttf) format('truetype'); }"
        "@font-face{font-family:Book Serif, serif;font-weight:700;font-style:italic;"
        "src:url(\"../fonts/serif-bi.otf\");}"
        "@font-face { font-family: Other; src: local('Other'); }"
        "body { font-family: 'Book Serif'; }";
    const auto rules = parseFontFaceRules(css);
    assert(rules.size() == 2);
    assert(rules[0].family == "Book Serif" && rules[0].style == 0);
    assert(rules[0].src == "../fonts/serif.ttf");
    assert(rules[1].family == "Book Serif" && rules[1].style == 3);
    assert(rules[1].src == "../fonts/serif-bi.otf");
    assert(resolveEpubHref("OEBPS/styles/main.css", "../fonts/serif.ttf") == "OEBPS/fonts/serif.ttf");
    assert(resolveEpubHref("main.css", "fonts/a.ttf?v=2#x") == "fonts/a.ttf");
    assert(resolveEpubHref("main.css", "../../escape.ttf").empty());
    assert(resolveEpubHref("main.css", "https://example.com/a.ttf").empty());
    assert(resolveEpubHref("main.css", "data:font/ttf;base64,AAAA").empty());
    assert(publisherFontExtensionOk("a/B.TTF"));
    assert(publisherFontExtensionOk("a/b.otf"));
    assert(!publisherFontExtensionOk("a/b.woff2"));
  }

  // Indonesian syllabification breaks.
  {
    auto breaks = [](const char* word) {
      std::vector<uint32_t> cps;
      for (const char* p = word; *p; p++) cps.push_back(static_cast<uint8_t>(*p));
      std::string out;
      size_t prev = 0;
      for (const size_t idx : indonesian_hyphenation::breakIndexes(cps)) {
        out += std::string(word).substr(prev, idx - prev) + "-";
        prev = idx;
      }
      out += std::string(word).substr(prev);
      return out;
    };
    assert(breaks("menggunakan") == "meng-gu-na-kan");
    assert(breaks("pembelajaran") == "pem-be-la-ja-ran");
    assert(breaks("bermain") == "ber-main");
    assert(breaks("sekolah") == "se-ko-lah");
    assert(breaks("membaca") == "mem-ba-ca");
    assert(breaks("tangan") == "ta-ngan");
    assert(breaks("instrumen") == "in-stru-men");
    assert(breaks("saudara") == "sau-da-ra");
    assert(breaks("biasa") == "bi-a-sa");
    assert(breaks("perpustakaan") == "per-pus-ta-ka-an");
    assert(breaks("buku") == "bu-ku");
    assert(breaks("air") == "air");
  }

  // Edge gestures: vertical edge swipes only.
  assert(edgeGestureClassify(10, 600, 20, 300, 800, 1000) == 1);    // left-up
  assert(edgeGestureClassify(10, 300, 20, 600, 800, 1000) == 2);    // left-down
  assert(edgeGestureClassify(790, 600, 780, 300, 800, 1000) == 3);  // right-up
  assert(edgeGestureClassify(790, 300, 780, 600, 800, 1000) == 4);  // right-down
  assert(edgeGestureClassify(400, 600, 400, 300, 800, 1000) == 0);  // mid-screen
  assert(edgeGestureClassify(10, 500, 300, 450, 800, 1000) == 0);   // horizontal (Back/page)
  assert(edgeGestureClassify(10, 500, 15, 470, 800, 1000) == 0);    // too short
  // Font size stepping clamps at the ends.
  {
    const uint8_t sizes[] = {12, 14, 16, 18};
    assert(fontSizeStep(sizes, 4, 14, 1) == 16);
    assert(fontSizeStep(sizes, 4, 14, -1) == 12);
    assert(fontSizeStep(sizes, 4, 18, 1) == 18);
    assert(fontSizeStep(sizes, 4, 12, -1) == 12);
    assert(fontSizeStep(sizes, 4, 15, 1) == 16);
    assert(fontSizeStep(sizes, 4, 15, -1) == 14);
  }
  assert(pinchStepDirection(1.3f) == 1);
  assert(pinchStepDirection(0.7f) == -1);
  assert(pinchStepDirection(1.05f) == 0);

  // Text Darkness plane levels: Normal / Dark / Darker.
  assert(glyphBitmap::levelsFor(glyphBitmap::Plane::BW, 0) == 0x0e);
  assert(glyphBitmap::levelsFor(glyphBitmap::Plane::BW, 2) == 0x0e);
  assert(glyphBitmap::levelsFor(glyphBitmap::Plane::GrayMSB, 0) == 0x06);
  assert(glyphBitmap::levelsFor(glyphBitmap::Plane::GrayLSB, 0) == 0x04);
  assert(glyphBitmap::levelsFor(glyphBitmap::Plane::GrayMSB, 1) == 0x02);
  assert(glyphBitmap::levelsFor(glyphBitmap::Plane::GrayLSB, 1) == 0x02);
  assert(glyphBitmap::levelsFor(glyphBitmap::Plane::GrayMSB, 2) == 0x00);
  assert(glyphBitmap::levelsFor(glyphBitmap::Plane::GrayLSB, 2) == 0x00);

  // Publisher page-list parsing (nav + NCX) and label selection.
  {
    const auto nav = pagelist::parse(
        "<nav epub:type=\"toc\"><ol><li><a href=\"c1.xhtml\">Chapter 1</a></li></ol></nav>"
        "<nav epub:type=\"page-list\"><ol>"
        "<li><a href=\"c1.xhtml#pg1\">1</a></li>"
        "<li><a href=\"c1.xhtml#pg2\">2</a></li>"
        "<li><a href=\"c2.xhtml#pg3\">iii</a></li></ol></nav>");
    assert(nav.size() == 3);
    assert(nav[0].href == "c1.xhtml#pg1" && nav[0].label == "1");
    assert(nav[2].label == "iii");
    const auto ncx = pagelist::parse(
        "<pageList><pageTarget type=\"normal\" value=\"7\"><navLabel><text>7</text></navLabel>"
        "<content src=\"c3.xhtml#pg7\"/></pageTarget></pageList>");
    assert(ncx.size() == 1 && ncx[0].href == "c3.xhtml#pg7" && ncx[0].label == "7");
    assert(pagelist::parse("<nav><ol><li><a href=\"x\">y</a></li></ol></nav>").empty());
    const std::vector<std::pair<int, std::string>> resolved = {{0, "1"}, {0, "2"}, {2, "iii"}};
    assert(pagelist::labelFor(resolved, 0, 0.0f) == "1");
    assert(pagelist::labelFor(resolved, 0, 0.75f) == "2");
    assert(pagelist::labelFor(resolved, 1, 0.5f) == "2");
    assert(pagelist::labelFor(resolved, 2, 0.0f) == "2");
    assert(pagelist::labelFor(resolved, 5, 0.0f) == "iii");
    assert(pagelist::labelFor({}, 0, 0.0f).empty());
  }
  // Stable page numbers clamp and count up by fixed bytes.
  assert(pagelist::stablePage(0, 0) == std::make_pair(0, 0));
  assert(pagelist::stablePage(0, 2048) == std::make_pair(1, 1));
  assert(pagelist::stablePage(2048, 10000) == std::make_pair(2, 5));
  assert(pagelist::stablePage(999999, 10000) == std::make_pair(5, 5));

  // Word-hold action mapping + dictionary fallback choice.
  assert(wordHoldActionFor(0) == 0);
  assert(wordHoldActionFor(1) == 1);
  assert(wordHoldActionFor(3) == 3);
  assert(wordHoldActionFor(9) == 0);
  assert(dictionaryFallbackIndex(true, 2) == -2);
  assert(dictionaryFallbackIndex(false, 2) == 0);
  assert(dictionaryFallbackIndex(false, 0) == -1);

  // EPUB render mode overrides.
  {
    bool embedded = true;
    int image = 0;
    renderModeOverrides(0, true, 0, embedded, image);
    assert(embedded && image == 0);
    renderModeOverrides(1, true, 0, embedded, image);
    assert(!embedded && image == 1);
    renderModeOverrides(2, true, 3, embedded, image);
    assert(!embedded && image == 2);
    renderModeOverrides(9, false, 2, embedded, image);
    assert(!embedded && image == 2);
  }

  // Screen calibration: identity defaults, apply, and solve.
  assert(touchCalOffsetPx(4) == 0 && touchCalScalePercent(2) == 100);
  {
    int x = 100, y = 200;
    calibrateTouchPoint(x, y, 800, 1000, 4, 4, 2, 2);
    assert(x == 100 && y == 200);
    calibrateTouchPoint(x, y, 800, 1000, 6, 2, 2, 2);  // +10, -10 px
    assert(x == 110 && y == 190);
  }
  {
    // Taps land 10px right and 5px low, spans correct: offset -10/+5...
    const int tx[4] = {80, 720, 720, 80};
    const int ty[4] = {100, 100, 900, 900};
    const int mx[4] = {90, 730, 730, 90};
    const int my[4] = {95, 95, 895, 895};
    const auto solved = solveTouchCalibration(tx, ty, mx, my, 0, 0, 100, 100);
    assert(touchCalOffsetPx(solved.offsetXStep) == -10);
    assert(touchCalOffsetPx(solved.offsetYStep) == 5);
    assert(touchCalScalePercent(solved.scaleXStep) == 100);
    // Spans 10% short: scale up to 110 (clamped step).
    const int sx[4] = {112, 688, 688, 112};
    const auto scaled = solveTouchCalibration(tx, ty, sx, ty, 0, 0, 100, 100);
    assert(touchCalScalePercent(scaled.scaleXStep) == 110);
  }

  // Library filters: format, genre folder substring, hide-finished.
  assert(libraryPathMatchesFilters("/Fantasy/Author/Book.epub", 0, "", false, false));
  assert(libraryPathMatchesFilters("/Fantasy/Author/Book.EPUB", 1, "", false, false));
  assert(!libraryPathMatchesFilters("/Fantasy/Author/Book.xtc", 1, "", false, false));
  assert(libraryPathMatchesFilters("/a/b.xtch", 2, "", false, false));
  assert(libraryPathMatchesFilters("/a/b.md", 4, "", false, false));
  assert(libraryPathMatchesFilters("/Fantasy/Author/Book.epub", 0, "fantasy", false, false));
  assert(!libraryPathMatchesFilters("/Fantasy/Author/Book.epub", 0, "scifi", false, false));
  assert(!libraryPathMatchesFilters("/Fantasy/Author/Fantasy.epub", 0, "fantasy", false, true) == false);
  assert(!libraryPathMatchesFilters("/Read/Book.epub", 0, "", true, false));
  assert(!libraryPathMatchesFilters("/Fantasy/Book.epub", 0, "", true, true));
  assert(libraryPathMatchesFilters("/Fantasy/Book.epub", 0, "", true, false));

  // Lyra Carousel window.
  assert(carouselWindowStart(0, 7, 3) == 0);
  assert(carouselWindowStart(1, 7, 3) == 0);
  assert(carouselWindowStart(2, 7, 3) == 1);
  assert(carouselWindowStart(6, 7, 3) == 4);
  assert(carouselWindowStart(9, 7, 3) == 4);  // menu row: last window
  assert(carouselWindowStart(1, 2, 3) == 0);  // fewer books than slots
  assert(carouselWindowStart(0, 0, 3) == 0);

  std::printf("crossinkports: all ok\n");
  return 0;
}
