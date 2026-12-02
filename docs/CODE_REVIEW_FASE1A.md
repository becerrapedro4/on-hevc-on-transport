# Code review — Fase 1A (NACK + FEC)

Scope: `apps/common/sender_pipeline.cpp`, `apps/hevc_stream/receiver.cpp`,
`apps/hevc_stream/sender.cpp`, `apps/common/sender_pipeline.h`.

## Summary

The bounded sender buffer (32 frames), gap-based NACK, XOR FEC (1 parity per up to 8
fragments) and `--loss` injection are implemented and now validated locally:
1% loss → 0 incomplete frames; 5% loss → 0 incomplete after per-frame NACK tuning.
CI green (run 46994951981).

## Findings

### F1 (medium) — `seq_num` data race
`seq_num` (uint32_t) is incremented by both the encode thread and the control thread
(NACK retransmission) without a mutex. On a multi-core build this is a data race.
Mitigation today: increments are rare in the control thread; impact is a non-monotonic
seq number only. **Action**: make `seq_num` `std::atomic<uint32_t>` or guard with
`control_mutex`.

### F2 (medium) — FEC recovery only on FEC arrival
If the parity packet itself is lost, the group is not recoverable by FEC. NACK covers
the whole frame, so correctness holds, but FEC's benefit is reduced. Acceptable for
the current scope; consider sending parity twice for WAN.

### F3 (low) — per-frame NACK sends for every incomplete frame
The per-frame NACK loop fires for every pending incomplete frame older than the trigger.
At 5% loss this is fine; at higher loss it could flood the sender. The 100 ms cooldown
per frame limits retransmission frequency, but there is no global cap.
**Action**: add a max in-flight NACK budget (e.g. 4) in a later phase.

### F4 (low) — sender NACK retransmission uses global buffer
The sender stores the last 32 frames in one deque regardless of stream_id. Multi-stream
senders would cross-contaminate. Not a concern for the current single-stream suite.

### F5 (info) — FEC group size accounting
`group_size` is stored as `uint8_t` and equals the number of fragments in that group
(≤ 8). The receiver computes `end = min(start + group_size, frame.count)`. Consistent
with the sender. OK.

### F6 (info) — frame_id masking
Sender masks `frame_id & 0xFFFFFF`; receiver keys by the full `stream_id << 32 | frame_id`
using the unmasked header value (which is already masked by the sender). Consistent.

### F7 (low) — injected loss uses `std::rand()`
`std::rand()` is not thread-safe and is seeded once. Fine for a test hook; not used in
production paths. Leave as is but document that `--loss` is test-only.

## Verdict

No blocking issues. F1 should be fixed before WAN deployment (Fase 1B). F2/F3 are
acceptable for LAN validation. Changes are safe to ship for the current scope.