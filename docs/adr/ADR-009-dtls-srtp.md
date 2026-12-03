# ADR-009: DTLS-SRTP for Fase 1C media security

- **Status**: Accepted (prototype; compiled and tested in CI run `47075011768`)
- **Date**: 2026-12-03

## Context

`AGENTS.md` requires established protocols for security and forbids custom
cryptography. Fase 1C needs a DTLS-SRTP handshake before any media is accepted,
replay rejection and no cleartext key exchange.

## Decision

Add a standalone `security/` module (`on_security`) that:

- runs a DTLS 1.2 handshake with **OpenSSL** over the caller's UDP socket,
  using a per-session self-signed EC certificate;
- derives SRTP master keys from the handshake with the RFC 5764 exporter label
  `EXTRACTOR-dtls_srtp` (client/server key + salt, 30 bytes each);
- protects/unprotects datagrams with **libsrtp2** (`AES_CM_128_HMAC_SHA1_80`);
- refuses `protect()`/`unprotect()` until the handshake succeeds, so there is no
  session without a handshake.

The module is built only when `-DON_SECURITY=ON`, because it adds OpenSSL and
libsrtp2 dependencies that the dependency-free `on_core` must not have.

## Wire mapping

ON datagrams are not RTP. For SRTP the module prepends a 12-byte RTP header
(V=2, PT=96, seq, timestamp, ssrc) before protection and strips it after
unprotection. The SRTP sequence number is supplied by the caller.

## Verification

`security/secure_test.cpp` (`on_secure_test`) runs both roles over loopback UDP
in CI and asserts: handshake succeeds, protected data round-trips, a replayed
datagram is rejected, a tampered datagram is rejected, and `protect()` fails
before a handshake.

CI run `47075011768` (commit `0c283c8`) prints
`PASS: DTLS-SRTP handshake, protect/unprotect, replay and tamper rejection`.
Level reached: **Compilada + Probada localmente/CI**, not validated between real
devices.

## Consequences

- This is a prototype: the media pipeline is not yet wired to `--secure`; only
  the module and its loopback test exist.
- Certificates are generated per session and not verified (`SSL_VERIFY_NONE`);
  production needs certificate pinning or a mutual-auth policy.
- libsrtp2 uses the legacy `AES_CM_128_HMAC_SHA1_80` suite; AES-256-GCM and
  ChaCha20-Poly1305 are follow-ups.
