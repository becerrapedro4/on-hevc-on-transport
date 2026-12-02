# FEC wire format (Fase 1A)

This document describes the XOR-based Forward Error Correction used by the ON transport
between `on_hevc_sender` and `on_hevc_receiver` (`--fec` / `--no-fec`).

## Scope

- One parity packet per group of up to 8 data fragments.
- Groups are formed **per HEVC frame** (not across frames).
- Recovery can repair **exactly one lost fragment per group**.
- FEC is optional and controlled by `SenderOptions::fec_enabled`.

## Data fragment (reference)

Each data fragment payload begins with an `on::FragmentHeader` (`kFragmentHeaderSize` bytes)
followed by up to `kMaxChunk` bytes of HEVC bitstream. See `core/include/on_udp.h`.

## FEC packet

Type: `PacketType::Fec` (0x0003). Payload layout:

| Offset | Size | Field | Description |
|--------|------|-------|-------------|
| 0 | 1 | `group` | Group index within the frame (0-based). Fragments covered: `[group*8, group*8 + size)`. |
| 1 | 1 | `size` | Number of data fragments in this group (1..8). |
| 2 | kMaxChunk | `parity` | XOR of the (zero-padded to kMaxChunk) chunk bytes of every data fragment in the group. |

The ON packet header carries `stream_id` and `frame_id` (same as the data fragments of
that frame) so the receiver can associate the parity with the right frame. `timestamp` is 0.

## Sender algorithm

For each encoded frame:
1. Fragment the bitstream into `count` chunks of up to `kMaxChunk` bytes.
2. For each fragment, send a `Data` packet (subject to `--loss` injection).
3. Accumulate up to 8 fragments' chunk bytes (zero-padded to `kMaxChunk`).
4. When 8 are accumulated, XOR them into a parity buffer and emit one `Fec` packet with
   `group = current_group_index`, `size = 8`, then reset the accumulator and increment
   the group index.
5. After the last fragment, flush a partial group (if any) with `size = accumulated count`.

`seq_num` is unique per emitted packet (data + FEC).

## Receiver algorithm

1. Store each `Fec` packet's parity under `fec_blocks[frame_key]`.
2. On FEC arrival, for the matching in-progress frame, for each stored parity block:
   - Determine the fragment range `[group*8, group*8 + size)`.
   - Count missing fragments (`have[i] == 0`) in that range.
   - If **exactly one** is missing, XOR the parity with all present fragments in the
     range to recover the missing chunk, mark it present, increment `got`.
   - If `got == count`, finish the frame.
3. Repeat until no further single-missing recovery is possible.

FEC cannot recover a group with 0 or ≥2 losses; those rely on NACK retransmission.

## Limits

- Max recoverable loss per group: 1 fragment.
- A group with 8 fragments tolerates ~12.5% loss within that group.
- Parity is `kMaxChunk` bytes regardless of actual fragment sizes (last fragment padded).
- Only in-frame recovery; cross-frame FEC is out of scope (Fase 1A).