# ADR-009: DTLS-SRTP for Fase 1C media security

- **Status**: Accepted (module tested in CI run `47080687619`; media path wired
  behind `--secure` and verified end-to-end in CI run `47145116470`, commit
  `7dad0b2`)
- **Date**: 2026-12-03

## Context

`AGENTS.md` requires established protocols for security and forbids custom
cryptography. Fase 1C needs a DTLS-SRTP handshake before any media is accepted,
replay rejection and no cleartext key exchange.

## Decision

Add a standalone `security/` module (`on_security`) that:

- runs a DTLS 1.2 handshake with **OpenSSL** over the caller's UDP socket,
  using a per-session self-signed EC certificate;
- optionally pins the peer certificate: `setPeerFingerprint()` takes the SHA-256
  of the peer's DER certificate. A pinned session requests the peer certificate
  (`SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT`) and aborts the handshake
  on a mismatch, and the fingerprint is re-checked in `exportAndInitSrtp()`
  before any SRTP key material is derived;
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

`security/secure_test.cpp` (`on_secure_test`) runs three client/server pairs over
loopback UDP in CI: without a pin, with matching pins on both sides, and with a
client pin that does not match the server certificate. It asserts: handshake
succeeds when unpinned or pinned correctly, protected data round-trips, a
replayed datagram is rejected, a tampered datagram is rejected, `protect()` fails
before a handshake, and a mismatched pin fails the handshake while leaving
`secure()` false and `protect()` unable to export keys.

CI run `47075011768` (commit `0c283c8`) prints
`PASS: DTLS-SRTP handshake, protect/unprotect, replay and tamper rejection`.
Level reached: **Compilada + Probada localmente/CI**, not validated between real
devices.

## Media-path wiring (`--secure`)

`apps/common/secure_channel.{h,cpp}` (`on::SecureChannel`) wraps the suite's UDP
media path with this module. `on_hevc_sender` and `on_hevc_receiver` take:

- `--secure` — enable DTLS-SRTP for media, NACK, FEC and heartbeat datagrams;
- `--peer-fingerprint <sha256>` — pin of the peer certificate (required with
  `--secure`);
- `--cert <pem>` / `--key <pem>` — the local identity. A fixed identity is what
  makes a pin survivable across processes: the fingerprint must be known before
  the session starts, so the throw-away per-session certificate cannot be used
  outside a single handshake. Without `--cert/--key` a throw-away certificate is
  generated (fine for the module test, not for pinning across runs);
- `--print-fingerprint` — prints `sha256 <hex>` for the configured identity and
  exits, so a peer can be pinned by a script or a human.

The sender is the DTLS client and requires a unicast `--remote`: a broadcast
destination cannot be handshaked or pinned. It handshakes after `set_remote()`
and before the capture thread starts. The receiver is the DTLS server: it
handshakes before its media loop, then authenticates every datagram before
reassembly. `UdpEndpoint` gained raw datagram send/receive so the ON header
rides inside the SRTP payload instead of being parsed before decryption.

`scripts/secure_media_test.sh` (CI step "Secure media path test (Fase 1C,
pinned fingerprints)") creates two openssl EC identities in a temp dir, reads
both pins via `--print-fingerprint`, then runs the pair twice over loopback UDP:
with crossed pins (both handshakes must fail) and with correct pins (the receiver
must decode at least 15 of 60 frames with at most 1 incomplete). CI run
`47145116470` (commit `7dad0b2`) prints
`sender fingerprint... 7f0cbcea...`, `receiver fingerprint. 7d5c35a7...`,
`mismatched pin: rejected (sender rc=1 receiver rc=1)`,
`secure media: sender_rc=0 decoded=58 incomplete=0` and `PASS`.
Level reached: **Compilada + Probada localmente/CI**, loopback only, not
validated between real devices.

## Consequences

- The secure path is a prototype both in scope (no key rotation, no rekeying,
  one suite) and in verification: it has loopback coverage only (module test plus
the pinned sender/receiver loopback run above).
- Certificates are generated per session unless `--cert/--key` is given. With a
  pin the peer must present exactly the pinned certificate; without a pin
  (`SSL_VERIFY_NONE`) the peer is not authenticated, so pinning is required for
  any real deployment. The pin replaces CA trust rather than supplementing it,
  which is appropriate for self-signed peer certificates.
- libsrtp2 uses the legacy `AES_CM_128_HMAC_SHA1_80` suite; AES-256-GCM and
  ChaCha20-Poly1305 are follow-ups.
