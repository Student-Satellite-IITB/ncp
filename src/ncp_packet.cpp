#include "ncp_packet.hpp"
#include "ncp_crc.hpp"

namespace ncp {

namespace {

static inline void WRITE_U16_LE(uint8_t* dst, uint16_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

static inline uint16_t READ_U16_LE(const uint8_t* src) {
    return static_cast<uint16_t>(src[0]) | (static_cast<uint16_t>(src[1]) << 8);
}

} // namespace

Status NcpEncode(const NcpHeader& hdr, ByteBufConst payload, ByteBuf outBuf, size_t& outLen) {
    outLen = 0;

    // Basic argument checks
    if (!outBuf.DATA || outBuf.SIZE == 0) return Status::BAD_ARG;
    if (payload.SIZE > 0 && payload.DATA == nullptr) return Status::BAD_ARG;

    // Version check (v1 only)
    if (hdr.VERSION != NCP_VERSION) return Status::VERSION_UNSUP;

    // Node ID basic validity (0x00 invalid)
    if (hdr.SRC_NODE == NCP_NODE_INVALID || hdr.DST_NODE == NCP_NODE_INVALID) return Status::BAD_ARG;

    const bool isFragment = NCP_HAS_FLAG(hdr.FLAGS, NcpFlag::IS_FRAGMENT);
    if (isFragment) {
        if (hdr.total_to_send < 2 || hdr.curr_index == 0 ||
            hdr.curr_index > hdr.total_to_send) return Status::BAD_ARG;
    } else if (hdr.curr_index != 1 || hdr.total_to_send != 1) {
        return Status::BAD_ARG;
    }

    // Payload length must match
    if (payload.SIZE > 0xFFFFu) return Status::TOO_LARGE;
    const uint16_t payloadLen = static_cast<uint16_t>(payload.SIZE);
    if (hdr.PAYLOAD_LEN != payloadLen) return Status::BAD_ARG;

    const size_t needed = NCP_ENCODED_BYTES(payloadLen);
    if (outBuf.SIZE < needed) return Status::TOO_LARGE;

    uint8_t* p = outBuf.DATA;

    // Wire header (exact order defined in ncp_packet.hpp comment)
    p[0] = hdr.VERSION;
    p[1] = hdr.FLAGS;
    p[2] = hdr.SRC_NODE;
    p[3] = hdr.DST_NODE;

    WRITE_U16_LE(&p[4], hdr.SRC_PORT);
    WRITE_U16_LE(&p[6], hdr.DST_PORT);

    p[8] = hdr.SEQ;
    WRITE_U16_LE(&p[9], hdr.PAYLOAD_LEN);
    p[11] = hdr.curr_index;
    p[12] = hdr.total_to_send;

    // Payload
    if (payloadLen > 0) {
        for (uint16_t i = 0; i < payloadLen; ++i) {
            p[NCP_HEADER_WIRE_BYTES + i] = payload.DATA[i];
        }
    }

    // CRC16 over header bytes + payload bytes
    const uint16_t crc = NcpCrc16(p, NCP_HEADER_WIRE_BYTES + payloadLen, NCP_CRC16_INIT);
    WRITE_U16_LE(&p[NCP_HEADER_WIRE_BYTES + payloadLen], crc);

    outLen = needed;
    return Status::OK;
}

Status NcpDecode(ByteBufConst encoded, NcpDecoded& outPkt) {
    outPkt = NcpDecoded{};

    if (!encoded.DATA) return Status::BAD_ARG;

    const size_t minBytes = NCP_HEADER_WIRE_BYTES + NCP_CRC_WIRE_BYTES;
    if (encoded.SIZE < minBytes) return Status::TOO_SMALL;

    const uint8_t* p = encoded.DATA;

    NcpHeader hdr{};
    hdr.VERSION  = p[0];
    hdr.FLAGS    = p[1];
    hdr.SRC_NODE = p[2];
    hdr.DST_NODE = p[3];

    hdr.SRC_PORT = READ_U16_LE(&p[4]);
    hdr.DST_PORT = READ_U16_LE(&p[6]);

    hdr.SEQ = p[8];
    hdr.PAYLOAD_LEN = READ_U16_LE(&p[9]);
    hdr.curr_index = p[11];
    hdr.total_to_send = p[12];

    // Version supported?
    if (hdr.VERSION != NCP_VERSION) return Status::VERSION_UNSUP;

    // Basic node sanity
    if (hdr.SRC_NODE == NCP_NODE_INVALID || hdr.DST_NODE == NCP_NODE_INVALID) return Status::PARSE_FAIL;

    const bool isFragment = NCP_HAS_FLAG(hdr.FLAGS, NcpFlag::IS_FRAGMENT);
    if (isFragment) {
        if (hdr.total_to_send < 2 || hdr.curr_index == 0 ||
            hdr.curr_index > hdr.total_to_send) return Status::PARSE_FAIL;
    } else if (hdr.curr_index != 1 || hdr.total_to_send != 1) {
        return Status::PARSE_FAIL;
    }

    const size_t expected = NCP_ENCODED_BYTES(hdr.PAYLOAD_LEN);
    if (encoded.SIZE < expected) return Status::TOO_SMALL;
    // CAN-FD maps a requested byte length to one of its legal wire lengths.
    // STM32's 32-byte adapter pads short final fragments with zeros. Accept
    // that zero padding while keeping the CRC over the exact NCP packet bytes.
    if (encoded.SIZE > expected) {
        if (encoded.SIZE > 64) return Status::PARSE_FAIL;
        for (size_t i = expected; i < encoded.SIZE; ++i) {
            if (p[i] != 0) return Status::PARSE_FAIL;
        }
    }

    // CRC check
    const uint16_t rxCrc = READ_U16_LE(&p[NCP_HEADER_WIRE_BYTES + hdr.PAYLOAD_LEN]);
    const uint16_t calc  = NcpCrc16(p, NCP_HEADER_WIRE_BYTES + hdr.PAYLOAD_LEN, NCP_CRC16_INIT);
    if (rxCrc != calc) return Status::CRC_FAIL;

    outPkt.hdr = hdr;
    outPkt.payload.DATA = &p[NCP_HEADER_WIRE_BYTES];
    outPkt.payload.SIZE = hdr.PAYLOAD_LEN;
    return Status::OK;
}

} // namespace ncp
