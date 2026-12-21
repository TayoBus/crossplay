#include "Ed25519Verify.h"

#include <cstring>

namespace ed25519 {
namespace {

// ---------------------------------------------------------------- SHA-512
// Straight FIPS 180-4. Only used over R || A || manifest (a few hundred
// bytes), so a one-shot implementation is all that is needed.

constexpr uint64_t kSha512K[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
    0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
    0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
    0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
    0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
    0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL,
};

uint64_t rotr64(const uint64_t x, const int n) { return (x >> n) | (x << (64 - n)); }

// Hashes three concatenated spans without copying them together.
void sha512(const uint8_t* a, const size_t aLen, const uint8_t* b, const size_t bLen, const uint8_t* c,
            const size_t cLen, uint8_t out[64]) {
  uint64_t h[8] = {0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
                   0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL, 0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL};
  const uint64_t totalLen = aLen + bLen + cLen;
  // Padded length: message + 0x80 + zeros + 16-byte bit length, 128-aligned.
  const uint64_t paddedLen = ((totalLen + 17 + 127) / 128) * 128;

  const auto byteAt = [&](const uint64_t i) -> uint8_t {
    if (i < aLen) return a[i];
    if (i < aLen + bLen) return b[i - aLen];
    if (i < totalLen) return c[i - aLen - bLen];
    if (i == totalLen) return 0x80;
    if (i >= paddedLen - 8) {
      const int shift = static_cast<int>(paddedLen - 1 - i) * 8;
      return static_cast<uint8_t>((totalLen * 8) >> shift);
    }
    return 0;
  };

  for (uint64_t block = 0; block < paddedLen; block += 128) {
    uint64_t w[80];
    for (int i = 0; i < 16; ++i) {
      uint64_t v = 0;
      for (int j = 0; j < 8; ++j) v = (v << 8) | byteAt(block + i * 8 + j);
      w[i] = v;
    }
    for (int i = 16; i < 80; ++i) {
      const uint64_t s0 = rotr64(w[i - 15], 1) ^ rotr64(w[i - 15], 8) ^ (w[i - 15] >> 7);
      const uint64_t s1 = rotr64(w[i - 2], 19) ^ rotr64(w[i - 2], 61) ^ (w[i - 2] >> 6);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint64_t v[8];
    std::memcpy(v, h, sizeof(v));
    for (int i = 0; i < 80; ++i) {
      const uint64_t s1 = rotr64(v[4], 14) ^ rotr64(v[4], 18) ^ rotr64(v[4], 41);
      const uint64_t ch = (v[4] & v[5]) ^ (~v[4] & v[6]);
      const uint64_t t1 = v[7] + s1 + ch + kSha512K[i] + w[i];
      const uint64_t s0 = rotr64(v[0], 28) ^ rotr64(v[0], 34) ^ rotr64(v[0], 39);
      const uint64_t maj = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
      const uint64_t t2 = s0 + maj;
      v[7] = v[6];
      v[6] = v[5];
      v[5] = v[4];
      v[4] = v[3] + t1;
      v[3] = v[2];
      v[2] = v[1];
      v[1] = v[0];
      v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; ++i) h[i] += v[i];
  }
  for (int i = 0; i < 8; ++i) {
    for (int j = 0; j < 8; ++j) out[i * 8 + j] = static_cast<uint8_t>(h[i] >> (56 - j * 8));
  }
}

// ------------------------------------------------- field mod p = 2^255-19
// 16 limbs, radix 2^16, always normalised (< 2^16 each) and reduced (< p)
// between operations, so equality is a plain limb compare.

struct Fe {
  uint32_t l[16];
};

constexpr uint32_t kPLimbs[16] = {0xFFED, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
                                  0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x7FFF};

bool feGeP(const Fe& a) {
  for (int i = 15; i >= 0; --i) {
    if (a.l[i] != kPLimbs[i]) return a.l[i] > kPLimbs[i];
  }
  return true;  // equal
}

// a -= p; caller guarantees a >= p and a < 2p.
void feSubP(Fe& a) {
  int32_t borrow = 0;
  for (int i = 0; i < 16; ++i) {
    const int32_t d = static_cast<int32_t>(a.l[i]) - static_cast<int32_t>(kPLimbs[i]) - borrow;
    a.l[i] = static_cast<uint32_t>(d) & 0xFFFF;
    borrow = d < 0 ? 1 : 0;
  }
}

void feReduce(Fe& a) {
  if (feGeP(a)) feSubP(a);
}

Fe feZero() { return Fe{}; }
Fe feOne() {
  Fe r{};
  r.l[0] = 1;
  return r;
}
Fe feSmall(const uint32_t v) {
  Fe r{};
  r.l[0] = v & 0xFFFF;
  r.l[1] = v >> 16;
  return r;
}
bool feIsZero(const Fe& a) {
  uint32_t acc = 0;
  for (const uint32_t limb : a.l) acc |= limb;
  return acc == 0;
}
bool feEqual(const Fe& a, const Fe& b) {
  uint32_t acc = 0;
  for (int i = 0; i < 16; ++i) acc |= a.l[i] ^ b.l[i];
  return acc == 0;
}

Fe feAdd(const Fe& a, const Fe& b) {
  Fe r;
  uint32_t carry = 0;
  for (int i = 0; i < 16; ++i) {
    const uint32_t s = a.l[i] + b.l[i] + carry;
    r.l[i] = s & 0xFFFF;
    carry = s >> 16;
  }
  // a,b < p so r < 2p; a carry out means r >= 2^256 > p, and the wrapped
  // value is r - 2^256, so add back 2^256 mod p = 38 before reducing.
  if (carry) {
    uint32_t c = 38;
    for (int i = 0; i < 16 && c; ++i) {
      const uint32_t s = r.l[i] + c;
      r.l[i] = s & 0xFFFF;
      c = s >> 16;
    }
  }
  feReduce(r);
  return r;
}

Fe feNeg(const Fe& a) {
  if (feIsZero(a)) return a;
  Fe r;
  int32_t borrow = 0;
  for (int i = 0; i < 16; ++i) {
    const int32_t d = static_cast<int32_t>(kPLimbs[i]) - static_cast<int32_t>(a.l[i]) - borrow;
    r.l[i] = static_cast<uint32_t>(d) & 0xFFFF;
    borrow = d < 0 ? 1 : 0;
  }
  return r;
}

Fe feSub(const Fe& a, const Fe& b) { return feAdd(a, feNeg(b)); }

Fe feMul(const Fe& a, const Fe& b) {
  uint64_t t[32] = {};
  for (int i = 0; i < 16; ++i) {
    for (int j = 0; j < 16; ++j) {
      t[i + j] += static_cast<uint64_t>(a.l[i]) * b.l[j];
    }
  }
  // Fold limbs at/above 2^256: 2^256 mod p = 38.
  for (int i = 31; i >= 16; --i) t[i - 16] += t[i] * 38;
  Fe r;
  for (int round = 0; round < 2; ++round) {
    uint64_t carry = 0;
    for (int i = 0; i < 16; ++i) {
      const uint64_t s = t[i] + carry;
      r.l[i] = static_cast<uint32_t>(s) & 0xFFFF;
      carry = s >> 16;
    }
    if (carry == 0) break;
    // Value still >= 2^256: fold the carry back in as carry * 38.
    for (int i = 0; i < 16; ++i) t[i] = r.l[i];
    t[0] += carry * 38;
  }
  feReduce(r);
  return r;
}

Fe fePow(const Fe& a, const uint8_t expLe[32]) {
  Fe r = feOne();
  for (int i = 255; i >= 0; --i) {
    r = feMul(r, r);
    if ((expLe[i / 8] >> (i % 8)) & 1) r = feMul(r, a);
  }
  return r;
}

Fe feInv(const Fe& a) {
  // p - 2 = 2^255 - 21.
  static constexpr uint8_t kExp[32] = {0xEB, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                       0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                       0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F};
  return fePow(a, kExp);
}

// sqrt(-1) = 2^((p-1)/4).
Fe feSqrtM1() {
  static constexpr uint8_t kExp[32] = {0xFB, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                       0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                       0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x1F};
  return fePow(feSmall(2), kExp);
}

// d = -121665/121666 mod p, computed rather than transcribed.
Fe feD() {
  static const Fe d = feNeg(feMul(feSmall(121665), feInv(feSmall(121666))));
  return d;
}

// ------------------------------------------------------- twisted Edwards
// -x^2 + y^2 = 1 + d x^2 y^2, extended coordinates (X, Y, Z, T), x = X/Z.

struct Point {
  Fe x, y, z, t;
};

Point pointIdentity() { return Point{feZero(), feOne(), feOne(), feZero()}; }

Point pointAdd(const Point& p, const Point& q) {
  const Fe a = feMul(feSub(p.y, p.x), feSub(q.y, q.x));
  const Fe b = feMul(feAdd(p.y, p.x), feAdd(q.y, q.x));
  const Fe c = feMul(feMul(feSmall(2), feD()), feMul(p.t, q.t));
  const Fe d = feMul(feSmall(2), feMul(p.z, q.z));
  const Fe e = feSub(b, a);
  const Fe f = feSub(d, c);
  const Fe g = feAdd(d, c);
  const Fe h = feAdd(b, a);
  return Point{feMul(e, f), feMul(g, h), feMul(f, g), feMul(e, h)};
}

Point pointDouble(const Point& p) {
  const Fe a = feMul(p.x, p.x);
  const Fe b = feMul(p.y, p.y);
  const Fe c = feMul(feSmall(2), feMul(p.z, p.z));
  const Fe d = feNeg(a);
  const Fe xy = feAdd(p.x, p.y);
  const Fe e = feSub(feSub(feMul(xy, xy), a), b);
  const Fe g = feAdd(d, b);
  const Fe f = feSub(g, c);
  const Fe h = feSub(d, b);
  return Point{feMul(e, f), feMul(g, h), feMul(f, g), feMul(e, h)};
}

// Variable-time double-and-add; scalar is public in verification.
Point pointMul(const Point& p, const uint8_t scalarLe[32]) {
  Point r = pointIdentity();
  for (int i = 255; i >= 0; --i) {
    r = pointDouble(r);
    if ((scalarLe[i / 8] >> (i % 8)) & 1) r = pointAdd(r, p);
  }
  return r;
}

// x from y and sign bit; false when no square root exists (not a point).
bool recoverX(const Fe& y, const int sign, Fe& xOut) {
  const Fe y2 = feMul(y, y);
  const Fe u = feSub(y2, feOne());                    // y^2 - 1
  const Fe v = feAdd(feMul(feD(), y2), feOne());     // d y^2 + 1
  // x = (u/v)^((p+3)/8), p = 5 mod 8.
  static constexpr uint8_t kExp[32] = {0xFE, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                       0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                       0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F};
  Fe x = fePow(feMul(u, feInv(v)), kExp);
  const Fe vx2 = feMul(v, feMul(x, x));
  if (feEqual(vx2, feNeg(u))) {
    x = feMul(x, feSqrtM1());
  } else if (!feEqual(vx2, u)) {
    return false;
  }
  if (feIsZero(x) && sign) return false;  // RFC 8032: x=0 with sign 1 is invalid
  if (static_cast<int>(x.l[0] & 1) != sign) x = feNeg(x);
  xOut = x;
  return true;
}

bool decodePoint(const uint8_t bytes[32], Point& out) {
  const int sign = (bytes[31] >> 7) & 1;
  Fe y{};
  for (int i = 0; i < 16; ++i) {
    y.l[i] = static_cast<uint32_t>(bytes[2 * i]) | (static_cast<uint32_t>(bytes[2 * i + 1]) << 8);
  }
  y.l[15] &= 0x7FFF;
  if (feGeP(y)) return false;  // non-canonical y
  Fe x;
  if (!recoverX(y, sign, x)) return false;
  out = Point{x, y, feOne(), feMul(x, y)};
  return true;
}

Point basePoint() {
  static const Point base = [] {
    const Fe y = feMul(feSmall(4), feInv(feSmall(5)));
    Fe x = feZero();
    recoverX(y, 0, x);  // base point x is even
    return Point{x, y, feOne(), feMul(x, y)};
  }();
  return base;
}

// Group order L = 2^252 + 27742317777372353535851937790883648493.
constexpr uint8_t kL[32] = {0xED, 0xD3, 0xF5, 0x5C, 0x1A, 0x63, 0x12, 0x58, 0xD6, 0x9C, 0xF7,
                            0xA2, 0xDE, 0xF9, 0xDE, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10};

bool scalarLessThanL(const uint8_t s[32]) {
  for (int i = 31; i >= 0; --i) {
    if (s[i] != kL[i]) return s[i] < kL[i];
  }
  return false;
}

// Reduce a 64-byte little-endian hash mod L, bit by bit.
void hashModL(const uint8_t hash[64], uint8_t out[32]) {
  uint8_t r[32] = {};
  for (int i = 511; i >= 0; --i) {
    // r = r * 2 + bit
    uint32_t carry = (hash[i / 8] >> (i % 8)) & 1;
    for (int j = 0; j < 32; ++j) {
      const uint32_t next = (static_cast<uint32_t>(r[j]) << 1) | carry;
      r[j] = static_cast<uint8_t>(next);
      carry = next >> 8;
    }
    if (!scalarLessThanL(r)) {
      int32_t borrow = 0;
      for (int j = 0; j < 32; ++j) {
        const int32_t d = static_cast<int32_t>(r[j]) - static_cast<int32_t>(kL[j]) - borrow;
        r[j] = static_cast<uint8_t>(d);
        borrow = d < 0 ? 1 : 0;
      }
    }
  }
  std::memcpy(out, r, 32);
}

}  // namespace

bool verify(const uint8_t publicKey[32], const uint8_t signature[64], const uint8_t* message, const size_t messageLen) {
  if (!publicKey || !signature || (!message && messageLen > 0)) return false;
  const uint8_t* rBytes = signature;
  const uint8_t* sBytes = signature + 32;
  if (!scalarLessThanL(sBytes)) return false;  // malleable S

  Point aPoint;
  Point rPoint;
  if (!decodePoint(publicKey, aPoint)) return false;
  if (!decodePoint(rBytes, rPoint)) return false;

  uint8_t hash[64];
  sha512(rBytes, 32, publicKey, 32, message, messageLen, hash);
  uint8_t h[32];
  hashModL(hash, h);

  // [S]B == R + [H]A, compared cross-multiplied to stay in projective form.
  const Point lhs = pointMul(basePoint(), sBytes);
  const Point rhs = pointAdd(rPoint, pointMul(aPoint, h));
  return feEqual(feMul(lhs.x, rhs.z), feMul(rhs.x, lhs.z)) && feEqual(feMul(lhs.y, rhs.z), feMul(rhs.y, lhs.z));
}

}  // namespace ed25519
