#include "UnderhandOriginalData.h"

#include <InflateReader.h>

namespace underhand {

bool inflateOriginalData(const unsigned char* deflate, std::size_t deflateSize, char* out, std::size_t outSize) {
  if (!deflate || !out || outSize == 0) return false;
  InflateReader reader;
  if (!reader.init(false)) return false;
  reader.setSource(deflate, deflateSize);
  return reader.read(reinterpret_cast<unsigned char*>(out), outSize);
}

}  // namespace underhand
