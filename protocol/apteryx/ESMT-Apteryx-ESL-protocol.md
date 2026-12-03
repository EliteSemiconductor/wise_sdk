# ESMT Apteryx ESL Protocol

**Network management for electronic shelf label (ESL) products on the ESMT ER8130 Sub-1GHz SoC**

| Item | Value |
|---|---|
| Document | ESMT Apteryx ESL Protocol Specification |
| Version | 1.0 (draft) |
| Date | 2026-10-09 |
| Supersedes | Kiwi Apteryx Protocol, Network Management for IoT Products, V0.0.2, 2020-11-26 (taifatech / Kiwi Technology Inc.) |
| Reference implementation | WISE SDK V2, `protocol/apteryx` and `app/Apteryx_ESL`, commit `191b79a3` |
| Status | Development. The protocol is not yet released to customers. |

ESMT Confidential.

---

## 0. About this document

### 0.1 Purpose and scope

This document specifies the Apteryx protocol as it is implemented in the WISE SDK: the physical layer configuration, the MAC layer (TDMA beacon, slots, transactions), the network layer (join, single-packet and segmented data) and the ESL command layer that runs on top of it. It also describes the end device (ED) and access point (AP) behaviour that the protocol requires.

It replaces the Kiwi V0.0.2 draft that the code was originally written against. Where the implementation has moved away from that draft, this document follows the implementation and records the difference in chapter 9. Where the draft left a field as "TBD", this document fills it in from the code or marks it as **not implemented**.

### 0.2 Conventions

- All multi-byte fields are **big-endian** unless stated otherwise.
- Bit numbering is `b[7]` (MSB) to `b[0]` (LSB). `b[5:3]` means bits 5 down to 3.
- Byte offsets are zero-based and relative to the start of the structure being described.
- Times are given in milliseconds. The firmware keeps time in a "time unit" (tu) of 100 µs; where a constant is only meaningful in tu it is shown as such.
- Status tags used in this document:
    - **Implemented**: present in the reference implementation and part of the protocol.
    - **Partial**: defined and partly implemented; the gap is stated.
    - **Not implemented**: defined here (or by the Kiwi draft) but absent from the code. Treat as reserved.
    - **Reserved**: field or value present on the air but carrying no meaning yet.
- Symbol names in `monospace` refer to macros or functions in `protocol/apteryx` so that a reader can locate the exact constant.

### 0.3 Roles

| Role | Protocol name | Build | Description |
|---|---|---|---|
| AP | master | `APTERYX_MODE_MASTER` | Access point. One per network. Issues beacons, allocates downlink slots, keeps the device table (NCP mode, 6.6). Reference build: Silicon Labs EFR32FG12 (`aptx_ap_efr32fg12`), NCP; also ER8130 (`aptx_ap_er8130`), RCP (6.13). |
| ED | slave | `APTERYX_MODE_SLAVE` | End device (tag). Synchronises to the AP, joins, receives downlink in its allocated slots and sends uplink in randomly chosen uplink slots. Reference build: ER8130 (`aptx_ed_er8130`), also EFR32FG14 (`aptx_ed_efr32fg14`). |
| Sniffer | slave + `APTERYX_SNIFFER` | EFR32FG14 (`aptx_sniffer_efr32fg14`) | Passive monitor that decodes and prints every frame on a channel. Not a network member. |

---

## 1. Terms

| Term | Meaning |
|---|---|
| Apteryx network | A network formed by a single AP and a number of EDs operating on a single RF channel. |
| Apteryx protocol | The layer 2 to layer 4 protocol used in an Apteryx network (MAC, network, ESL command). |
| Beacon | A periodic frame sent by the AP that marks the start of a round, carries the slot allocation map and keeps the EDs synchronised. |
| Sub-beacon | One of the four copies of the beacon sent in the beacon slot. They differ only in the beacon index. |
| Round | The cycle from the start of one beacon slot to the start of the next. 8 s. |
| Time slot | A 250 ms period reserved for one kind of operation (beacon, downlink, uplink). |
| Time indicator | A short frame sent by the AP at the start of every non-beacon slot so that an ED can find the next beacon quickly. |
| Downlink (DL) | Data sent by the AP to an ED. |
| Uplink (UL) | Data sent by an ED to the AP. |
| Frame | The unit of data transferred over the air. One MAC frame per PHY packet. |
| Transaction | A data frame with an ACK frame between a sender and a receiver. |
| Group | A set of data frames acknowledged by a single ACK. Defined in the frame format; see 4.7.3. |
| Device address | A unique 4-byte identifier of a device, fixed at manufacture. Used in every MAC frame. |
| Network address (NID) | A 2-byte index assigned by the AP when an ED joins. Returned in the join response; not used in any MAC frame at present. |
| Key beacon | A beacon whose counter satisfies the round-skip rule, i.e. the beacon an ED in power saving must wake up for. See 4.9. |
| RX latency | The time a device needs to switch from transmit to receive, advertised in every frame it sends so that the peer delays its ACK accordingly. See 4.4.1. |
| tu | Firmware time unit, 100 µs (`PLATFORM_TU_PER_MS` = 10). |

---

## 2. System overview

### 2.1 Layering

```
  +---------------------------------------------------------------+
  |  Application (ED: display/command handler, AP: job receiver)  |
  +---------------------------------------------------------------+
  |  ESL command layer     application/ESLCommands, ESL_DataStream|
  |  12-byte command header, server <-> AP <-> ED addressing      |
  +---------------------------------------------------------------+
  |  Network layer (NWK)   network/common/apteryx_network.c       |
  |  join, single packet, segmented stream; 8-byte header         |
  +---------------------------------------------------------------+
  |  MAC layer             network/common/apteryx_mac.c           |
  |  TDMA rounds, beacons, slot map, transactions, ACK, round skip|
  |  master: network/master/*, slave: network/slave/*             |
  +---------------------------------------------------------------+
  |  PHY / platform RF     platform_intf/platform_intf_rf.c       |
  |  GFSK 500 kbps, PHR, CRC-16, CSMA; ER8130 radio lib or RAIL   |
  +---------------------------------------------------------------+
```

Everything above the platform interface is shared between the ER8130 and the EFR32 builds. The platform interface (`platform_intf_rf`, `platform_intf_os`, `platform_intf_storage`, `platform_intf`, `platform_intf_console`) is implemented once per platform: `protocol/apteryx/platform_intf/*.c` for the ER8130 and `app/Apteryx_ESL/silabs/aptx_platform_efr32/*.c` for the EFR32.

### 2.2 Network topology

One AP serves many EDs on one channel. The number of EDs an AP admits is bounded by its device table, whose size is the compile-time constant `MAX_SLAVE_COUNT` (1500 in the reference AP, 5 bytes of RAM per entry); it can be raised or lowered to suit the AP's memory. The protocol's own ceiling is the 16-bit NID of the join response (5.3): 65 536 devices per network. The 4-byte device address space and the per-round slot map impose no membership limit; the slot map only bounds how many EDs are served in one round (28). The AP is the only time source. All traffic is between the AP and an ED; EDs never talk to each other. The AP forwards commands between a server and the EDs; the server link itself (UART) is outside this specification and is not implemented in the reference AP (see 6.6).

### 2.3 Source code map

| Directory / file | Content |
|---|---|
| `protocol/apteryx/apteryx.h` | Umbrella header; selects master or slave by `APTERYX_MODE_*`. |
| `network/common/apteryx_mac_format.h` | All MAC frame offsets, bit fields and TDMA constants (chapter 3 and 4). |
| `network/common/apteryx_mac.c` | MAC code shared by both roles: TX/RX path, ACK, transactions, round-skip helper. |
| `network/master/apteryx_mac_master.c`, `apteryx_mac_master_dl_mgr.c` | AP beacon/indicator timing, DL slot allocation, DL request queue. |
| `network/master/apteryx_device_table.c` | AP device table (address, status, RX latency). |
| `network/slave/apteryx_mac_slave.c` | ED search/sync, beacon processing, DL reception, UL scheduling. |
| `network/common/apteryx_network.c` | NWK dispatcher and single-packet send. |
| `network/master/apteryx_network_master.c`, `network/slave/apteryx_network_slave.c` | Join handling and segmented stream per role. |
| `application/ESLCommands/*` | ESL command header, command codes, ED and AP command handlers. |
| `application/ESL_DataStream/*` | AP-side buffering of server data streams for downlink. |
| `application/ESL_ED/*`, `application/ESL_AP/*`, `application/ESL_Sniffer/*` | Role applications and CLI. |
| `application/common/system_config.*` | Persistent configuration (channel, CSMA, TX power). |
| `platform_intf/*` | Platform interface headers and the ER8130 implementation. |

---

## 3. Physical layer

The PHY is not part of the Kiwi draft. It is defined here from the reference implementation so that any port (ER8130 radio library, Silicon Labs RAIL) can be kept identical. The ER8130 values live in `platform_intf/platform_intf_rf.c`; the EFR32 values come from the Radio Configurator output and must be kept in step by hand.

### 3.1 Radio parameters

| Parameter | Value | Note |
|---|---|---|
| Modulation | GFSK | |
| Data rate | 500 kbps | |
| Frequency deviation | 250 kHz | Aligned across ER8130 ED, EFR32 AP and sniffer since commit `191b79a3`. |
| Channel plan | 915.5 MHz to 923.3 MHz, 200 kHz spacing | Channel `n` = 915.5 MHz + n × 0.2 MHz, n = 0 … 39 (40 channels). |
| Preamble | 0xAA pattern, 4 bytes | |
| Sync word | `0x58EC6B98`, 4 bytes, MSB first | |
| Bit order | MSB first | |
| TX power | Configured in deci-dBm (`system_config` `txpwr`); the radio is driven in whole dBm | Default `RF_DEFAULT_TX_PWR` = 20 deci-dBm, i.e. 2 dBm. |
| CCA / CSMA | Energy detect, threshold −90 dBm, listen 5 ms (`MAC_CSMA_TIME`) | Used only when the sending node has CSMA mode on (see 4.8). |

### 3.2 PHY packet format

```
 +----------+-----------+-----+-----------------------------+-----+
 | Preamble | Sync word | PHR |          MAC frame          | CRC |
 | 4 bytes  |  4 bytes  |  2  |        1 .. 240 bytes       |  2  |
 +----------+-----------+-----+-----------------------------+-----+
```

| Field | Size | Description |
|---|---|---|
| Preamble | 4 | 0xAA pattern. |
| Sync word | 4 | `0x58EC6B98`. |
| PHR | 2 | Packet header. Byte 0 = bit-reversed payload length, byte 1 = payload length (number of MAC frame bytes, 1 … 254). The radio hardware reads the length from byte 1; byte 0 is a consistency check. A packet whose byte 0 is not the bit reversal of byte 1 is discarded by the receiver. |
| MAC frame | 1 … 240 | See chapter 4. `APTERYX_MAX_PAYLOAD_LEN` = 240. The PHY allows 254 (`PLATFORM_RF_MAX_PAYLOAD_LEN`), the MAC uses at most 240. |
| CRC | 2 | CRC-16 CCITT (polynomial 0x1021), seed `0x1D0F`, input and output MSB first, computed over PHR + MAC frame. |

The PHR is added by `platform_rf_tx_frame()` and stripped by the receive path before the MAC sees the frame. The MAC frame therefore starts at the frame type byte and carries no length byte of its own; the MAC obtains the frame length from the PHY (`ST_FRAME_META_T.frameLen`).

Air time of the largest packet (4 + 4 + 2 + 240 + 2 = 252 bytes) at 500 kbps is about 4.0 ms.

### 3.3 Receive metadata

For every accepted packet the PHY reports to the MAC: receive timestamp (tu), channel index, channel frequency, RSSI (dBm) and payload length. The timestamp is taken when the receive event is serviced, not at the sync word; the beacon timing in 4.6 is derived from it.

**Implementation note.** On the ER8130 the radio library reports the packet length including the CRC, on RAIL excluding it. Both ports therefore take the payload length from PHR byte 1 and use the reported length only as an upper bound.

---

## 4. MAC layer

### 4.1 Slot layout

```
 |<--------------------------- 1 round = 8 s ------------------------------->|
 +-----+-----+-----+-----+-----+-----+-----+-----+-----+-----+-----+-----+-----+
 | BCN | DL  | DL  | ... | DL  | UL  | UL  | ... | UL  | UL  | UL  | UL  | NA  |
 |  0  |  1  |  2  |     |  N  | N+1 |     |     |     |     |     | 30  | 31  |
 +-----+-----+-----+-----+-----+-----+-----+-----+-----+-----+-----+-----+-----+
   250 ms per slot, 32 slots per round (MAC_SLOT_NUM_PER_ROUND)
```

| Slot | Index | Use |
|---|---|---|
| BCN | 0 | Beacon slot. The AP sends four sub-beacons; every ED that is awake listens. |
| DL | 1 … N | Downlink slots. N is announced in each beacon (`DL slot num`, 0 … 28). Slot `i` belongs to the device whose address is at position `i − 1` of the slot allocation map. |
| UL | N+1 … 30 | Uplink slots, `30 − N` of them (`MAC_UL_SLOT_NUM`). Any ED may transmit in any UL slot after a random back-off. |
| NA | 31 | Not available. The AP sends a time indicator at its start like in any other slot and uses the rest of the slot to plan the next round's DL allocation. EDs must not transmit in it. |

Constants: `MAC_BEACON_INTERVAL` 8000 ms, `MAC_SLOT_INTERVAL` 250 ms, `MAC_DATA_SLOT_NUM_PER_ROUND` 30 (slots 1 … 30), `MAC_MAX_DL_SLOT_PER_ROUND` 28, so at least two UL slots always remain.

### 4.2 Beacon slot

```
 |<-------------------- beacon slot = 250 ms -------------------->|
 +------------+------------+------------+------------+------------+
 |  beacon 0  |  beacon 1  |  beacon 2  |  beacon 3  |   guard    |
 |   50 ms    |   50 ms    |   50 ms    |   50 ms    |   50 ms    |
 +------------+------------+------------+------------+------------+
```

The AP sends `MAC_SLOT_BCN_NUMBER` = 4 sub-beacons at `MAC_SUB_BEACON_INTERVAL` = 50 ms. The sub-beacons carry identical content except for the beacon index (0 … 3). An ED that receives sub-beacon `k` at time `t` sets the round start to `t − k × 50 ms`. Receiving any one of the four is sufficient.

### 4.3 Time indicator

At the start of every slot 1 … 31 the AP sends a time indicator carrying the slot index. An ED searching for the network listens for `MAC_SEARCH_WINDOW` = 260 ms, slightly longer than one slot, so it is guaranteed to hear either a beacon or an indicator if the AP is in range. From an indicator with slot index `s` received at time `t` the next beacon is expected at `t + (32 − s) × 250 ms`. EDs that are already synchronised ignore indicators.

### 4.4 MAC frame format

```
 +------------+-------------+-------------+-------------+-----------------+
 | Frame type | Dst address | Src address | Seq. number |   Frame payload |
 |   1 byte   |   4 bytes   |   4 bytes   |   4 bytes   |   0..227 bytes  |
 +------------+-------------+-------------+-------------+-----------------+
  offset 0      1             5             9             13
```

| Field | Offset | Size | Description |
|---|---|---|---|
| Frame type | 0 | 1 | `b[2:0]` frame type (table below). `b[5:3]` RX latency of the sender, unit 4 ms (see 4.4.1). `b[7:6]` reserved, 0. |
| Dst address | 1 | 4 | Device address of the intended receiver. `0xFFFFFFFF` is broadcast. |
| Src address | 5 | 4 | Device address of the sender. |
| Sequence number | 9 | 4 | Per-device counter, assigned when a frame is built and consumed by every frame type; a retransmission keeps the number of the original frame. An ACK carries the sequence number of the frame it acknowledges. A receiver that gets a data frame with the same sequence number as the frame it accepted last from that source acknowledges it again but does not deliver it (the first ACK was lost). |
| Frame payload | 13 | 0 … 227 | Type-specific content. |

`MAC_FRAME_HDR_LEN` = 13. Maximum MAC frame length is 240 bytes (`APTERYX_MAX_PAYLOAD_LEN`), so the payload is at most 227 bytes; the data frame further reserves 4 bytes (4.7).

There is **no MIC** in the current protocol; integrity is covered by the PHY CRC only. The 4-byte MIC of the Kiwi draft is not transmitted. Security (authentication and encryption) is a future extension.

Frame types (`b[2:0]`):

| Value | Type | Sender | Dst address |
|---|---|---|---|
| 0 | Beacon | AP | `0xFFFFFFFF` |
| 1 | Data frame | AP or ED | unicast or broadcast |
| 2 | ACK | AP or ED | unicast |
| 3 | Time indicator | AP | `0xFFFFFFFF` |
| 4 … 7 | reserved | | Frames with these values are dropped on reception. |

Receive filter (`aptxMACRxFrameFilter`): a frame is accepted if the type is 0 … 3 and the destination is the receiver's own address, broadcast, or 0. Destination 0 is accepted for robustness only; senders never use it (an ED that queues a frame with destination 0 has it replaced by the AP address before transmission).

#### 4.4.1 RX latency field

`b[5:3]` of the frame type byte advertises how long the **sender** needs to switch its radio from transmit to receive after sending a frame, in units of 4 ms (0 … 28 ms). The receiver of a data frame that requests an ACK must not send the ACK before that time has elapsed, otherwise the sender's receiver is not yet open.

- A device with no switch latency sets 0; the receiver ACKs immediately.
- A device with latency `L` ≠ 0 sets `L`; the receiver stores the frame, schedules the ACK after `L × 4` ms, then processes the frame (`aptxMACDelayAckProc`). At most 4 (ED) or 8 (AP) such delayed ACKs can be pending.
- The AP records the latency of every ED in its device table (learned from any frame the ED sends) and spaces its downlink transactions to that ED accordingly (4.8.1).

The value is a build constant per platform, `RF_RX_ON_LATENCY` in `platform_rf_param.h`: ER8130 ED = 1 (4 ms), EFR32 ED = 1, EFR32 AP = 0, sniffer = 0.

### 4.5 Beacon frame (type 0)

```
 MAC header (13) | Beacon payload (9 + 4 × N bytes)
 +---------+----------+-----------+---------+-------------------------------+
 | Counter | Bcn info | Slot info |   UTC   |   Slot allocation map         |
 | 3 bytes |  1 byte  |  1 byte   | 4 bytes |   N × 4 bytes, N = DL slots   |
 +---------+----------+-----------+---------+-------------------------------+
  offset 0   3          4           5         9
```

| Field | Offset | Size | Description |
|---|---|---|---|
| Beacon counter | 0 | 3 | 24-bit unsigned count of rounds since the AP started. Incremented once per round; the four sub-beacons of a round carry the same value. Used by round skip (4.9). |
| Beacon info | 3 | 1 | `b[2:0]` beacon index 0 … 3 (which sub-beacon this is). `b[7:3]` reserved, 0. |
| Slot info | 4 | 1 | `b[4:0]` number of DL slots N in this round, 0 … 28. `b[7:5]` round skip mode, 0 … 3 (4.9). |
| UTC | 5 | 4 | Reserved. The AP currently writes 0. Intended to carry wall-clock time for the EDs. |
| Slot allocation map | 9 | 4 × N | One device address per DL slot, in slot order: entry `i` (0-based) is the owner of DL slot `i + 1`. An entry may be `0xFFFFFFFF` to mark a broadcast DL slot in which every ED listens (used for broadcast data frames, which are never acknowledged). An entry of 0 is not allowed. |

Beacon frame length = 13 + 9 + 4 N bytes; 22 bytes with no DL slots, 134 bytes with the maximum 28 slots.

An ED that receives a beacon:

1. Takes the sender address as the AP address. If it differs from the previously known AP the ED follows the new one ("master changed").
2. Computes the round start from the receive time and the beacon index (4.2).
3. Reads the DL slot count and the slot map. If one or more entries equal its own address or broadcast it schedules reception in those slots (4.8.2).
4. If UL slots exist and it has uplink pending, schedules an uplink attempt (4.8.3).
5. Updates its round-skip state and schedules the wake-up for the next beacon it must hear (4.9).

### 4.6 Time indicator frame (type 3)

```
 MAC header (13) | Slot index (1 byte)
```

| Field | Offset | Size | Description |
|---|---|---|---|
| Slot index | 0 | 1 | Index of the slot that starts with this frame, 1 … 31. |

Frame length 14 bytes. The next beacon occurs `(32 − slot_index) × 250 ms` after the indicator, less the transmission time of the indicator itself. An ED that catches an indicator while searching stops its receiver, sleeps, and reopens it `MAC_RX_PRE_OPEN_MS` before the computed beacon time (5 ms plus the platform's RX-ready latency and drift margin, 15 ms on the ER8130; see 7.3).

### 4.7 Data frame (type 1)

```
 MAC header (13) | Data header (4) | Data payload (0 .. 223 bytes)
 +------+------------+----------+----------+-------------------------------+
 | Flag | Group info | reserved | reserved |          NWK packet           |
 |  1   |     1      |    1     |    1     |                               |
 +------+------------+----------+----------+-------------------------------+
  offset 0  1          2          3          4
```

| Field | Offset | Size | Description |
|---|---|---|---|
| Flag | 0 | 1 | `b[0]` ACK request: 1 = the receiver must send an ACK. `b[7:1]` reserved, 0. |
| Group info | 1 | 1 | `b[7:4]` number of frames in the group, `b[3:0]` index of this frame in the group (0-based). A single transaction uses 1 / 0. |
| reserved | 2 | 2 | 0. |
| Data payload | 4 | 0 … 223 | A network-layer packet (chapter 5). `DATA_FRAME_MAX_LEN` = 223; the NWK layer limits itself to 218. |

Data frames are the only frames that carry network and application data. They are used in both directions. A unicast data frame always requests an ACK (`aptx_mac_send_data` sets the flag whenever the destination is not broadcast); a broadcast data frame never does.

#### 4.7.1 ACK frame (type 2)

```
 MAC header (13) | ACK number (4 bytes)
```

| Field | Offset | Size | Description |
|---|---|---|---|
| ACK number | 0 | 4 | The sequence number of the data frame being acknowledged. |

Frame length 17 bytes (`ACK_FRAME_LEN`). The ACK is generated by the MAC layer of the receiver as soon as a data frame with the ACK request flag and a unicast destination has been taken from the receive queue, subject to the RX latency delay (4.4.1) and, on the AP, to the slot check in 4.8.4.

#### 4.7.2 Transaction: single data, single ACK

```
   Sender                                  Receiver
     |  Data (ACK request = 1, seq = n)        |
     |---------------------------------------->|
     |  [open RX]              [wait RX latency of sender]
     |                                 ACK (ack number = n)
     |<----------------------------------------|
     |  [ACK matched: transaction finished]    |
```

The sender transmits the frame, remembers its sequence number, opens its receiver (ED only; the AP receiver is always on) and waits. A retransmission reuses the sequence number, so the receiver recognises it: the frame is acknowledged again but not delivered to the network layer (the AP keeps the last accepted number per ED in its device table, the ED keeps the AP's). A data frame received outside the slot it is allowed in is neither acknowledged nor delivered. The transaction finishes when an ACK whose ACK number equals that sequence number arrives. It times out after:

| Mode | Timeout | Constant |
|---|---|---|
| CSMA off | 20 ms | `MAC_SLOT_TRANSACTION_TIMEOUT` (20000 µs) |
| CSMA on | 15 ms | `MAC_SLOT_CSMA_TRANSACTION_TIMEOUT` (15000 µs) |

plus `PLATFORM_RF_RX_PREOPEN_TIME` (1 ms on the ER8130, see 7.3). Measured on the bench (ER8130 ED sending a 16-byte data frame to an EFR32 AP that replies 0.4 ms after the frame): 2.6 to 2.7 ms from the ED's transmit call to its ACK receive callback, of which 0.72 ms is the data frame on the air, 1.0 ms from the end of the data frame to the end of the ACK, and about 0.9 ms the ED's own transmit set-up and receive processing. A transaction with a full-size frame therefore takes about 6 ms plus the receiver's advertised RX latency (4.4.1); the slot grid unit is 12 ms (`MAC_SLOT_TRANSACTION_UNIT`).

#### 4.7.3 Group transaction: multi-data, single ACK — Partial

The group info byte allows a sender to send up to 15 data frames with ACK request = 0 followed by a last frame with ACK request = 1, and have the receiver acknowledge the whole group with one ACK. This saves one turnaround per frame on radios with a slow TX-to-RX switch.

Status: the frame fields and the AP-side state machine (`aptx_mac_dl_process_group_req`, up to 8 frames per group) exist but are compiled out (`ENABLE_GROUP_ACK` undefined) and the ED does not track group indices. All current traffic uses groups of one frame. An ED receiving a group must treat each frame independently.

### 4.8 Slot usage

#### 4.8.1 Downlink slot (AP side)

```
 |<------------------------ DL slot = 250 ms ------------------------->|
 |4ms|  transaction 0  |  transaction 1  | ... |  transaction k  | gap |
 |   |<- 12 ms (30 ms with CSMA) ------->|     |                 |     |
 +---+-----------------+-----------------+-----+-----------------+-----+
     ^ MAC_SLOT_TRANS_START_OFFSET              200 ms budget ----->
```

At the start of a DL slot (triggered by its own time indicator) the AP waits `MAC_SLOT_TRANS_START_OFFSET` = 4 ms, then runs transactions for the slot owner back to back:

- One request (one MAC frame) per transaction, taken in FIFO order from the owner's DL queue.
- At most `MAC_DL_MAX_TRANSACTION_NUM` = 19 transactions (12 with CSMA on) and at most `MAC_DL_MAX_TRANSACTION_TIME` = 200 ms of the slot are used; the rest is guard time. The first transaction starts right at the slot's transaction offset (the ED's receiver is already open); every later one waits the ED's RX latency after the previous ACK, which with RF_ATTR = 1 (4 ms) gives a measured 10 ms per 210-byte transaction, so 19 end at about 190 ms.
- If the owner has a non-zero RX latency, the AP waits `latency × 4 ms` after each ACK before the next transaction, and plans fewer transactions per slot (`200 / (latency × 4 + 15)`).
- A broadcast slot (owner `0xFFFFFFFF`) sends each frame once without waiting for an ACK.
- A transaction that times out is counted as a NACK. More than 4 NACKs in one slot end the slot for that device; if that happens in more than 4 consecutive slots the AP declares the device lost, drops its queue and aborts any stream to it (6.5).

Slot allocation (`aptx_mac_dl_allocate_slots`) is done in slot 31 for the next round. Each device with pending requests asks for `ceil(pending frames / transactions per slot)` slots. When the requests fit in the 28 DL slots every device gets what it asked for, as consecutive slots. Otherwise the slots are dealt one at a time round-robin over the devices (water-filling): a device that needs few slots keeps them, the rest is spread over the others, and no device is left out while another holds more than one slot unless there are more devices than slots. The device the dealing starts from rotates every round (it continues after the device served last), so remainder slots, and with more than 28 devices the slots themselves, move across the devices from round to round.

Theoretical throughput with 19 transactions of 210 NWK bytes in each of 28 slots: about 111.7 kB per round, i.e. 14.0 kB/s. The Kiwi draft's figures (9 to 19 transactions per slot) were measured on an earlier PHY and are superseded by these constants.

#### 4.8.2 Downlink slot (ED side)

An ED whose address (or broadcast) appears in the slot map opens its receiver `MAC_DL_PRE_OPEN_RX_TIME` (4 ms + platform pre-open + drift margin, 14 ms on the ER8130) before `round start + slot × 250 ms + 4 ms`, keeps it open for `MAC_DL_MAX_RX_TIME` = 220 ms, acknowledges every unicast data frame addressed to it, and hands the payload to the network layer. If it owns several DL slots it repeats this for each. Any DL or UL activity resets the ED's idle-round counter (4.9).

#### 4.8.3 Uplink slot (ED side)

```
 |<------------------------ UL slot = 250 ms ------------------------->|
 |4ms| pos 0 | pos 1 | pos 2 | ... | pos 7  |            guard         |
 |   |<-30 ms->|
 +---+-------+-------+-------+-----+--------+--------------------------+
```

Uplink is contention based. When an ED has a frame in its UL queue (2 entries, `APTERYX_MAC_SLAVE_TX_MAX_FRAME`) and the beacon announces at least one UL slot:

1. **Choose a slot.** Pick one of the UL slots of this round uniformly at random (`first UL slot + rand() % UL slot count`).
2. **Choose a position.** Pick one of `MAC_UL_CSMA_TRANSACTION_NUM` = 8 positions of `MAC_SLOT_CSMA_TRANSACTION_UNIT` = 30 ms uniformly at random, then add a random offset of 0 … 4.9 ms. The ED always uses the CSMA grid for uplink regardless of its CSMA setting. The last position starts at 219 ms, so a 30 ms transaction still ends inside the slot.
3. **Transmit** at `round start + slot × 250 ms + 4 ms + position × 30 ms + offset` and wait for the ACK (4.7.2).
4. **Retry.** If no ACK arrives, move to the next position (`+30 ms + rand 0 … 7 ms`) and try again, up to `APTERYX_MAC_SLAVE_UL_RETRY_MAX` = 3 attempts per frame. A retry that would not end before the slot boundary is not sent in this slot ("EOS"); the attempt continues in the next UL slot, and when the round's UL slots are exhausted the frame stays queued and resumes after the next beacon.
5. After 3 failed attempts the frame is dropped ("drop UL req").

The Kiwi draft specified a listen-before-talk (LBT) check before each uplink transmission (random delay ≥ 10 ms, LBT 5 ms, retry on busy until end of slot). The reference ED currently transmits **without** CCA (`aptx_mac_start_transaction(..., E_MAC_CSMA_OFF)`); the random slot and position selection is the only collision avoidance. See 10, item A2.

**Implementation note.** The draft's 11 positions × 30 ms = 330 ms were longer than the 250 ms slot, so a transmission from a late position spilled into the following slot; from slot 30 that is the NA slot, where the AP refuses to acknowledge ("Illegal UL"). The grid is now 8 positions and retries are bounded by the slot boundary.

#### 4.8.4 Uplink slot (AP side)

The AP receiver is always on. It accepts a data frame and sends the ACK only if the frame arrived in a legal slot (`aptx_mac_master_is_ack_allowed`):

- in a DL slot, only from that slot's owner (the ED replying inside its own DL slot);
- in any UL slot (N+1 … 30), from any ED;
- never in the beacon slot or in slot 31.

A frame outside these rules is logged as "Illegal UL" and not acknowledged; its content is still delivered to the network layer.

#### 4.8.5 CSMA mode

`csmaMode` in the system configuration (CLI `csma`) selects, per node, whether its transmissions use CCA (3.1) and the longer transaction grid (30 ms units, 15 ms ACK timeout). The AP applies it to beacons, indicators, data and ACKs; it also switches the DL transaction budget to 12 per slot. The ED applies it to its ACKs only (see 4.8.3). Both sides of a network should use the same setting because the DL grid timing depends on it. Default: off.

### 4.9 Round skip (power saving)

In an idle ESL network an ED does not need to hear every beacon. The beacon's round-skip field tells EDs how many rounds they may sleep through:

| Value | Name | ED wakes up for beacons whose counter satisfies |
|---|---|---|
| 0 | `BCN_ROUND_SKIP_NoSkipping` | every beacon |
| 1 | `BCN_ROUND_SKIP_Align2` | `(counter & 0x1) == 0` |
| 2 | `BCN_ROUND_SKIP_Align4` | `(counter & 0x3) == 0` |
| 3 | `BCN_ROUND_SKIP_Align8` | `(counter & 0x7) == 0` |

Such a beacon is a **key beacon** (`aptx_mac_is_key_bcn`, which evaluates the low 4 bits of the counter). The ED rules:

- A change of the round-skip field in a received beacon resets the ED's idle-round counter to `MAC_SLAVE_IDLE_ROUND` = 5. The counter is also set to 5 on synchronisation and whenever the ED receives a data frame or queues an uplink frame.
- Every beacon the ED hears decrements the counter. Only when the counter has reached 0 and the mode is not 0 does the ED start skipping: after hearing a key beacon it sleeps `2^mode` rounds (16, 32 or 64 s) and wakes for the next key beacon.
- An ED with its own DL slot in the current round, or with uplink pending, does not skip the next round.

The AP side (`aptx_mac_master_set_roundskip`, exposed as the network "idle level" 0 … 3): a requested mode becomes active only at a beacon whose next counter value is a key beacon for **both** the old and the new mode, so that no ED misses the change. The AP's downlink planner follows the round skip: with an active mode > 0 it gives an ED DL slots in a round only when that round's beacon is a key beacon (every idle ED wakes for it) or when it heard the ED (uplink or DL ACK, the device table's last-seen time) within `MAC_SLAVE_IDLE_ROUND` − 1 = 4 rounds, so the ED is still awake; a broadcast goes only in key-beacon rounds. Other requests wait in the queue (no NACK counting), so the first downlink to an idle ED waits up to 16 / 32 / 64 s for its key beacon and the following ones flow every round while the ED stays awake. Lowering the idle level to 0 first is still the way to make a large downlink burst start at once. The application (`APTX_EVT_NWK_IDLE_MODE_CHANGED`) is notified when the active mode changes. The server sets or reads the idle level with `ESL_REQ_AP_SET_IDLE_LEVEL` (data: level 0 … 3, 0xFF = read only); the AP answers at once with `ESL_APRPT_IDLE_LEVEL` (active level, requested level, result) carrying the request's sequence number, and sends `ESL_APRPT_IDLE_LEVEL` again on its own (result 1) when the requested level becomes active, up to 8 rounds later. The AP console command `idle <0-3>` does the same locally. Tool: `aptxcmd idle [0-3]` (no level = read).

**Auto idle.** The AP configuration byte at offset 13 (7.1, AP console `autoidle <level> <minutes>`, `save` to keep it) lets the AP raise the idle level by itself: the high nibble is the level to enter (1 … 3), the low nibble the wait in units of 60 s (1 … 15 = 1 … 15 min); a value of 0 in either nibble turns it off. At every beacon the AP checks its DL queue (`aptx_mac_dl_get_device_num`), and every ED queue that drains (`APTX_EVT_NWK_DL_IDLE`) counts as activity; once no ED has had a downlink request pending for the whole wait it requests the configured level, which then becomes active and is announced as above. A new downlink request restarts the wait but does not lower the level again (the planner reaches idle EDs at their key beacons). Any other change of the requested level, from the server or the console, also restarts the wait, so after `idle 0` for a burst the AP returns to the configured level once the queue has been empty for the full wait again.

### 4.10 ED synchronisation state machine

```
                 +-----------+   activate   +----------+
                 |   NONE    |------------->|  SEARCH  |<-------------------+
                 +-----------+              +----+-----+                    |
                                                 |                          |
                     indicator received          |      beacon received     |
                   +-----------------------------+-----------------+        |
                   v                                               v        |
            +-------------+        beacon received          +-----------+   |
            |   SYNCING   |-------------------------------->|   CAMP    |   |
            +-------------+                                 +-----+-----+   |
                   |  no beacon in window                         |         |
                   +------------------------> SEARCH              | 3 beacons|
                                                                  | missed   |
         search window empty 5 times -> event LOST_SYNC,          +---------+
         then sleep 5 min and search 5 times again (bursts)
```

| State | Behaviour |
|---|---|
| NONE | Network not started. |
| SEARCH | Receiver on for 260 ms (`MAC_SEARCH_WINDOW`). A beacon moves the ED to CAMP (event `APTX_EVT_MAC_SYNCED`); an indicator moves it to SYNCING. If nothing is heard the receiver is closed and the search is repeated after `MAC_SEARCH_MASTER_INTERVAL` = 10 s plus a random 0 … 1 s. After a burst of `MAC_SEARCH_MASTER_RETRY` = 5 empty windows the ED sleeps `MAC_SEARCH_IDLE_INTERVAL_SEC` = 300 s plus a random 0 … 10 s and then runs the next burst of 5 windows, repeating until an AP is heard; the event `APTX_EVT_MAC_LOST_SYNC` is posted once per outage, at the end of the first burst. A new sequence (fresh burst, LOST_SYNC armed again) starts whenever the ED enters SEARCH from CAMP or SYNCING. |
| SYNCING | Sleeping until the beacon time computed from the indicator, then listening for `MAC_BCN_WINDOW` = 100 ms plus pre-open. A beacon moves the ED to CAMP; nothing heard returns it to SEARCH. |
| CAMP | Synchronised. Every beacon received is also a measurement of the AP's round length on the ED's own clock; the ED keeps a low-pass filtered estimate (first sample taken as is, then 1/8 of each new one, samples outside ±2 % of nominal ignored) and predicts the next beacon from that estimate rather than from the nominal 8 s, so the AP-to-ED clock error (6 ms per round was measured between an ER8130 ED and an EFR32 AP) does not accumulate over skipped rounds. It wakes before each beacon it must hear (4.9) by `MAC_RX_PRE_OPEN_MS` plus `MAC_RX_DRIFT_PER_ROUND_MS` for every round slept through since the last beacon received (round skip or a missed beacon), which now only has to cover the residual of the estimate, and listens for that lead plus 100 ms. On the ER8130: 15 ms early for the next round, 36 ms early for a round-skip-3 wake-up 8 rounds later. The ED log line `BCN:` shows the estimate as `RT=` in tu. The same estimate scales the slot grid inside the round: slot k starts at beacon time + k × RT / 32, so the DL receive windows and UL positions of late slots stay aligned even on an ED whose sleep clock is thousands of ppm off (an RC sleep clock was seen 3400 ppm slow, 25 ms by slot 30). | A missed beacon increments the lost counter and the ED retries at the next round with round skip disabled; `MAC_SLAVE_LOST_CONN_THRESHOLD` = 3 consecutive misses return it to SEARCH. In CAMP the ED processes DL and UL as in 4.8. |
| SLEEP | Reserved (defined in the state enum, not entered). |

MAC events posted to the upper layers: `START_SYNCING`, `SYNCED`, `LOST_SYNC`, `BCN_RECEIVED` (reserved), `BCN_TIME` (AP, each beacon), `RS_MODE_CHANGED` (AP).

### 4.11 Transceiver mode — Partial

`aptx_mac_init_transciver()` installs a MAC without TDMA: every data frame is sent immediately with CSMA and the receiver is always on. It exists for bench tests of the network and command layers (`apMode` = `AP_RUNNING_MODE_TRANSCEIVER` in the AP configuration); the AP application currently always starts the TDMA MAC.

---

## 5. Network layer

### 5.1 Network packet

A network packet is carried in the data payload of a data frame. It has a fixed 8-byte header whose content depends on the packet type, followed by an optional payload.

```
 +------+-----------------------------------------------+-------------------+
 | Type |           type-specific header (7 bytes)       |      Payload      |
 |  1   |                                               |   0 .. 210 bytes  |
 +------+-----------------------------------------------+-------------------+
  offset 0                                                8
```

`NWK_PKT_HEADER_LEN` = 8, `NWK_PKT_MAX_LEN` = 218, `NWK_PKT_MAX_PAYLOAD_LEN` = 210. A received data frame whose NWK part is shorter than 8 bytes is discarded.

| Type | Name | Direction | Status |
|---|---|---|---|
| 0x00 | null | | unused |
| 0x01 | Join request | ED → AP | Implemented |
| 0x02 | Join response | AP → ED | Implemented |
| 0x03 | Single-packet data | both | Implemented |
| 0x04 | Segmented data | AP → ED | Implemented on the AP (sender); the ED delivers segments to the application without reassembly (5.5). |
| 0x05 | Ping (device status query) | AP → ED | Not implemented |
| 0x06 | Ping response (device status report) | ED → AP | Not implemented |
| 0x07 … 0xFF | reserved | | Discarded ("unknown type") |

### 5.2 Join request (0x01)

```
 +------+--------+--------------------------------------------+
 | 0x01 | Req no |                reserved (6)                |
 +------+--------+--------------------------------------------+
```

| Field | Offset | Size | Description |
|---|---|---|---|
| Req no | 1 | 1 | Request number. Initialised to a random value at start-up and incremented per request; the response must echo it. |

No payload. Sent as a unicast data frame to the AP in an uplink slot.

### 5.3 Join response (0x02)

```
 +------+--------+--------+---------+-----------------------+
 | 0x02 | Req no | Accept |   NID   |      reserved (3)     |
 +------+--------+--------+---------+-----------------------+
```

| Field | Offset | Size | Description |
|---|---|---|---|
| Req no | 1 | 1 | Copied from the request. |
| Accept | 2 | 1 | 1 = accepted (`NWK_JOIN_RESP_ACCEPT`), 0 = rejected. |
| NID | 3 | 2 | Network address assigned to the ED: its index in the AP device table, 0 … `MAX_SLAVE_COUNT` − 1 (1499 in the reference AP; the field allows up to 65 535). 0 when rejected. |

Sent as a unicast data frame to the ED in a DL slot allocated to it.

### 5.4 Joining a network

```
      ED                         AP                      Application
       |                          |                            |
       |<------- beacon ----------|                            |
       |  MAC synced              |                            |
       |-- Join request (UL) ---->|                            |
       |                          | add to device table,       |
       |                          | NID = table index          |
       |                          |-- event NEW_DEVICE ------->|
       |<-- Join response (DL) ---|                            |
       |  NWK connected           |                            |
       |-- event CONNECTED -----> ED application               |
```

ED (`apteryx_network_slave.c`):

1. On `APTX_EVT_MAC_SYNCED` while in NWK state NONE, send a join request and start a `NWK_CONNECT_TIMEOUT` = 30 s timer; state CONNECTING.
2. On timeout, retry after `NWK_RECONNECT_TIME` = 10 s, up to `NWK_CONNECT_RETRY` = 3 retries. After the last retry the ED logs "Cannot connect to host" and stays in CONNECTING (no further action; see chapter 10, A3).
3. A join response is accepted only if it comes from the AP the MAC is camped on, has Accept = 1 and echoes the last request number. The ED then enters CONNECTED and posts `APTX_EVT_NWK_CONNECTED`. A rejection is logged and ignored (the pending timer will trigger a retry).

AP (`apteryx_network_master.c`):

1. On a join request, add or update the ED in the device table (status ACTIVE, RX latency from the frame). The table index becomes the NID.
2. Reply with Accept = 1 and the NID, or Accept = 0 if the table (`MAX_SLAVE_COUNT` entries) is full.
3. Post `APTX_EVT_NWK_NEW_DEVICE` with the device address to the application. This is posted on every join request, including a re-join of a known ED.

There is no leave or re-join signalling. An ED that re-synchronises after losing the AP keeps its NWK state; the AP learns of an ED again from any frame it sends (every received single-packet data frame refreshes the device table entry).

### 5.5 Single-packet data (0x03)

```
 +------+--------+--------------------------------------------+-------------+
 | 0x03 | Length |                reserved (6)                |   Payload   |
 +------+--------+--------------------------------------------+-------------+
```

| Field | Offset | Size | Description |
|---|---|---|---|
| Length | 1 | 1 | Number of payload bytes, 1 … 210. |
| Payload | 8 | Length | Application data, normally one ESL command (chapter 6). |

`aptx_nwk_send_data(addr, data, len)` builds this packet and queues one MAC data frame (unicast with ACK, or broadcast). On reception the payload is passed to the registered packet callback together with the receive metadata (timestamp, channel, frequency, RSSI). A packet whose MAC length is not greater than the 8-byte header is dropped.

### 5.6 Segmented data (0x04)

Used to move a block larger than one packet (an image, a firmware chunk) from the AP to one ED.

```
 +------+----------+---------------------+---------------------+-----------+----------+
 | 0x04 | Trans ID | Total segments      | Current segment     | reserved  | Payload  |
 |  1   |    1     |        2            |         2           |    2      | 1 .. 210 |
 +------+----------+---------------------+---------------------+-----------+----------+
```

| Field | Offset | Size | Description |
|---|---|---|---|
| Trans ID | 1 | 1 | Identifier of the transfer, incremented per stream started on the AP. |
| Total segments | 2 | 2 | Number of segments in the transfer, `ceil(total length / 210)`. |
| Current segment | 4 | 2 | Index of this segment, 0-based. |
| Payload | 8 | 1 … 210 | Segment data. Every segment except the last carries exactly 210 bytes; no padding is used, the length is taken from the MAC frame. |

AP (`nwk_master_segments_xfer`, up to `NWK_MAX_DL_STREAM_NUM` = 28 concurrent streams): the application supplies the total length and a fill callback; the MAC DL manager registers a stream request for the device and calls the callback for each segment when the segment is about to be sent in the device's DL slot, so the data never needs to be held in a frame queue. Each segment is a normal single-ACK transaction; a segment is retried in later slots until acknowledged, in order. When the device is declared lost (4.8.1) the stream is aborted and the application callback is told (`maxLen` = 0xFF). The AP marks the device INACTIVE. When the application's fill callback itself fails (returns < 0) the stream is dropped at once: the callback is told as for a normal end (`maxLen` = 0), the device keeps its status, and no further DL slots are allocated to that request.

ED (`nwk_slave_process_segments`): each segment is delivered to the registered segment callback with transfer ID, total, index and data. Reassembly into a buffer is the application's job; the reference ED application only logs the segment (chapter 10, A8).

### 5.7 Ping / ping response (0x05 / 0x06) — Not implemented

Reserved for an AP-initiated status query and the ED's report. The Kiwi draft requires the report to fit in one MAC frame. Neither side sends or handles these packets today; the ESL command layer's `ESL_REQ_DEVICE_REPORT` / `ESL_EDRPT_INFO` (6.3) serves as the status query.

### 5.8 ED network states

The Kiwi draft describes five ED states. They map onto the implementation as follows:

| Kiwi state | Implementation | Notes |
|---|---|---|
| POWER_ON | ED application `aptx_ed_init()` / `aptx_ed_start(mode)` | Radio and configuration initialised; MAC state NONE. Both ER8130 build configurations (`APTX_ED_BOOT_AUTOSTART`) start the normal ED at power-on unless a console key arrives within 3 s, which keeps the node in config mode where the CLI `net_start [mode]` command (7.2) starts the network by hand. |
| SEARCH_AP | MAC SEARCH / SYNCING (4.10) | |
| JOIN | MAC CAMP + NWK CONNECTING (5.4) | |
| READY | MAC CAMP + NWK CONNECTED | Application data may be exchanged. |
| SLEEP | Round skip within CAMP (4.9); sleep between search bursts within SEARCH (4.10) | There is no separate "AP not found" state: after a burst of 5 empty search windows the MAC posts LOST_SYNC, sleeps 5 minutes and searches 5 times again. |

"Lost sync" (3 missed beacons) returns the MAC to SEARCH but leaves the NWK state as it was, so the ED does not re-join when it finds the AP again.

---

## 6. ESL command layer

The ESL command layer carries commands between the server, the AP and the EDs. On the air a command is the payload of a single-packet network data packet (5.5); between server and AP the same bytes are meant to travel over a UART link (not implemented, 6.6).

### 6.1 Command format

```
 +-------------+---------+-------------+---------+----------------------+
 | Target addr | Command | Data length | Seq no  |         Data         |
 |   4 bytes   | 2 bytes |   3 bytes   | 3 bytes |       N bytes        |
 +-------------+---------+-------------+---------+----------------------+
  offset 0        4         6             9         12
```

| Field | Offset | Size | Description |
|---|---|---|---|
| Target address | 0 | 4 | Device address of the final receiver. `0` = the server, `0xFFFFFFFF` = all devices, otherwise an AP or ED address. |
| Command | 4 | 2 | Command code (6.2). |
| Data length | 6 | 3 | Number of data bytes N. |
| Sequence number | 9 | 3 | Per-sender command counter, modulo 2^24. A direct reply from the AP (`ESL_APRPT_INFO`, `ESL_APRPT_DEV_TABLE`) copies the sequence number of the request it answers; everything else uses the sender's own counter. |
| Data | 12 | N | Command-specific. N ≤ `ESL_CMD_MAX_DATA_LEN` = 198 for a command carried in one network packet. |

`ESL_CMD_HEADER_LEN` = 12. The Kiwi draft had a 3-byte reserved field in place of the sequence number; the implementation uses it as a sequence number.

### 6.2 Command codes

Command codes are grouped by direction. Requests from the server use the `ESL_REQ_` prefix and the 0x1000 block: 0x10xx to everyone, 0x11xx to the AP, 0x12xx to an ED. The AP issues `ESL_REQ_ED_*` requests itself as well (CLI `deviceinfo`, `list update`, `dltest`), so an ED handles them the same way whoever originated them. Reports from the AP to the server use the `ESL_APRPT_` prefix in the 0x2000 block. Reports from an ED use the `ESL_EDRPT_` prefix in the 0x3000 block whether they go to the AP or to the server; the target address in the header tells them apart (AP address, or 0 for the server).

| Code | Name | Direction | Data | Status |
|---|---|---|---|---|
| 0x0000 | `ESL_CMD_RESPONSE` | any | | Reserved |
| 0x1000 | `ESL_REQ_DEVICE_REPORT` | Server → all | none | Implemented on the ED (replies with 0x3001); the AP's own report is a stub. The AP CLI `deviceinfo` sends it to one ED or to all (6.3). |
| 0x1100 | `ESL_REQ_AP_READ_DEV_TABLE` | Server → AP | optional first NID (2) | Implemented (6.8); answered with `ESL_APRPT_DEV_TABLE` |
| 0x1101 | `ESL_REQ_AP_SETUP_DATA_TRANSFER` | Server → AP | 6.5 | Implemented |
| 0x1102 | `ESL_REQ_AP_WRITE_DATA` | Server → AP | 6.5 | Implemented |
| 0x1103 | `ESL_REQ_AP_REGISTER_CTRL` | PC tool → AP | optional 1 byte: 0 = release, otherwise register | Implemented (6.6); answered with `ESL_APRPT_INFO`, which tells the tool the AP mode |
| 0x1104 | `ESL_REQ_AP_SET_IDLE_LEVEL` | Server → AP | level (1): 0 … 3, 0xFF = read only | Implemented: network idle level = beacon round skip (4.9); answered by `ESL_APRPT_IDLE_LEVEL` |
| 0x1105 | `ESL_REQ_AP_FW_START` | PC tool → AP | length (4), CRC (2), product ID (4) | Implemented (6.12): stops the network; answered by `ESL_APRPT_FW_STATUS` |
| 0x1106 | `ESL_REQ_AP_FW_DATA` | PC tool → AP | offset (4) + up to 194 firmware bytes | Implemented (6.12); the ctrl ack carries the result |
| 0x1107 | `ESL_REQ_AP_FW_FINISH` | PC tool → AP | none | Implemented (6.12): validates the stage; answered by `ESL_APRPT_FW_STATUS` |
| 0x1108 | `ESL_REQ_AP_REBOOT` | PC tool → AP | none | Implemented (6.12): the AP resets 500 ms after the ack |
| 0x1109 | `ESL_REQ_AP_DL_DEMAND` | PC tool → AP | count (1) + entries of 11 bytes, 6.13 | RCP mode (6.13): frames each ED still needs. AP implemented, not yet verified; tool pending |
| 0x110A | `ESL_REQ_AP_DL_DATA` | PC tool → AP | 7-byte header + ESL command, 6.13 | RCP mode (6.13): one frame of a DL slot; the ctrl ack carries the result. AP implemented, not yet verified; tool pending |
| 0x1200 | `ESL_REQ_ED_REJECT` | Server → ED | | Not implemented |
| 0x1201 | `ESL_REQ_ED_TEST_DL` | Server / AP → ED | 198 bytes of test pattern (0x00, 0x01, …) | Implemented (test) |
| 0x1202 | (was `ESL_REQ_ED_QUERY_ALIVE`) | | | Removed; `ESL_REQ_DEVICE_REPORT` covers it. The value is kept unused so the other codes do not move. |
| 0x1203 | `ESL_REQ_ED_REBOOT` | Server / AP → ED | none | Implemented (6.4) |
| 0x1204 | `ESL_REQ_ED_UPDATE_IMAGE` | Server / AP → ED | 20-byte header + image chunk | Transport implemented; the ED only logs the chunks (6.9) |
| 0x1205 | `ESL_REQ_ED_DISPLAY_IMAGE` | Server / AP → ED | image slot (1) | Implemented: show a stored image on the panel (6.9); answered by `ESL_EDRPT_IMAGE_DISPLAYED` |
| 0x1206 | `ESL_REQ_ED_FW_START` | Server / AP → ED | 14 bytes, 6.11 | Implemented: open (or close) a firmware update session; answered by `ESL_EDRPT_FW_STATUS` |
| 0x1207 | `ESL_REQ_ED_FW_DATA` | Server / AP → ED | 14-byte header + firmware chunk, 6.11 | Implemented: one chunk of a firmware segment |
| 0x1208 | `ESL_REQ_ED_CLEAR_IMAGE` | Server / AP → ED | slot mask (1) | Implemented: erase the selected image slots (6.9); answered by `ESL_EDRPT_IMAGE_CLEARED` |
| 0x2000 | `ESL_APRPT_INFO` | AP → Server | AP address (4), AP mode (1): 0 = NCP, 1 = RCP, product ID (4) | Implemented over the ctrl channel (6.6); an AP that sends only the address is NCP; the product ID is what an AP firmware update must carry (6.12) |
| 0x2001 | `ESL_APRPT_ED_CONNECTED` | AP → Server | ED address (4) | Implemented: on every accepted join request and when an inactive ED is heard again (6.6) |
| 0x2002 | `ESL_APRPT_ED_LOST_CONN` | AP → Server | ED address (4) | Implemented: when a downlink to the ED gives up after the NACK limit (6.6) |
| 0x2003 | `ESL_APRPT_ACCEPT_DATA_TRANSFER` | AP → Server | 6.5 | Sent over the ctrl channel (6.6) |
| 0x2004 | `ESL_APRPT_REQUEST_DATA` | AP → Server | 6.5 | Sent over the ctrl channel (6.6) |
| 0x2005 | `ESL_APRPT_FINISH_DATA_TRANSFER` | AP → Server | 6.5 | Sent over the ctrl channel (6.6) |
| 0x2006 | `ESL_APRPT_DEV_TABLE` | AP → Server | 6.8 | Implemented over the ctrl channel |
| 0x2007 | `ESL_APRPT_JOB_DONE` | AP → Server | ED address (4), command (2), index (1), result (1) | Implemented: end of a multi-chunk job (6.9) |
| 0x2008 | `ESL_APRPT_IDLE_LEVEL` | AP → Server | active (1), requested (1), result (1: accepted, 0: level out of range) | Implemented: reply to `ESL_REQ_AP_SET_IDLE_LEVEL` (request sequence number), and sent on its own when the active level changes (4.9) |
| 0x2009 | `ESL_APRPT_FW_STATUS` | AP → PC tool | request (2), result (1), next offset (4) | Implemented (6.12): reply to `ESL_REQ_AP_FW_START` / `ESL_REQ_AP_FW_FINISH` (request sequence number) |
| 0x200A | `ESL_APRPT_DL_FETCH` | AP → PC tool | 10 bytes, 6.13 | RCP mode (6.13): asks for the frames of one DL slot. AP implemented, not yet verified; tool pending |
| 0x200B | `ESL_APRPT_DL_RESULT` | AP → PC tool | 14 bytes, 6.13 | RCP mode (6.13): outcome of one DL slot. AP implemented, not yet verified; tool pending |
| 0x3000 | (was `ESL_EDRPT_ALIVE`) | | | Removed with 0x1202; the value is kept unused. |
| 0x3001 | `ESL_EDRPT_INFO` | ED → Server | 6.3 | Implemented |
| 0x3002 | `ESL_EDRPT_REBOOTED` | ED → Server | none | Implemented: reply to `ESL_REQ_ED_REBOOT` (6.4) |
| 0x3003 | `ESL_EDRPT_IMAGE_UPDATED` | ED → Server | 13 bytes, 6.9 | Implemented: the image of an `ESL_REQ_ED_UPDATE_IMAGE` transfer has been written to the ED's flash (or failed), sent after the ED re-synchronises |
| 0x3004 | `ESL_EDRPT_IMAGE_DISPLAYED` | ED → Server | slot (1), result (1) | Implemented: outcome of `ESL_REQ_ED_DISPLAY_IMAGE` (6.9) |
| 0x3005 | `ESL_EDRPT_FW_STATUS` | ED → Server | 9 bytes, 6.11 | Implemented: firmware update progress (session opened, segment stored, complete, aborted) |
| 0x3006 | `ESL_EDRPT_IMAGE_CLEARED` | ED → Server | 5 bytes, 6.9 | Implemented: outcome of `ESL_REQ_ED_CLEAR_IMAGE` |
| 0xA000 | `SENSOR_DATA_REPORT` | sensor report | | Reserved for a sensor product |
| 0xA800 | `SENSOR_CMD` | | | Reserved |

### 6.3 ED device information (`ESL_EDRPT_INFO`)

Sent by the ED in response to `ESL_REQ_DEVICE_REPORT`, and once on its own after the first join following each reboot (1 s plus a random 0 to 8 s, so EDs restarted together spread over the uplink slots; later re-joins and re-syncs do not repeat it); target address 0 (server), relayed by the AP. The AP also decodes the reply for its console (`ED info <addr>: fw …, product …, batt …, rssi … dBm, parent …, epd panel <id> <w>x<h> fmt <f>` or `epd none`, then `, <n> image slots`) before relaying it; a reply shorter than 22 data bytes is reported as "short reply", the EPD part is printed only when the reply carries at least 28 bytes and the slot count only with 29.

The AP CLI command `deviceinfo <devAddr_hex>` sends `ESL_REQ_DEVICE_REPORT` to one ED; `deviceinfo ffffffff` or `deviceinfo all` broadcasts it (target `0xFFFFFFFF`), and every camped ED answers in its own UL slot. The data in the reply:

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Device address |
| 4 | 4 | Firmware version `aptx_ed_get_fw_version()`: major (bits 31..24), minor (bits 23..16), build number (bits 15..0, counted per board configuration before each build) |
| 8 | 4 | Product ID `APTX_ED_PROD_ID` (`application/common/apteryx_product.h`): 0xEA (bits 31..24), product type (bits 23..20, 2 = ED), ED model (bits 11..0, `APTX_PROD_ED_MODEL` per build configuration: EVK 0x002, EVK with the virtual BWR panel 0x003, a customer board 0x001, 0xFFF when not set). A firmware update checks it (6.11). |
| 12 | 4 | Battery voltage (`platform_get_battry_voltage()`, unit defined by the platform port). ER8130: the raw 12-bit ASARADC reading of `ASARADC_VIN_BATTERY` with the 1.6 V reference (0…4095, the value the WISEDemoApp sensor reports), not millivolts; the EFR32 port returns 0 |
| 16 | 2 | RSSI of the last received frame, dBm, signed |
| 18 | 4 | Parent (AP) address |
| 22 | 1 | EPD panel ID, `WISE_EPD_PANEL_*` from `middleware/wise_epd/wise_epd_drivers.h` (1 JD BWRY 122×250, 2 JD79651 BWR 152×296, 3 XT E0266A146, 255 virtual 128×80); 0 = no panel |
| 23 | 1 | EPD pixel format, `WISE_EPD_PIXEL_FMT_T` (0 = 1 bpp BW, 1 = 2 bpp BWRY, 2 = 2 bpp BWR); 0 when there is no panel |
| 24 | 2 | EPD width in pixels, 0 when there is no panel |
| 26 | 2 | EPD height in pixels, 0 when there is no panel |
| 28 | 1 | Image slots in the ED's flash (6.9 ED storage): the number of images the ED can hold, 0 when it has no panel or no storage area |
| 29 | 4 | Bulk buffer size in bytes (`ESL_ED_BULK_BUF_SIZE`, 6.9 ED storage): the largest transfer the ED can stage in RAM, e.g. one image |
| 33 | 1 | Valid image slots, one bit per slot: bit i set = slot i holds an image (header present and consistent); bits from byte 28 up are 0; a firmware update clears the slots it overwrites (6.9) |

The length field and the frame carry exactly these 34 bytes (earlier builds sent 33, 29, 28, and before that 22 bytes padded to a 32-byte data area; receivers treat the trailing fields as optional). The EPD fields are compile-time constants: the ER8130 ED build takes them from `EPD_PANEL` in the board header (for example XT E0266A146 152×296 BWRY on a customer board, virtual 128×80 BW on the EVK); the EFR32 ED has no panel and reports 0.

### 6.4 Reboot request

An alive check is a device report (6.3): `ESL_REQ_DEVICE_REPORT`, usually broadcast, answered by every ED with `ESL_EDRPT_INFO`. The earlier dedicated pair `ESL_REQ_ED_QUERY_ALIVE` / `ESL_EDRPT_ALIVE` (0x1202 / 0x3000) has been removed; the AP CLI `list update [sec]` and the tool's `aptxcmd report` use the device report.

`ESL_REQ_ED_REBOOT` (AP → one ED, no data; AP CLI `edreboot <devAddr_hex>`) makes the ED queue an `ESL_EDRPT_REBOOTED` reply (target 0, header only) and wait for the MAC to report the outcome of that UL frame (`APTX_EVT_MAC_UL_DONE` when acknowledged, `APTX_EVT_MAC_UL_DROPPED` after the retries are exhausted). Once no UL frame is pending any more the ED starts a 2 s one-shot timer and calls `platform_soft_reset()` when it fires, so the reply reaches the AP before the node disappears; the AP prints "ED <addr>: rebooting" and relays the reply to the server stub. A second request while one is pending is ignored. The ED rejoins after the reset like any power-up, and the AP keeps its device-table entry.

### 6.5 Data stream from the server to an ED

A block of data for an ED (for example an image) is first staged in the AP and then sent over the air as a segmented transfer (5.6). The server-facing command sequence:

```
   Server                          AP                                ED
     |-- SETUP_DATA_TRANSFER ------>|  reserve buffer space            |
     |<-- ACCEPT_DATA_TRANSFER -----|  (accept = 1/0)                  |
     |<-- REQUEST_DATA -------------|  ask for `length` bytes          |
     |-- WRITE_DATA (seg 0..k) ---->|  fill buffer                     |
     |                              |-- segmented data (0x04) -------->|
     |                              |   one segment per transaction    |
     |<-- FINISH_DATA_TRANSFER -----|  finished = 1, or 0 on abort     |
```

Data fields:

| Command | Data |
|---|---|
| `SETUP_DATA_TRANSFER` | ED address (4), total length (4), stream ID (2) |
| `ACCEPT_DATA_TRANSFER` | ED address (4), stream ID (2), accept (1) |
| `REQUEST_DATA` | ED address (4), stream ID (2), length (4) |
| `WRITE_DATA` | ED address (4), total length (4), stream ID (2), total segments (2), segment index (2), then the segment bytes |
| `FINISH_DATA_TRANSFER` | ED address (4), stream ID (2), finished (1) |

The AP holds streams in a 4 kB ring buffer (`ESL_AP_DATA_STREAM_BUFFER_SIZE`), at most 40 streams (`ESL_MAX_AP_DATA_STREAM_NUM`), and processes one incoming stream at a time: a stream is requested, filled by `WRITE_DATA` segments in order, and when complete handed to the network layer as a segmented transfer; the buffer space is released when the transfer finishes or is aborted.

### 6.6 AP to PC tool link (ctrl channel)

The AP talks to a PC tool over its console UART using the WISE SDK control-packet framing (`middleware/wise_ctrl_cmd/wise_ctrl_packet.c`, also compiled into the AP):

```
FC FC FC len_h len_l <payload: 1 … 256 bytes> crc8
```

`crc8` is CRC-8/CCITT (poly 0x07, init 0) over the two length bytes and the payload. The packet parser runs in front of the text CLI on the same UART: bytes that belong to a frame (and any byte ≥ 0x80) never reach the CLI, so the tool and a terminal can share the port, with CLI text interleaved between frames. The reference AP runs this UART at 921600 baud: a full round of 28 DL slots needs about 67 frames of 210 bytes per second, which 115200 baud (about 52 frames/s) cannot deliver. Frames are binary: the AP must write them with every text conversion of its console disabled (in particular the automatic LF to CR LF expansion of the Silicon Labs iostream), otherwise a frame containing 0x0A is lengthened by one byte and dropped by the tool.

The AP implements only one control command (`protocol/apteryx/application/ESL_AP/aptx_ctrl_cmd.c`; the SDK's system command set `wise_ctrl_cmd.c` is not compiled):

| Direction | Payload | Meaning |
|---|---|---|
| PC → AP | `05 10` + ESL command | `WISE_CMD_TYPE_APP` / `CMD_APP_ESL`: one ESL command (header 6.1 + data) handled as if it came from the server (source address 0). A target of the AP's own address, 0 or `0xFFFFFFFF` is handled by the AP; any other target is forwarded to that ED over the air. |
| AP → PC | `85 10` + result + seq (3 bytes) | Acknowledge of the frame above: 1 = accepted, 0 = unsupported type / sub command, ESL command shorter than 12 bytes, or a command for an ED that the AP could not queue (longer than one packet, out of DL request memory, or the ED already holds its share of the AP's DL budget, see 6.9 back-pressure: retry a slot later). `seq` echoes the request's sequence number so the PC may keep several requests outstanding and match each ack; it is absent when the request was too short to carry one. |
| AP → PC | `05 10` + ESL command | Report from the AP (`ESL_APRPT_*`; a direct reply carries the request's sequence number) or a relayed ED message (`ESL_EDRPT_*`: those addressed to the server, target 0, and `ESL_EDRPT_ALIVE`). Every relayed ED message has its target field rewritten to the sending ED's address, so header-only reports (ALIVE, REBOOTED) still identify the ED. A relayed message carries 6 bytes after the ESL data: channel (1), RSSI (1, signed dBm), frequency (4, Hz, BE); the ESL length field marks where they start. |

Any other control type or sub command is answered with result 0. Responses the tool might send are ignored.

**Registration.** The AP sends nothing on the channel until the tool registers with `ESL_REQ_AP_REGISTER_CTRL` (target = AP address or 0, no data or a non-zero byte); the AP replies `ESL_APRPT_INFO` (its address and mode, below) and from then on relays ED messages (server-addressed reports and alive replies) and sends its own reports. The same request with a data byte of 0 releases the channel. Registration is not persistent: it is lost on an AP reset, and the AP prints "PC tool registered on the ctrl channel" / "released" on the console. Before registration, relayed messages are dropped with a debug line.

**AP mode.** The AP is built in one of two modes, selected by the compile option `APTX_AP_MODE_NCP` or `APTX_AP_MODE_RCP` (none means NCP, both is a build error), and reports it in the mode byte of `ESL_APRPT_INFO`. The tool reads it from the registration reply before it starts any job. An AP that sends only the 4-byte address predates the field and is NCP.

| Mode byte | Mode | The AP keeps | The tool |
|---|---|---|---|
| 0 | NCP (`APTX_AP_MODE_NCP`) | device table, DL budget and job table, the DL frames the tool hands over (this section) | hands over whole jobs and waits for `ESL_APRPT_JOB_DONE` |
| 1 | RCP (`APTX_AP_MODE_RCP`) | MAC / NWK and the slot schedule only | keeps the device and job state and supplies the DL data slot by slot (6.13); the tool does not support it yet |

**Device notifications.** `ESL_APRPT_ED_CONNECTED` (ED address) is sent whenever the AP accepts a join request, including a re-join of a known ED, and when an ED marked inactive sends a frame again. `ESL_APRPT_ED_LOST_CONN` (ED address) is sent when the AP marks an ED inactive, which happens when a downlink to it, a single packet or a stream, gives up after the NACK limit (4.8; the AP prints "Device lost" and drops the ED's pending requests). It is sent once per transition to inactive. There is no keep-alive timeout, so an ED that simply stops talking without any pending downlink is not reported and shows up only through the device table's last-heard time (6.8). Both are AP-originated reports and use the AP's own sequence counter.

The AP → Server frames of the data stream (6.5) and `ESL_APRPT_ED_CONNECTED` are produced by the same functions as before (`esl_ap_report_info`, `esl_ap_report_new_device`, `esl_ap_accept_data_stream`, `esl_ap_request_stream_data`, `esl_ap_finish_stream`, `esl_ap_forward_to_server`), now delivered through this channel instead of the removed Kiwi UART layer.

### 6.7 ED command handling

The ED application registers `esl_process_command` as the network packet callback. A command is accepted when its target is the ED's own address or `0xFFFFFFFF`; otherwise it is dropped ("Invalid target address"). Handled requests: `ESL_REQ_DEVICE_REPORT` (reply with ED info), `ESL_REQ_ED_TEST_DL` (dump), `ESL_REQ_ED_QUERY_ALIVE` (reply alive), `ESL_REQ_ED_REBOOT` (reply, then reset; 6.4). All other commands are ignored silently.

### 6.8 Device table read (`ESL_REQ_AP_READ_DEV_TABLE` / `ESL_APRPT_DEV_TABLE`)

The tool reads the AP's device table one page at a time. `ESL_REQ_AP_READ_DEV_TABLE` (target = AP address or 0) carries an optional 2-byte first NID (big-endian; absent = 0). The AP answers with `ESL_APRPT_DEV_TABLE` (target 0) holding the occupied entries with NID ≥ first NID, in NID order, as many as fit in one frame:

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | Total number of joined EDs in the table |
| 2 | 2 | First NID requested |
| 4 | 1 | Entries in this page (0 … 19) |
| 5 | 2 | NID to request next, `0xFFFF` when there is no occupied entry after this page |
| 7 | 10 × count | Entries |

Entry (10 bytes): NID (2) = table index assigned at join; device address (4); status (1): 0 none, 1 active, 2 inactive (DL stream aborted after NACKs); RX latency (1), ms, the ED's TX→RX switch time from `RF_ATTR`; seconds since the AP last received a frame from the ED (2), `0xFFFF` when never heard or ≥ 65535 s.

A page carries at most 19 entries (`ESL_CMD_MAX_DATA_LEN` 198 − 7 header bytes). The tool repeats the request with the returned next NID until it reads `0xFFFF`; the "total" field lets it check that no entry was missed. Entries can change between pages (an ED may join or be removed), so the total is only a hint. The reply goes through the ctrl channel and is dropped when no tool is registered (6.6).

### 6.9 Image update (`ESL_REQ_ED_UPDATE_IMAGE`)

An image reaches an ED as a sequence of `ESL_REQ_ED_UPDATE_IMAGE` commands, each carried like any other ED-targeted command: the tool sends it through the ctrl channel (6.6), the AP queues it as one single-packet downlink and acknowledges the ctrl frame with 1, or 0 when it could not queue it (the tool then waits and resends the same chunk). The MAC transaction (4.7) delivers each packet reliably, so no application-level acknowledgement is defined yet. The data area is a fixed 20-byte header followed by up to 178 image bytes (`ESL_IMG_MAX_CHUNK_LEN`):

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | Image index: slot on the ED |
| 1 | 1 | Pixel format, `WISE_EPD_PIXEL_FMT_T`: 0 = 1 bpp BW, 1 = 2 bpp BWRY, 2 = 2 bpp BWR |
| 2 | 2 | Width in pixels |
| 4 | 2 | Height in pixels |
| 6 | 1 | Compression: 0 = none, 1 = run-length (PackBits, see below); others reserved |
| 7 | 1 | Flags: bit 0 = refresh the panel once the last chunk is in; bit 1 = chunk bytes are scrambled (see below) |
| 8 | 4 | Total length in bytes: of the image, or of the compressed stream when compression ≠ 0 |
| 12 | 4 | Byte offset of this chunk in the image (in the compressed stream when compression ≠ 0) |
| 16 | 2 | Chunk index, 0-based |
| 18 | 2 | Number of chunks |
| 20 | N | Chunk bytes, N ≤ 178 |

Every chunk repeats the description so the ED can validate each one independently and act on the last one (chunk index = number − 1) regardless of order.

**Compression.** With compression 1 the sender run-length codes the whole image (`middleware/wise_img_codec`, PackBits) and cuts the resulting stream into chunks; total length, chunk offsets and chunk bytes then describe the stream, not the image. The stream is a sequence of packets, each led by a control byte n: 0x00 … 0x7F = the next n + 1 bytes are copied (1 … 128 literal bytes), 0x81 … 0xFF = the next byte is repeated 257 − n times (2 … 128), 0x80 = no-op. A packet may straddle two chunks. The ED decodes every chunk into its bulk buffer as it arrives (`wise_img_codec_rle_dec_feed`, three bytes of state between chunks), so it never holds the compressed stream: the decoded image must fit the slot and the bulk buffer like an uncompressed one, a stream that decodes past that is dropped at the chunk where it overflows, and one that ends inside a packet is dropped at the last chunk. The slot keeps the decoded image (its header records compression 0), and `ESL_EDRPT_IMAGE_UPDATED` reports the decoded length and the CRC-16 of the decoded bytes. Single-colour areas, the bulk of an ESL image, shrink to two bytes per 128 pixels-bytes of the same value; data that does not repeat grows by at most one byte in 128. Scrambling applies to the chunk bytes as sent, so with both flags the sender compresses first and scrambles each chunk, and the ED descrambles before it decodes.

**Scrambling.** Image rows of one colour produce hundreds of identical bits in a row (a black BWRY row is 38 × 0x00, a red one 38 × 0xFF), and the ER8130 receiver loses such long frames (CRC errors on about a quarter of the chunks in the first test). With flag bit 1 set, the sender XORs the chunk bytes with the PRBS9 sequence used by the `per` test (polynomial x⁹ + x⁵ + 1, seed 0x1FF, LSB first: FF C1 FB E8 …), restarted at the first byte of every chunk; the ED XORs again to recover the data. The header is never scrambled. Row data follows the `wise_epd` convention: rows top to bottom, `WISE_EPD_ROW_BYTES(width, format)` bytes per row, the first pixel of a row in the most significant bits of the first byte.

**Completion.** The AP tracks one job per ED: each forwarded `ESL_REQ_ED_UPDATE_IMAGE` chunk (or `ESL_REQ_ED_TEST_DL` chunk, 6.10) records the image index, and the chunk with index = number − 1 marks the job as fully queued. When the MAC reports that every downlink queued for that ED has been acknowledged, the AP sends `ESL_APRPT_JOB_DONE` to the tool: ED address (4), the request command (2, `0x1204`), image index (1), result (1: 1 = every chunk acknowledged, 0 = aborted because the AP gave the ED up, 6.6 device notifications). The report is not sent when the queue merely drains between chunk bursts, and the ED's own processing of the image is not part of it. The tool keeps the job in its queue until this report (or a timeout) and runs jobs one at a time, so an ED never has two jobs in flight.

**Back-pressure.** The AP keeps at most `ESL_AP_DL_BUDGET_FRAMES` (380) tool-originated frames queued in total, about 114 KB of DL buffers. The budget is shared equally by the EDs that currently have frames pending: one ED alone may hold 190 frames (10 slots a round), five EDs 76 each, never less than 19. A chunk beyond the ED's share is refused with ctrl ack 0 and the tool offers it again a slot later, so a long transfer is paced over several rounds while other EDs keep their share.

**ED storage.** The ED keeps the images in the flash area its platform provides; on the ER8130 that is the data part of the `wise_file_system` ESFU partition (the firmware-update staging area, 192 KB minus its 4 KB header sector), located through the file system and accessed with `wise_flash_api`. The area is cut into equal slots, one per image index, each starting on an erase-sector boundary and stacked down from the top of the area: slot size = ROUND_UP(64-byte header + panel frame bytes, erase size); number of slots = min(8, area / slot size); slot i starts at area size − (i + 1) × slot size, so slot 0 is the last slot size bytes of the area. A 152 × 296 BWRY panel (11,248 bytes, 3 sectors) gets 8 slots in the top 96 KB, a 128 × 80 BW one (1,280 bytes, 1 sector) 8 slots in the top 32 KB. The chunks of a transfer are collected in the ED's bulk buffer, one static RAM buffer of `ESL_ED_BULK_BUF_SIZE` bytes (16,384 by default, set by the build) shared by every large transfer the ED stages, one at a time; an image larger than the buffer is refused at chunk 0 (they must arrive in order, offset continuing the previous one; chunk 0 opens the transfer, a gap drops it). Nothing is written while the transfer runs: flash erase and program stall the ER8130 (it executes from that flash) for longer than the slot timing tolerates. 200 ms after the last chunk, once its ACK has left, the ED leaves the network (`aptx_nwk_stop`: every MAC wake-up and window cancelled), erases the slot, programs the image and writes the header last (magic `ESIM`, version, index, format, width, height, compression, flags, data length, CRC-16 of the data, sequence number, CRC-16 of the header; a slot whose header is erased or inconsistent holds no image), shows the image when the refresh flag asked for it, then searches for the AP again (`aptx_nwk_start`). The AP keeps the ED's device table entry, so a re-synchronisation is enough. Once synchronised the ED sends `ESL_EDRPT_IMAGE_UPDATED` to the server (relayed to the tool): index (1), result (1: 1 stored, 0 flash error), image bytes (4), CRC-16 (2), erase time ms (2), program time ms (2), flags (1: bit 0 = displayed). The area is also the firmware update stage (6.11), which is written from offset 0 up: a firmware overwrites only the slots it reaches, highest index first, and because a slot's header is its lowest part, every slot it reaches loses its header. The ED drops such a slot from its table as soon as the segment that reaches it is written, so every later `ESL_EDRPT_FW_STATUS` (byte 8) and `ESL_EDRPT_INFO` (byte 33) already shows it empty, and so does the scan after the reboot; the slots above the firmware keep their images. The server resends the images it still needs after the update. With slots at the top, the firmware has the area below them: 92 KB under 8 BWRY slots, 156 KB under 8 BW slots. The image store never updates the partition info, so the AppLoader never mistakes images for firmware. The ED CLI `img list|show <idx>|erase <idx>|all` lists the slots (with a CRC check), shows one on the panel, or erases; `img gen` writes a pattern through the same RAM-then-commit path, immediately, since no network is running.

**Display request.** `ESL_REQ_ED_DISPLAY_IMAGE` (data: the image slot, 1 byte) asks the ED to show a stored image. The ED checks the slot at once: an empty slot, or an ED that is still writing or showing another image, is answered right away with `ESL_EDRPT_IMAGE_DISPLAYED` (slot, result 0 = empty, 3 = busy). Otherwise, 200 ms later (after its ACK), the ED leaves the network as for an image commit, refreshes the panel (tens of seconds), re-synchronises and then reports result 1 (displayed) or 2 (the image does not fit the panel or the refresh failed). A broadcast target shows that slot on every ED. The AP prints the result and relays it; it does not track the request as a job (no `ESL_APRPT_JOB_DONE`). The tool runs a request to one ED as a job (`aptxcmd display <devAddr_hex> <slot>` or `job add display`) and removes it only when that ED's `ESL_EDRPT_IMAGE_DISPLAYED` arrives: done for result 1, failed otherwise or after 120 s without a report. `aptxcmd display ffffffff <slot>` sends one broadcast request without a job and prints each ED's report as it arrives; `job add display ffffffff <slot>` queues one job per ED in its list instead.

**Clear request.** `ESL_REQ_ED_CLEAR_IMAGE` (data: a slot mask, 1 byte, bit i = slot i) asks the ED to erase image slots. A mask that selects none of the ED's slots, or an ED that is writing, showing or clearing images or running a firmware update, is answered right away with `ESL_EDRPT_IMAGE_CLEARED` (result 0 = no such slot, 3 = busy). Otherwise, 200 ms later (after its ACK), the ED leaves the network as for an image commit, erases every selected slot (all its sectors, whether it held an image or not), re-synchronises and reports. `ESL_EDRPT_IMAGE_CLEARED` data (5 bytes): requested mask (1), result (1: 1 cleared, 0 no such slot, 2 erase failed, 3 busy), valid image slots afterwards (1, one bit per slot as in 6.3 byte 33), erase time in ms (2). A broadcast target clears the same slots on every ED. The AP prints the result and relays it; it does not track the request as a job. The tool runs a request to one ED as a job (`aptxcmd imgclear <devAddr_hex> <mask_hex>` or `job add clear`, `all` = ff) that ends on that ED's report (done for result 1, failed otherwise or after 120 s); `aptxcmd imgclear ffffffff <mask>` sends one broadcast without a job and `job add clear ffffffff <mask>` queues one job per ED in its list.

Current state: the tool (`aptx_job_mgr`, `aptxcmd imgpattern <devAddr_hex> [index] [pattern] [refresh]`, same as `job add image`) has no image source yet. It generates one of six test patterns in the ED's panel format as reported by `ESL_EDRPT_INFO` (6.3), each in the colours the panel has (black, white, red, yellow): 0 test (border, colour bands, checkerboard), 1 blocks (32-pixel colour blocks, neighbours always different), 2 vertical bands, 3 diagonal bands, 4 concentric frames and 5 horizontal bands (16 pixels each; frames 12). Patterns 0 and 5 are drawn like the ED's own `img gen` test and stripes. It always sets the scrambling flag and does not compress yet (compression 0). A 152 × 296 BWRY image is 11,248 bytes = 64 chunks.

### 6.10 Downlink data test (`ESL_REQ_ED_TEST_DL`)

A pure downlink throughput test: the tool sends a block of random bytes to one ED in chunks of `ESL_REQ_ED_TEST_DL` and the ED only prints what it received. Each chunk carries a 12-byte header so the AP can report completion (6.9) and the ED can check the pieces:

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Total length of the transfer, bytes |
| 4 | 4 | Byte offset of this chunk |
| 8 | 2 | Chunk index, 0-based |
| 10 | 2 | Number of chunks |
| 12 | ≤ 186 | Test bytes |

The AP tracks the chunks like an image job and sends `ESL_APRPT_JOB_DONE` with cmd `0x1201` and index 0 when the ED has acknowledged the last one; the back-pressure of 6.9 applies, so a transfer longer than the ED's share of the DL budget is paced by the tool across several rounds. The AP's own CLI `dltest` still sends header-less test frames, which the ED dumps as before.

Tool: `job add data <devAddr_hex> [bytes]` queues one transfer (default: a random size between 30,000 and 40,000 bytes); `testdldata <total>` keeps up to 20 such jobs to random EDs in the queue, like `testdlimg <total>` does for images.

### 6.11 Firmware update (`ESL_REQ_ED_FW_START` / `ESL_REQ_ED_FW_DATA` / `ESL_EDRPT_FW_STATUS`)

The server replaces an ED's firmware over the air. The new binary (the same `.bin` the build produces and the AppLoader runs from the application partition) is written to the ED's firmware update stage; on ER8130 that is the `wise_file_system` ESFU partition, the area the image slots also use (6.9). At the next boot the AppLoader finds the stage valid (length and CRC recorded, CRC matching the flash), copies it to the application partition, invalidates the stage and starts the new firmware. A power loss before the stage is valid leaves the old firmware running; one during the copy repeats the copy at the next boot.

The binary goes to the ED in **segments** of `segSize` bytes: a multiple of the flash erase size (4 KB) and at most the ED's bulk buffer (`ESL_EDRPT_INFO`, 6.3; 16 KB by default), so a 90 KB firmware takes 6 segments. The ED collects one segment in the bulk buffer, checks its CRC, then writes it 200 ms after the last chunk with the network stopped (erase, program, read back), like an image commit, and reports after the re-synchronisation. The server sends the next segment only after that report: the ED does not receive while it writes. All CRCs are CRC-16/KERMIT (reflected polynomial 0x1021) with seed 0xFFFF, the check `wise_file_system` applies to the partition.

`ESL_REQ_ED_FW_START` data (14 bytes):

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Firmware length, bytes; 0 closes (aborts) the session |
| 4 | 2 | CRC of the whole firmware |
| 6 | 4 | Product ID the firmware is built for; must equal the ED's (`aptx_ed_get_product_id()`, also in 6.3) |
| 10 | 4 | Segment size, bytes |

The ED answers at once with `ESL_EDRPT_FW_STATUS` event STARTED. It refuses (result ≠ 1) a product ID that is not its own, a firmware larger than the stage (188 KB on ER8130), a segment size that is not an erase-size multiple or does not fit the bulk buffer, a busy bulk buffer or a pending image write / display, and a platform without a stage (EFR32 ED: "no storage"). A new start replaces a running session. While a session is open, and after it completed until the reboot, the ED refuses image transfers and displays (the stage holds the firmware). A session that receives no data for 180 s is closed (event ABORTED).

`ESL_REQ_ED_FW_DATA` data: a 14-byte header, then up to 184 firmware bytes:

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | Segment index, 0-based; firmware offset = index × segment size |
| 2 | 1 | Flags: bit 1 = scrambled with PRBS9 as in 6.9 |
| 3 | 1 | Reserved, 0 |
| 4 | 2 | CRC of the whole segment |
| 6 | 2 | Chunk index within the segment, 0-based |
| 8 | 2 | Number of chunks in the segment |
| 10 | 4 | Byte offset of this chunk within the segment |
| 14 | ≤ 184 | Firmware bytes |

Chunk 0 (re)starts the collection of the expected segment; the chunks must follow in order (duplicates are dropped). Only the last chunk of a segment produces a report, so a segment with a missing chunk is answered SEQUENCE and simply sent again from chunk 0. The last chunk of a segment that was already stored is answered "stored" again without rewriting (the server missed the report), and one of a later segment is answered SEQUENCE with the segment the ED expects. The AP tracks each segment as a job (index = segment & 0xFF) and sends `ESL_APRPT_JOB_DONE` with cmd `0x1207` when the ED has acknowledged its chunks; the back-pressure of 6.9 applies.

`ESL_EDRPT_FW_STATUS` data (9 bytes):

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | Event: 1 STARTED, 2 SEGMENT (stored or refused), 3 COMPLETE, 4 ABORTED |
| 1 | 1 | Result: 1 OK, 2 bad parameter, 3 product ID mismatch, 4 busy, 5 no storage, 6 no session, 7 sequence (wrong segment or chunks missing), 8 segment CRC, 9 flash error, 10 firmware CRC |
| 2 | 2 | Segment the event is about |
| 4 | 2 | Segment the ED expects next |
| 6 | 2 | Flash time of a stored segment (erase + program + read-back), ms |
| 8 | 1 | Valid image slots now, one bit per slot as in 6.3 byte 33: the slots the firmware has reached are already cleared |

After the last segment the ED compares the CRC of all segments with the one from the start, then records length and CRC in the stage (`platform_storage_fw_stage_validate`, which recomputes the CRC over the flash) and reports COMPLETE with result 1. The firmware is installed only by a reboot: the server sends `ESL_REQ_ED_REBOOT` (6.4) when it wants the change to happen; the new firmware's first join reports `ESL_EDRPT_INFO` (6.3) with its version. A COMPLETE with result 10 or 9 leaves the stage invalid; the session is over and the server starts again. There is no rollback: a firmware that boots but cannot join is recovered over the UART.

Timing on ER8130 (measured for images, E233): erase about 17 ms per 4 KB sector and program about 7 ms per KB, so a 16 KB segment is written in about 0.2 s; the re-synchronisation afterwards takes a few seconds and the report waits for an uplink slot. A segment costs roughly one round of downlink plus 10–15 s, a 90 KB firmware about 2 minutes.

Tool: `aptxcmd fwupdate <devAddr_hex> <file.bin> [pid=<hex>] [noreboot]` (same as `job add fw ...`) runs the whole sequence as one job: start, segments (each resent on a refusal or after 120 s without a report, three times at most), complete, then `ESL_REQ_ED_REBOOT` and the ED's next `ESL_EDRPT_INFO`. Without `pid=` the product ID is taken from the ED's last report.

### 6.12 AP firmware update (`ESL_REQ_AP_FW_START` / `ESL_REQ_AP_FW_DATA` / `ESL_REQ_AP_FW_FINISH` / `ESL_REQ_AP_REBOOT`)

The PC tool replaces the AP's own firmware over the ctrl channel (6.6), the way an ED is updated over the air (6.11): the new binary goes into the AP's firmware update stage (on ER8130 the `wise_file_system` ESFU partition), the AP records length and CRC in the stage, and at the next boot the AppLoader copies it to the application partition and starts it. The AP must therefore run under the AppLoader with an ESFU partition; an AP without one (EFR32 AP) answers "no storage". The CRC is CRC-16/KERMIT with seed 0xFFFF, the result codes are those of 6.11. The requests are accepted only from the ctrl channel.

`ESL_REQ_AP_FW_START` data (10 bytes):

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Firmware length, bytes; 0 closes the session |
| 4 | 2 | CRC of the whole firmware |
| 6 | 4 | Product ID the firmware is built for; must equal the AP's (`APTX_AP_PROD_ID`, reported in `ESL_APRPT_INFO`) |

The AP checks the product ID and the length (at most the stage), **stops the network** (the flash is erased and written while the AP runs from it, which the MAC timing cannot share; the EDs lose the beacons and rejoin after the reboot), invalidates the stage, erases as many sectors as the firmware needs and answers `ESL_APRPT_FW_STATUS`. The network stays stopped until the AP reboots, whatever the outcome.

`ESL_REQ_AP_FW_DATA` data: firmware offset (4, BE), then up to 194 bytes. The chunks follow in order; the ctrl ack (6.6) carries the result: success when the chunk is written, failure on a chunk that is not the next one, without a session, or on a flash error (the AP prints the reason). A chunk that lies wholly before the next offset was written already (the tool missed the ack) and is acknowledged again without writing. The tool sends the next chunk after the ack, so the AP never has more than one chunk in its receive buffer while it writes.

`ESL_REQ_AP_FW_FINISH` (no data): with every byte written, the AP records length and CRC in the stage (`platform_storage_fw_stage_validate`, which recomputes the CRC over the flash) and answers `ESL_APRPT_FW_STATUS` with result 1, or 10 when the CRC does not match (the stage stays invalid). `ESL_REQ_AP_REBOOT` (no data): the AP resets 500 ms after the ack; the AppLoader then installs a valid stage, and the old firmware simply starts again when the stage is invalid. Registration is lost with the reset (6.6): the tool registers again.

`ESL_APRPT_FW_STATUS` data (7 bytes), a reply carrying the request's sequence number:

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | The request answered (`0x1105` or `0x1107`) |
| 2 | 1 | Result, as in 6.11: 1 OK, 2 bad parameter, 3 product ID mismatch, 5 no storage, 6 no session, 7 sequence (bytes missing), 9 flash error, 10 firmware CRC |
| 3 | 4 | Firmware offset the AP expects next |

Tool: `aptxcmd apfwupdate <file.bin> [pid=<hex>] [noreboot]` runs START, every chunk (a chunk is sent again up to three times when its ack fails or does not come), FINISH and, unless `noreboot`, REBOOT, then registers again until the AP answers (60 s at most). Without `pid=` the product ID is the one in the AP's last `ESL_APRPT_INFO`. It refuses to start while ED jobs are queued or running.

### 6.13 RCP mode: downlink supplied slot by slot (`ESL_REQ_AP_DL_DEMAND` / `ESL_APRPT_DL_FETCH` / `ESL_REQ_AP_DL_DATA` / `ESL_APRPT_DL_RESULT`)

**Status: the AP side is implemented (the ER8130 AP is built in RCP mode; the EFR32 AP stays NCP) but not yet verified on the air; the tool does not support it yet.** An AP built with `APTX_AP_MODE_RCP` (6.6) does not hold the downlink of a job. It keeps the MAC and network layers and the slot schedule; the PC tool keeps the device state, the jobs and every DL frame, and hands the AP the frames of one DL slot at a time, shortly before the slot. This lets an AP with little RAM (ER8130, 64 KB) fill all 28 DL slots of a round: an NCP AP can plan only the frames it already holds, which on the ER8130 (57 frames) gives about 3 DL slots per round.

**Division of work.**

| Item | NCP AP | RCP AP | RCP tool |
|---|---|---|---|
| DL frames of a job | queued in the AP | only those of the next few slots (frame pool) | all, until the AP reports them acknowledged |
| Slot planning (4.8.1) | from the queued frames | from the tool's demand table | reports how many frames each ED still needs |
| Device table (6.8) | kept | none | kept by the tool |
| ED awake / RX latency for planning | device table | demand table, filled by the tool and updated by the AP | from the uplink metadata |
| Uplink duplicate check (4.7.2) | device table | small cache of recent senders | not needed |
| Job end, retries, device lost | AP (`ESL_APRPT_JOB_DONE`, `ESL_APRPT_ED_LOST_CONN`) | reports each slot's outcome | decides from `ESL_APRPT_DL_RESULT` |

**AP state.** The AP keeps:

- a **demand table** of at most `APTX_RCP_MAX_DEVICES` = 64 EDs (the planner's `DL_PLAN_MAX_DEVICES`): ED address, frames still needed, RX latency, last-seen time, NACK counters;
- a **frame pool** for `APTX_RCP_BUF_SLOTS` = 4 slots of `MAC_DL_MAX_TRANSACTION_NUM` = 19 frames each (76 MAC frames of up to 235 bytes, about 18 KB), built into MAC frames as they arrive;
- a **local queue** of `APTX_RCP_LOCAL_FRAMES` = 8 frames for downlink the AP originates itself (join responses, console commands such as `deviceinfo`);
- an **uplink duplicate cache** of the last `APTX_RCP_DUP_CACHE` = 32 senders (address, MAC sequence number), used for `rx_dup` in place of the device table.

**Messages.** All four are ESL commands on the ctrl channel (6.6) with target 0 or the AP's address; they are accepted only from the ctrl channel and only by an RCP AP (an NCP AP answers the requests with ctrl ack 0).

`ESL_REQ_AP_DL_DEMAND` (0x1109, tool → AP) data: count n (1), then n entries of 11 bytes, at most 21 entries per command:

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | ED address; `0xFFFFFFFF` = broadcast |
| 4 | 2 | Frames the tool still holds for this ED that the AP has not reported acknowledged (queued plus handed over); 0 removes the ED |
| 6 | 1 | RX latency of the ED (4.4.1), from its last uplink |
| 7 | 4 | Last time the ED was heard, AP time in tu as carried by the uplink metadata below; 0 = unknown |

The counts are absolute. The AP subtracts every frame it reports acknowledged, so the tool sends a demand only when its own count changes for another reason: a new job, a cancelled one, frames to send again after a slot. RX latency and last-seen are taken only when the entry is created; afterwards the AP keeps them up to date from the ED's uplink and DL ACKs. The ctrl ack is 1 when every entry was stored, 0 when the table was full for at least one new ED (entries already in the table are always updated); the tool sends the refused ones again later.

`ESL_APRPT_DL_FETCH` (0x200A, AP → tool) data (10 bytes): the AP asks for the frames of one DL slot.

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | Fetch id, 1 … 255, incremented for every fetch (wraps from 255 to 1) |
| 1 | 3 | Beacon counter of the round the slot belongs to |
| 4 | 1 | DL slot index (1 … 28) |
| 5 | 4 | ED address (the slot owner) |
| 9 | 1 | Maximum number of frames |

`ESL_REQ_AP_DL_DATA` (0x110A, tool → AP) data: one frame of a fetch.

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | Fetch id |
| 1 | 1 | Index of this frame within the fetch, from 0 |
| 2 | 1 | Number of frames the tool sends for this fetch (at most the maximum); 0 = the tool has nothing for this ED (no ESL command follows) |
| 3 | 4 | MAC sequence number to use; 0 = the AP assigns one. Non-zero only for a frame that `ESL_APRPT_DL_RESULT` reported unconfirmed, sent again with the number reported |
| 7 | 12 … 210 | The ESL command for the ED (6.1), at most `NWK_PKT_MAX_PAYLOAD_LEN` bytes |

The frames of a fetch come in index order. The ctrl ack is 1 when the frame is stored, and also for an index already stored (the tool missed the ack; the frame is not stored twice). It is 0 for an unknown or expired fetch id, an index beyond the next one, a command too long for one packet, or a full pool. A count of 0 also tells the AP that the tool holds nothing more for this ED than the frames it has already handed over: the AP lowers its demand to those.

`ESL_APRPT_DL_RESULT` (0x200B, AP → tool) data (14 bytes), sent at the end of every DL slot:

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | Fetch id of the slot; 0 = the slot had no fetch (step 2) |
| 1 | 4 | ED address |
| 5 | 1 | Frames of this fetch the AP received |
| 6 | 1 | Frames the ED acknowledged in this slot, in the order the tool supplied them (a broadcast counts frames sent) |
| 7 | 1 | End of the slot: 0 count (transaction limit reached), 1 time (200 ms budget), 2 abort (the last frame was still waiting for its ACK), 3 NACK limit (more than 4 NACKs), 4 device lost, 5 empty (no frame to send), 6 error |
| 8 | 1 | 1 = this was the ED's last DL slot of the round |
| 9 | 1 | Frames still in the AP for this ED after the slot; when byte 8 is 1 they are dropped and the tool must supply them again |
| 10 | 4 | MAC sequence number of the first of those frames if it was sent at least once without an ACK (the ED may have received it), else 0 |

**Round sequence.**

```
 slot     | 30 (UL) | 31 (NA)        | BCN | DL 1     | DL 2     | ... | DL k     |
 AP       |         | plan from the  |     | send     | send     |     | send     |
          |         | demand table   |     |          |          |     |          |
 AP->tool |         | FETCH 1 .. 4   |     |  RESULT 1, FETCH 5 |   ...   RESULT k
 tool->AP |         |   DATA 1, DATA 2, DATA 3, DATA 4  | DATA 5 ... |
```

1. In slot 31 the AP plans the next round (4.8.1) from the demand table and the local queue: frames needed = the tool's count plus the local frames, divided by the frames a slot carries (below), gives the slots it asks for; last-seen decides whether the ED is awake (4.9).
2. Right after planning it sends `ESL_APRPT_DL_FETCH` for the first `APTX_RCP_BUF_SLOTS` DL slots. The maximum of a fetch is the frames a slot carries plus one, less the ED's frames already in the pool or asked for that its earlier slots of the round will not carry, limited to the frames the ED still needs beyond those already in the pool or asked for, and to the pool entries not yet reserved; those entries stay reserved for the fetch until its frames arrive or its slot ends. A slot whose maximum would be 0 gets no fetch: it sends the frames the ED already has.
3. The tool answers each fetch with `ESL_REQ_AP_DL_DATA` frames. Slot 1 starts about 500 ms after the first fetch.
4. Each DL slot sends the AP's local frames for the owner first, then the owner's frames from the pool, through the transactions of 4.8.1. The frames of one ED form one queue across its consecutive slots: frames a slot did not send, including a NACKed one, go first in the ED's next slot, with the same MAC sequence number.
5. At the end of each DL slot the AP sends `ESL_APRPT_DL_RESULT`, then the fetch for the DL slot `APTX_RCP_BUF_SLOTS` positions later, if the round has one. The tool thus has about 0.75 s (3 slots) to supply a slot.
6. After the ED's last DL slot of the round its remaining frames are dropped; nothing is kept from one round to the next. In slot 31 the pool therefore holds no tool frames, and the demand counts are exactly the frames still to send.

**Frames a slot carries.** The transaction limit of 4.8.1 (19, fewer with RX latency or CSMA) counts air time and RX latency only; a 200 ms slot on the ER8130 carries 10 to 13 frames. The AP therefore learns the figure: an average (weight 1/8) of the transactions completed in slots that ended on time, abort or the transaction limit, and in slots that ran out of frames after more transactions than the average. It never exceeds the limit. The one frame of headroom in each fetch lets the average rise again when the link improves. With the limit instead (the first version), the AP returned about a quarter of the frames it fetched at the ED's last slot of the round.

**Late data.** Frames that arrive after their slot has started are still used while the slot has time; after the slot ends the fetch expires (ctrl ack 0). A slot without frames ends at once with reason 5. A lost or corrupted `ESL_REQ_AP_DL_DATA` (no ctrl ack) is sent again by the tool. The AP refuses the later frames of that fetch (ctrl ack 0) until the missing index arrives, so the tool resends from the first frame without an ack.

**Resending an unconfirmed frame.** In an NCP AP a frame whose ACK was missed stays at the head of the queue and is sent again with the same MAC sequence number, so the ED recognises the repeat (`aptx_mac_slave_rx_dup`). An RCP AP drops such a frame at the end of the ED's slots of the round. The tool must then supply that frame first, with the sequence number from `ESL_APRPT_DL_RESULT`; the AP uses it instead of a new number, and an ED that had received the frame acknowledges it again without handing it up a second time.

**Device lost.** The NACK counters of 4.8.1 run per ED in the demand table. When they declare the ED lost, the AP drops its frames and its demand entry and reports reason 4; it does not send `ESL_APRPT_ED_LOST_CONN`. The tool decides whether to send a demand again later or to give up the job.

**Uplink.** The AP relays ED messages as in 6.6. An RCP AP appends 11 bytes of metadata instead of 6: channel (1), RSSI (1), frequency (4), AP time in tu when the frame was received (4), RX latency of the frame (1). The tool keeps the last two per ED for its demand entries. For an ED in the demand table the AP also updates RX latency and last-seen itself. The AP acknowledges a repeated uplink (same sender and MAC sequence number as one in its duplicate cache) but does not relay it.

**Join.** The AP accepts every join request, answers with NID 0 (an ED does not use the NID) through its local queue and sends `ESL_APRPT_ED_CONNECTED` as in 6.6. There is no table to fill up.

**Not available in RCP.** The device table read (6.8), the data stream (6.5), ESL commands for an ED sent directly as in NCP (only `ESL_REQ_AP_DL_DATA` carries downlink; a direct one is answered with ctrl ack 0), `ESL_APRPT_JOB_DONE` and `ESL_APRPT_ED_LOST_CONN`. The idle level (4.9) works as in NCP; auto idle counts the demand table as the DL queue.

**Registration and restart.** Registering or releasing the channel (6.6) clears the demand table, the pool and every open fetch; so does an AP reset. The tool registers, reads the mode from `ESL_APRPT_INFO` and sends its demand again.

**Link load.** A full slot is 19 frames of up to 235 bytes, about 4.5 kB; one slot every 250 ms is about 18 kB/s, under half of what 460800 baud carries (about 46 kB/s). The four fetches after planning ask for about 18 kB at once, which takes about 0.4 s. The AP's receive buffer is smaller than one slot, so the AP has to move frames into the pool as they arrive.

---

## 7. Configuration and platform

### 7.1 Persistent configuration

Each node keeps a 512-byte configuration block in flash (`system_config.c`, `CONFIG_DATA_LEN`). A block with a wrong ID, version or CRC is replaced by defaults.

| Offset | Size | Field | ED | AP | Default |
|---|---|---|---|---|---|
| 0 | 4 | ID `'ACFG'` (`0x41434647`) | x | x | |
| 4 | 4 | Version (`CONFIG_DATA_VERSION`) | x | x | 1 |
| 8 | 1 | Channel index, 0 … 39 | x | x | 0 |
| 9 | 1 | CSMA mode, 0 = off, 1 = on | x | x | 0 |
| 10 | 2 | TX power, deci-dBm, signed | x | x | 20 (2 dBm) |
| 12 | 1 | AP running mode: 0 Apteryx, 1 transceiver | | x | 0 |
| 13 | 1 | AP auto idle (4.9): bits 7–4 idle level 0 … 3, bits 3–0 minutes 0 … 15 (× 60 s); level 0 or minutes 0 = off | | x | 0 (off) |
| … | | reserved, 0 | | | |
| 510 | 2 | CRC-16 over bytes 0 … 509 | x | x | |

Offsets are those of the packed `ST_SYSTEM_CONFIG_T` structure as laid out by the compiler; the comments in the header give the field order.

The ED address is not configurable: on the ER8130 it is the low 4 bytes of the 48-bit address derived from the flash UID (`wise_get_device_addr`); on the EFR32 it comes from the platform port.

### 7.2 ED CLI (ER8130 development build)

| Command | Function |
|---|---|
| `info` | Print address, channel/frequency, CSMA, TX power. |
| `net_start [mode]` | Start the Apteryx network (search for the AP). The network is off after boot; there is no stop, use `reset`. Mode 0 (default) is the normal ED: the console receiver is turned off, the CLI stops and the node sleeps between its MAC windows. Mode 1 is the debug ED: no sleep, the CLI keeps working. |
| `reset` | Soft reset. |
| `channel [n]`, `channel list` | Show or set the channel; list the channel plan. |
| `csma [0|1]`, `txpwr [deci-dBm]` | Show or set; `save` writes the configuration to flash. |
| `addr` | Show the device address. |
| `recv on|off`, `send [count] [interval] [sleep]` | Raw RF receive and transmit test (PHR framing, no MAC). |
| `tx`, `trans` | MAC frame and transaction tests. |
| `per tx|rx|stop` | Packet error rate test against another node; optional payload length 4 … 254 on both sides to sweep PER against frame length (payload = 32-bit frame sequence + PRBS9, checked byte by byte). The report also counts frames the radio rejected. |
| `sleep` | Sleep test. |
| `r32 <addr> [count]`, `w32 <addr> <value>` | Read up to 64 consecutive 32-bit words / write one word at a hex address (debug; no address check). |
| `img list|show <idx>|erase <idx>|all|gen <idx> [0-5]|gen all` | Stored images (6.9 ED storage), present with the EPD commands: list the slots with header fields and a CRC check, display one, erase one or all, or store a locally drawn pattern (`gen all` fills slots 0-3 with test, black, white and stripes) so the store and `img show` can be exercised without an AP. |
| `epd init|info|pattern [0-5]|loop <n>` | EPD panel test through `middleware/wise_epd`, present only when the board header names a panel (`EPD_PANEL` defined and not `WISE_EPD_PANEL_NONE`; a product board header with a panel does): select driver and wiring, show panel properties, draw a test or solid pattern, alternate pattern/white n times. |

After boot the ED counts down 3 s and, with no key pressed, starts the normal ED by itself; a key keeps it in config mode, where it holds a sleep lock so the UART stays available for the CLI. `net_start 0` releases it; from then on only the MAC's own locks (open receive windows, pending transactions) keep the node awake, and the protocol's dispatch tasks idle themselves whenever their queues are empty so the WISE power manager can sleep until the next scheduled wake-up. `net_start 1` keeps the lock for debugging.

### 7.3 Platform interface

The protocol expects the following services from the platform port (all in `platform_intf/*.h`):

| Area | Interface | Required behaviour |
|---|---|---|
| RF | `platform_rf_init/deinit`, `platform_rf_start_rx/stop_rx`, `platform_rf_tx_frame`, `platform_rf_set_rx_callback`, `platform_rf_get_frequence`, `platform_rf_set/get_txpwr`, `platform_rf_get_last_rssi` | PHY per chapter 3; PHR handling; blocking TX; RX callback may run in interrupt context. |
| OS | `platform_get_tu`, `platform_time_diff`, `platform_schlr_add_single/periodical/remove`, `platform_task_create/set_active/set_idle/remove`, critical sections, `platform_pm_sleep_lock/unlock` | 100 µs time base; one-shot and periodic timers; cooperative tasks; sleep lock counting. |
| System | `platform_get_device_addr`, `platform_get_battry_voltage`, `platform_soft_reset`, `platform_calc_crc16`, `platform_srand/rand`, `platform_get_clk_counter` | |
| Storage | `platform_storage_init`, `platform_storage_load_config`, `platform_storage_update_config` | 512-byte configuration block. |
| Storage (ED) | `platform_storage_image_area/erase/write/read`, `platform_storage_fw_stage_invalidate/validate` | Image slots (6.9) and firmware update stage (6.11); APTX_ERR on a platform without them. |
| Console | `platform_intf_console` | CLI I/O. |

Timing constants that the platform may declare in `platform_rf_param.h`:

| Constant | ER8130 ED | EFR32 | Meaning |
|---|---|---|---|
| `PLATFORM_RF_RX_PREOPEN_TIME` | 1 ms | undefined (0) | RX-ready latency of the radio after a TX or an RX start. Added to every ACK timeout and to the lead time of every scheduled RX window. The ER8130 value comes from a bench measurement: the ED catches an ACK sent 0.4 ms after its data frame and misses one sent 0.3 ms after it. |
| `PLATFORM_RF_RX_DRIFT_MARGIN` | 9 ms | undefined (0) | Extra lead time for RX windows scheduled from a beacon timestamp (next beacon, own DL slot), covering sleep-clock drift and scheduler jitter. Not yet measured; 9 ms keeps the ED's total lead time at the 10 ms it was tuned with. |
| `PLATFORM_RF_RX_DRIFT_PER_ROUND` | 3 ms | undefined (3) | Additional beacon lead per round slept through without a beacon. A sniffer capture put the EFR32 AP's beacon period at 7.998 s (about −250 ppm, 1.8 ms per round); 3 ms covers that plus the ED's own clock error. |
| `RF_RX_ON_LATENCY` | 1 (4 ms) | 1 (ED), 0 (AP, sniffer) | Value advertised in the RF_ATTR field (4.4.1). The ER8130's measured turnaround of 0.4 ms would allow 0, but the AP's own ACK path can then reply sooner than 0.4 ms, so the ED keeps 1 until the field's unit is refined. |

---

## 8. Constants summary

| Constant | Value | Meaning |
|---|---|---|
| `MAC_BEACON_INTERVAL` | 8000 ms | Round length |
| `MAC_SLOT_INTERVAL` | 250 ms | Slot length |
| `MAC_SLOT_NUM_PER_ROUND` | 32 | Slots per round |
| `MAC_DATA_SLOT_NUM_PER_ROUND` | 30 | Usable slots (1 … 30) |
| `MAC_MAX_DL_SLOT_PER_ROUND` | 28 | Maximum DL slots |
| `MAC_SLOT_BCN_NUMBER` | 4 | Sub-beacons per beacon slot |
| `MAC_SUB_BEACON_INTERVAL` | 50 ms | Sub-beacon spacing |
| `MAC_BCN_WINDOW` | 100 ms | ED beacon listen window (plus pre-open) |
| `MAC_RX_PRE_OPEN_MS` | 5 ms + `PLATFORM_RF_RX_PREOPEN_TIME` + `PLATFORM_RF_RX_DRIFT_MARGIN` (15 ms on the ER8130) | ED wakes this early for the next beacon |
| `MAC_RX_DRIFT_PER_ROUND_MS` | `PLATFORM_RF_RX_DRIFT_PER_ROUND`, default 3 ms | Added to the lead for every further round slept through without a beacon |
| `MAC_SEARCH_WINDOW` | 260 ms | ED search listen window |
| `MAC_SEARCH_MASTER_INTERVAL` / `_RETRY` | 10 s (+0 … 1 s) / 5 | Fast search repetition |
| `MAC_SEARCH_IDLE_INTERVAL_SEC` | 300 s (+0 … 10 s), overridable | Sleep between search bursts once a burst found no AP |
| `MAC_SLAVE_LOST_CONN_THRESHOLD` | 3 | Missed beacons before re-search |
| `MAC_SLAVE_IDLE_ROUND` | 5 | Idle rounds before round skip takes effect |
| `MAC_CSMA_TIME` | 5000 µs | CCA listen time |
| `MAC_SLOT_TRANS_START_OFFSET` | 4 ms | First transaction after slot start |
| `MAC_SLOT_TRANSACTION_UNIT` / `MAC_SLOT_CSMA_TRANSACTION_UNIT` | 12 ms / 30 ms | Transaction grid |
| `MAC_SLOT_TRANSACTION_TIMEOUT` / `MAC_SLOT_CSMA_TRANSACTION_TIMEOUT` | 20 ms / 15 ms | ACK timeout (plus `PLATFORM_RF_RX_PREOPEN_TIME`: 21 / 16 ms on the ER8130) |
| `MAC_UL_TRANSACTION_NUM` / `MAC_UL_CSMA_TRANSACTION_NUM` | 11 / 8 | UL positions per slot (the ED uses the CSMA grid) |
| `APTERYX_MAC_SLAVE_UL_RETRY_MAX` | 3 | UL attempts per frame |
| `MAC_DL_MAX_TRANSACTION_NUM` / `MAC_DL_MAX_CSMA_TRANSACTION_NUM` | 19 / 12 | DL transactions per slot |
| `MAC_DL_MAX_TRANSACTION_TIME` | 200 ms | DL transmit budget per slot |
| `MAC_DL_MAX_RX_TIME` | 220 ms | ED receive window in its DL slot |
| `MAC_DL_PRE_OPEN_RX_TIME` | 4 ms + `PLATFORM_RF_RX_PREOPEN_TIME` + `PLATFORM_RF_RX_DRIFT_MARGIN` (14 ms on the ER8130) | ED opens RX this early for DL |
| `APTERYX_MAX_PAYLOAD_LEN` | 240 | Max MAC frame |
| `MAC_FRAME_HDR_LEN` | 13 | MAC header |
| `DATA_FRAME_HDR_LEN` / `DATA_FRAME_MAX_LEN` | 4 / 223 | Data header / data payload |
| `ACK_FRAME_LEN` | 17 | ACK frame |
| `NWK_PKT_HEADER_LEN` / `NWK_PKT_MAX_LEN` / `NWK_PKT_MAX_PAYLOAD_LEN` | 8 / 218 / 210 | Network packet |
| `ESL_CMD_HEADER_LEN` / `ESL_CMD_MAX_DATA_LEN` | 12 / 198 | ESL command |
| `NWK_CONNECT_TIMEOUT` / `NWK_RECONNECT_TIME` / `NWK_CONNECT_RETRY` | 30 s / 10 s / 3 | Join |
| `MAX_SLAVE_COUNT` | 1500 | AP device table size (5 bytes per entry, adjustable to the AP's RAM); the protocol ceiling is 65 536 from the 16-bit NID |
| `NWK_MAX_DL_STREAM_NUM` | 28 | Concurrent AP segmented streams |
| `APTX_RCP_BUF_SLOTS` | 4 | RCP AP: DL slots fetched ahead, frame pool size in slots (6.13) |
| `APTX_RCP_MAX_DEVICES` | 64 | RCP AP: demand table entries (= the planner's `DL_PLAN_MAX_DEVICES`) |
| `APTX_RCP_LOCAL_FRAMES` | 8 | RCP AP: queue for the AP's own downlink (join responses, console commands) |
| `APTX_RCP_DUP_CACHE` | 32 | RCP AP: senders kept for the uplink duplicate check |
| `APTERYX_MAC_RX_MAX_FRAME` | 12 (ED) / 8 (AP) | MAC receive queue depth |
| `APTERYX_MAC_MAX_DELAY_ACK_REQ` | 4 (ED) / 8 (AP) | Pending delayed ACKs |

Frame sizes on the air (MAC frame only; add 12 bytes of preamble, sync, PHR and CRC):

| Frame | MAC bytes |
|---|---|
| Time indicator | 14 |
| ACK | 17 |
| Beacon, N DL slots | 22 + 4 N (max 134) |
| Join request / response | 25 |
| Data frame with k bytes of NWK payload | 25 + k (max 235 for a 210-byte NWK payload) |

### 8.1 Worked example: beacon with two DL slots

AP address `0x1122AABB`, round counter 0x000123, sub-beacon 1, round skip 0, DL slots for `0xA0000001` and broadcast:

```
 PHR      : 78 1E                         ; 30 bytes, bit-reversed 0x1E = 0x78
 MAC hdr  : 00                            ; type 0 beacon, RX latency 0
            FF FF FF FF                   ; dst broadcast
            11 22 AA BB                   ; src AP
            00 00 10 2C                   ; seq 4140
 Beacon   : 00 01 23                      ; counter
            01                            ; beacon index 1
            02                            ; RS 0, DL slot num 2
            00 00 00 00                   ; UTC (reserved)
            A0 00 00 01                   ; slot 1 owner
            FF FF FF FF                   ; slot 2 broadcast
 CRC      : xx xx
```

---

## 9. Changes from the Kiwi Apteryx Protocol V0.0.2

| Topic | Kiwi V0.0.2 | This specification (implementation) |
|---|---|---|
| PHY | Not specified | Chapter 3: GFSK 500 kbps, 915.5 – 923.3 MHz, 40 channels, 2-byte PHR, CRC-16 CCITT seed 0x1D0F. |
| Frame prefix | PREAMBLE 2 + SYNCWORD 2 (or 4) + Length 1 inside the MAC frame | Preamble 4 + sync 4 + PHR 2 handled by the PHY; the MAC frame has no length byte. |
| MAC header | 14 bytes (Length, Type, Dst, Src, Seq) | 13 bytes (Type, Dst, Src, Seq). |
| MIC | 4 bytes (2 in one figure) | None. |
| Payload length field | 1 byte "valid data length" | Removed; length comes from the PHY. |
| Frame type byte | `b[2:0]` type, `b[5:3]` RX switch latency | Same; latency semantics defined in 4.4.1. |
| Beacon | Counter 3, index 1, slot info 1, UTC 4, map ≤ 120, reserved, "beacon data" 97 bytes | Counter 3, info 1, slot info 1, UTC 4 (reserved, 0), map 4 × N (N ≤ 28). No trailing beacon data. |
| Beacons per slot | "3 (or 4)" | 4. |
| Time indicator | 15 bytes incl. MIC | 14 bytes. |
| ACK | 8-byte ACK field | 4-byte ACK number (sequence number of the acknowledged frame). |
| Data header | Flag + data group (2 bytes shown, 4 stated) | 4 bytes: flag, group info, 2 reserved. |
| Group ACK | Recommended for slow radios | Defined, not enabled (4.7.3). |
| DL slot | 9 … 19 transactions, 20 ms interval | ≤ 19 transactions (12 CSMA) in a 200 ms budget, 12 ms / 30 ms grid. |
| UL slot | Random delay ≥ 10 ms, LBT 5 ms, retry until end of slot | Random slot and random 30 ms position, 3 attempts, no LBT (chapter 10, A2). |
| Round skip | Same values | Same; ED applies after 5 idle rounds; AP switches only on a common key beacon. |
| Network frame | Length 1 + Seq 4 + 234 payload, command 1 + 233 | 8-byte typed header + ≤ 210 payload. |
| Join request / response fields | TBD | Defined (5.2, 5.3): request number, accept flag, 2-byte NID. |
| Device status / report (0x05 / 0x06) | Defined | Not implemented; replaced in practice by the ESL device report (6.3). |
| Segmented data | Packet ID 1, total 1, current 1, 230 payload | Trans ID 1, total 2, current 2, 210 payload. |
| Network packet MTU | TBD | 218 bytes (210 payload). |
| ESL command header | Target 4, command 2, length 3, reserved 3 | Target 4, command 2, length 3, sequence 3. |
| ESL command set | Not listed | Chapter 6.2. |
| Server / GW / image / OTA chapters (5.2 – 5.9) | Headings only | Out of scope of this document; not implemented. |
| ED network states | Power on, search, join, ready, sleep | Mapped to MAC and NWK states in 5.8. |

---

## 10. Known limitations and open items

These are properties of the reference implementation at commit `191b79a3`, listed so that the specification is not read as a promise the code does not keep. Identifiers A1 … A10 follow the project work log.

| Id | Area | Item |
|---|---|---|
| A1 | ESL ED | (closed) `esl_etoa_alive` over-read its buffer; the function and the alive command were removed (6.4). |
| A2 | MAC ED | Uplink is sent without CCA although the slot timing assumes the CSMA grid (4.8.3). Decide whether EDs shall use LBT. (The grid overrunning the slot was fixed: 8 positions, retries bounded by the slot.) |
| A3 | NWK ED | After 3 failed join retries the ED stays in CONNECTING forever; after a lost-sync / re-sync the ED does not re-join (join is only triggered from NWK state NONE). `APTX_EVT_NWK_LOST_CONN` is never posted. |
| A4 | Event queue | `aptx_event_post` writes the queue slot outside the critical section; two posters can overwrite each other. |
| A7 | AP DL manager | Stream requests reuse the single-request frame pointer through a union; no NULL checks in abort / remove. |
| A8 | ESL ED | Segment reception is only logged; no reassembly buffer in use. ED image/display handling is absent. |
| A9 | ED power | `net_start 0` lets the node sleep between MAC windows (sleep lock released, console receiver off, dispatch tasks idle when empty); the sleep current and the beacon timing after a sleep are not yet measured on the ER8130. |
| A10 | ESL AP | `esl_process_command` on the AP returns `void` but is registered as an `int`-returning NWK callback. |
| — | RCP mode | AP side implemented (6.13; the ER8130 AP), not yet verified on the air; tool support pending. |
| — | Group ACK | Defined but disabled (4.7.3). |
| — | UTC | Beacon UTC field always 0. |
| — | Security | No MIC, no encryption, no join authentication. |
| — | Ping | NWK 0x05 / 0x06 not implemented. |
| — | Server link | AP → server commands are stubs (6.6). |
| — | Over-the-air verification | Beacon, join and data frames have been verified by build and by PER tests of the PHY; a full AP ↔ ED join and data exchange on the air with this frame format is still to be run (see the project work log). |

---

## 11. Revision history

| Version | Date | Author | Change |
|---|---|---|---|
| 1.0 draft | 2026-10-09 | ESMT (generated from the Kiwi V0.0.2 draft and the `protocol/apteryx` sources) | First ESMT edition. Rewritten against the implementation; PHY chapter, frame offsets, NWK header fields, ESL command set and constants added; Kiwi TBDs resolved or marked not implemented. |
| 0.0.2 | 2020-11-26 | taifatech / Kiwi Technology | Original "Kiwi Apteryx Protocol, Network Management for IoT Products". |
