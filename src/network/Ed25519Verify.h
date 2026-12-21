#pragma once

#include <cstddef>
#include <cstdint>

// Verify-only Ed25519 (RFC 8032) for dual-boot OTA manifest signatures.
//
// Self-contained on purpose: the bundled wolfSSL is built without
// HAVE_ED25519 and mbedTLS has no Ed25519, so the alternatives were a
// build-flag change in a shared TLS stack or this. Verification inputs are
// all public (manifest, signature, compiled-in public key), so the
// variable-time double-and-add scalar multiplication leaks nothing; there
// is no signing code and no secret material here.
//
// Field arithmetic is radix-2^16 schoolbook mod 2^255-19: slow by crypto
// library standards, still single-digit milliseconds on ESP32-S3 for the
// two scalar multiplications a manifest check needs, and small enough to
// audit. SHA-512 is included for the same self-containment reason.

namespace ed25519 {

// True iff `signature` (64 bytes: R || S, S canonical < L) is a valid
// Ed25519 signature of `message` under `publicKey` (32 bytes). Malformed
// points (non-canonical y, no square root) are rejected, never coerced.
bool verify(const uint8_t publicKey[32], const uint8_t signature[64], const uint8_t* message, size_t messageLen);

}  // namespace ed25519
