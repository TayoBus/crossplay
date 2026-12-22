#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Publisher page numbers (CrossInk port): the EPUB page-list (EPUB 3 nav
// `page-list`, EPUB 2 NCX `pageList`) maps print page labels to content
// hrefs. Freestanding string scan, host-testable; Epub.cpp owns the I/O
// and href-to-spine resolution.
namespace pagelist {

struct Entry {
  std::string href;
  std::string label;
};

inline std::string trimText(const std::string& s) {
  size_t b = 0, e = s.size();
  while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\n' || s[b] == '\r')) b++;
  while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\n' || s[e - 1] == '\r')) e--;
  // Strip any inner markup (spans inside the anchor/label).
  std::string out;
  bool inTag = false;
  for (size_t i = b; i < e; i++) {
    if (s[i] == '<') inTag = true;
    if (!inTag) out += s[i];
    if (s[i] == '>') inTag = false;
  }
  b = 0;
  e = out.size();
  while (b < e && (out[b] == ' ' || out[b] == '\t' || out[b] == '\n' || out[b] == '\r')) b++;
  while (e > b && (out[e - 1] == ' ' || out[e - 1] == '\t' || out[e - 1] == '\n' || out[e - 1] == '\r')) e--;
  return out.substr(b, e - b);
}

// Attribute value inside one tag's text, either quote style. Empty if absent.
inline std::string attrValue(const std::string& tag, const char* name) {
  const std::string needle = std::string(name) + "=";
  size_t pos = tag.find(needle);
  if (pos == std::string::npos) return "";
  pos += needle.size();
  if (pos >= tag.size() || (tag[pos] != '"' && tag[pos] != '\'')) return "";
  const char quote = tag[pos];
  const size_t end = tag.find(quote, pos + 1);
  if (end == std::string::npos) return "";
  return tag.substr(pos + 1, end - pos - 1);
}

// All page-list entries in document order. Handles the EPUB 3 nav form
// (<nav epub:type="page-list"><ol><li><a href="..">12</a>) and the EPUB 2
// NCX form (<pageList><pageTarget><navLabel><text>12</text></navLabel>
// <content src=".."/>). Only the page-list section is scanned, so TOC
// anchors never leak in. Capped: a runaway list is a converter artifact.
inline std::vector<Entry> parse(const std::string& doc) {
  std::vector<Entry> entries;
  size_t section = doc.find("page-list");
  const bool navForm = section != std::string::npos;
  if (!navForm) section = doc.find("<pageList");
  if (section == std::string::npos) return entries;
  const size_t sectionEnd = navForm ? doc.find("</nav>", section) : doc.find("</pageList>", section);
  const size_t limit = sectionEnd == std::string::npos ? doc.size() : sectionEnd;

  if (navForm) {
    size_t pos = section;
    while (entries.size() < 4096) {
      const size_t a = doc.find("<a ", pos);
      if (a == std::string::npos || a >= limit) break;
      const size_t tagEnd = doc.find('>', a);
      if (tagEnd == std::string::npos || tagEnd >= limit) break;
      const std::string href = attrValue(doc.substr(a, tagEnd - a), "href");
      const size_t close = doc.find("</a>", tagEnd);
      if (close == std::string::npos || close > limit) break;
      const std::string label = trimText(doc.substr(tagEnd + 1, close - tagEnd - 1));
      if (!href.empty() && !label.empty()) entries.push_back({href, label});
      pos = close + 4;
    }
  } else {
    size_t pos = section;
    while (entries.size() < 4096) {
      const size_t target = doc.find("<pageTarget", pos);
      if (target == std::string::npos || target >= limit) break;
      const size_t targetEnd = doc.find("</pageTarget>", target);
      if (targetEnd == std::string::npos || targetEnd > limit) break;
      const std::string block = doc.substr(target, targetEnd - target);
      std::string label;
      const size_t textOpen = block.find("<text>");
      const size_t textClose = block.find("</text>");
      if (textOpen != std::string::npos && textClose != std::string::npos && textClose > textOpen) {
        label = trimText(block.substr(textOpen + 6, textClose - textOpen - 6));
      }
      std::string href;
      const size_t content = block.find("<content");
      if (content != std::string::npos) {
        const size_t tagEnd = block.find('>', content);
        if (tagEnd != std::string::npos) href = attrValue(block.substr(content, tagEnd - content), "src");
      }
      if (!href.empty() && !label.empty()) entries.push_back({href, label});
      pos = targetEnd + 13;
    }
  }
  return entries;
}

// Pick the label for a position: entries carry their resolved spine index
// (-1 = unresolved, skipped). The last entry before the current spine
// wins; entries inside the current spine are spread evenly across the
// chapter fraction (anchor offsets are not tracked). Empty when the
// position precedes every entry.
inline std::string labelFor(const std::vector<std::pair<int, std::string>>& resolved, int spineIndex,
                            float chapterFraction) {
  std::string before;
  std::vector<const std::string*> inSpine;
  for (const auto& [spine, label] : resolved) {
    if (spine < 0) continue;
    if (spine < spineIndex) {
      before = label;
    } else if (spine == spineIndex) {
      inSpine.push_back(&label);
    }
  }
  if (!inSpine.empty()) {
    if (chapterFraction <= 0.0f) return before.empty() ? *inSpine.front() : before;
    size_t idx = static_cast<size_t>(chapterFraction * static_cast<float>(inSpine.size()));
    if (idx >= inSpine.size()) idx = inSpine.size() - 1;
    return *inSpine[idx];
  }
  return before;
}

// Stable page numbers: a fixed bytes-per-page pagination over the spine
// byte stream, independent of font size and layout, so the number for a
// passage never moves when settings change. Returns {page, total}, both
// 1-based; {0, 0} for an empty book.
inline constexpr uint32_t kStableBytesPerPage = 2048;
inline std::pair<int, int> stablePage(uint64_t byteOffset, uint64_t bookBytes) {
  if (bookBytes == 0) return {0, 0};
  const int total = static_cast<int>((bookBytes + kStableBytesPerPage - 1) / kStableBytesPerPage);
  int page = static_cast<int>(byteOffset / kStableBytesPerPage) + 1;
  if (page > total) page = total;
  if (page < 1) page = 1;
  return {page, total};
}

}  // namespace pagelist
