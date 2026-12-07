// include/ncp_packet.hpp
#pragma once
#include <cstdint>
#include <cstddef>

#include "ncp_types.hpp"
#include "ncp_status.hpp"

namespace ncp {

// ==============================
// On-wire constants (ALL CAPS)
// ==============================

// Version 2 adds fragment index/count fields to the on-wire header.
static constexpr uint8_t NCP_VERSION = 2;

static constexpr size_t NCP_HEADER_WIRE_BYTES =
    1 + // VERSION
    1 + // FLAGS
    1 + // SRC_NODE
    1 + // DST_NODE
    2 + // SRC_PORT
    2 + // DST_PORT
    1 + // SEQ
    2 + // PAYLOAD_LEN
    1 + // CURR_INDEX (1-based fragment index; 1 for unfragmented packets)
    1;  // TOTAL_INDEX (fragment count; 1 for unfragmented packets)
static constexpr size_t NCP_CRC_WIRE_BYTES = 2; // CRC16
static constexpr uint16_t NCP_FRAGMENT_PAYLOAD_BYTES = 16;

// Total bytes required for an encoded packet with payloadLen bytes.
static inline size_t NCP_ENCODED_BYTES(uint16_t payloadLen) {
    return NCP_HEADER_WIRE_BYTES + static_cast<size_t>(payloadLen) + NCP_CRC_WIRE_BYTES;
}

// ================port bewt==============
// Flags (explicit enum)
// ==============================
//
// ACK_REQUESTED: sender requests a receipt ACK (transport receipt, not application execution)
// IS_ACK:        this packet is an ACK (no application delivery)
// IS_FRAGMENT:   packet is one fragment of a larger application payload
//
enum class NcpFlag : uint8_t {
    ACK_REQUESTED = 1u << 0,
    IS_ACK        = 1u << 1,
    IS_FRAGMENT   = 1u << 2,
};

static inline uint8_t NCP_FLAG(NcpFlag f) { return static_cast<uint8_t>(f); }

static inline bool NCP_HAS_FLAG(uint8_t FLAGS, NcpFlag f) {
    return (FLAGS & NCP_FLAG(f)) != 0;
}

// ==============================
// Header (host representation)
// ==============================
//
// Naming style: fields are ALL CAPS to match on-wire/spec terminology.
// Multi-byte fields are encoded little-endian on wire.
//
struct NcpHeader {
    uint8_t  VERSION     = NCP_VERSION;
    uint8_t  FLAGS       = 0;

    NodeId   SRC_NODE    = NCP_NODE_INVALID;
    NodeId   DST_NODE    = NCP_NODE_INVALID;

    PortId   SRC_PORT    = 0;
    PortId   DST_PORT    = 0;

    Seq      SEQ         = 0;
    uint16_t PAYLOAD_LEN = 0;
    uint8_t curr_index = 1;
    uint8_t total_to_send = 1;
};

// ==============================
// Decoded non-owning view
// ==============================
//
// This does NOT own payload memory. `payload` aliases the input buffer passed to decode.
// Payload is valid only while the encoded buffer remains valid.
//
struct NcpDecoded {
    NcpHeader hdr{};
    ByteBufConst payload{};
};

// ==============================
// Encode / Decode API
// ==============================
//
// Wire format (little-endian for multi-byte fields):
//
// [VERSION u8]
// [FLAGS u8]
// [SRC_NODE u8]
// [DST_NODE u8]
// [SRC_PORT u16]
// [DST_PORT u16]
// [SEQ u8]
// [PAYLOAD_LEN u16]
// [CURR_INDEX u8] (1-based; 1 for an unfragmented packet)
// [TOTAL_INDEX u8] (total fragment count; 1 for an unfragmented packet)
// [PAYLOAD bytes...]
// [CRC16 u16]  (covers header exactly as on wire + payload)
//

// Encode into outBuf (provided by caller). outLen returns bytes written.
Status NcpEncode(const NcpHeader& hdr, ByteBufConst payload, ByteBuf outBuf, size_t& outLen);

// Decode from encoded bytes into outPkt (payload aliases input).
Status NcpDecode(ByteBufConst encoded, NcpDecoded& outPkt);

} // namespace ncp
