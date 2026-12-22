#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Rule-based Indonesian syllabification for hyphenation (CrossInk port:
// CrossInk ships no Indonesian pattern pack, and neither did CrossPlay,
// so Indonesian books fell back to no/fallback breaks). Freestanding so
// host tests can run it directly.
//
// Rules: vowel nuclei (diphthongs ai/au/ei/oi count as one nucleus,
// other vowel pairs split); digraphs ng/ny/kh/sy count as one
// consonant; between nuclei, one consonant goes to the next syllable
// (se-ko-lah), two split (mem-ba-ca), longer clusters keep a valid
// onset with the next syllable (in-stru-men) or split after the first
// consonant. Breaks keep at least 2 letters on each side.
namespace indonesian_hyphenation {

inline bool isVowel(const uint32_t cp) {
  switch (cp) {
    case 'a':
    case 'e':
    case 'i':
    case 'o':
    case 'u':
    case 0xE9:  // é
    case 0xE8:  // è
      return true;
    default:
      return false;
  }
}

inline uint32_t toLower(const uint32_t cp) {
  if (cp >= 'A' && cp <= 'Z') return cp - 'A' + 'a';
  if (cp == 0xC9) return 0xE9;
  if (cp == 0xC8) return 0xE8;
  return cp;
}

inline bool isDiphthong(const uint32_t a, const uint32_t b) {
  return (a == 'a' && (b == 'i' || b == 'u')) || (a == 'e' && b == 'i') || (a == 'o' && b == 'i');
}

// Length in codepoints of the consonant unit starting at i (digraphs
// ng/ny/kh/sy are one unit), or 0 when cps[i] is not a consonant letter.
inline size_t consonantUnitLength(const std::vector<uint32_t>& cps, const size_t i) {
  const uint32_t c = toLower(cps[i]);
  if (c < 'a' || c > 'z' || isVowel(c)) return 0;
  if (i + 1 < cps.size()) {
    const uint32_t n = toLower(cps[i + 1]);
    if ((c == 'n' && (n == 'g' || n == 'y')) || (c == 'k' && n == 'h') || (c == 's' && n == 'y')) return 2;
  }
  return 1;
}

// Valid syllable onsets kept together in a 3+ consonant cluster.
inline bool isOnsetCluster(const std::vector<uint32_t>& cps, const size_t start, const size_t length) {
  if (length == 2) {
    const uint32_t a = toLower(cps[start]);
    const uint32_t b = toLower(cps[start + 1]);
    return b == 'r' || b == 'l' || (a == 's' && (b == 't' || b == 'k' || b == 'p'));
  }
  if (length == 3) {
    const uint32_t a = toLower(cps[start]);
    const uint32_t b = toLower(cps[start + 1]);
    const uint32_t c = toLower(cps[start + 2]);
    return a == 's' && (b == 't' || b == 'p' || b == 'k') && c == 'r';
  }
  return false;
}

// Codepoint indexes where the word may break.
inline std::vector<size_t> breakIndexes(const std::vector<uint32_t>& raw) {
  std::vector<size_t> breaks;
  const size_t n = raw.size();
  if (n < 4) return breaks;
  std::vector<uint32_t> cps(n);
  for (size_t i = 0; i < n; i++) cps[i] = toLower(raw[i]);

  // Nucleus spans [start, end).
  struct Span {
    size_t start, end;
  };
  std::vector<Span> nuclei;
  for (size_t i = 0; i < n;) {
    if (!isVowel(cps[i])) {
      i++;
      continue;
    }
    size_t end = i + 1;
    if (end < n && isDiphthong(cps[i], cps[end])) end++;
    nuclei.push_back({i, end});
    i = end;
  }
  if (nuclei.size() < 2) return breaks;

  for (size_t k = 0; k + 1 < nuclei.size(); k++) {
    const size_t clusterStart = nuclei[k].end;
    const size_t clusterEnd = nuclei[k + 1].start;
    size_t breakAt;
    if (clusterStart == clusterEnd) {
      breakAt = clusterStart;  // vowel pair: bi-a-sa
    } else {
      // Consonant units between the nuclei.
      std::vector<size_t> unitStarts;
      for (size_t i = clusterStart; i < clusterEnd;) {
        const size_t len = consonantUnitLength(cps, i);
        if (len == 0) break;
        unitStarts.push_back(i);
        i += len;
      }
      if (unitStarts.empty()) continue;
      if (unitStarts.size() == 1) {
        breakAt = unitStarts[0];  // V-CV
      } else if (unitStarts.size() == 2) {
        breakAt = unitStarts[1];  // VC-CV
      } else if (isOnsetCluster(cps, unitStarts[unitStarts.size() - 3], clusterEnd - unitStarts[unitStarts.size() - 3])) {
        breakAt = unitStarts[unitStarts.size() - 3];
      } else if (isOnsetCluster(cps, unitStarts[unitStarts.size() - 2], clusterEnd - unitStarts[unitStarts.size() - 2])) {
        breakAt = unitStarts[unitStarts.size() - 2];
      } else {
        breakAt = unitStarts[1];
      }
    }
    if (breakAt >= 2 && breakAt + 2 <= n) breaks.push_back(breakAt);
  }
  return breaks;
}

}  // namespace indonesian_hyphenation
