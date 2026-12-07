#pragma once

// A tiny in-memory duplex link for examples that do not depend on a platform.
// Replace this with a hardware adapter while keeping the NcpLink API the same.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "ncp_link.hpp"

namespace demo {

struct Pipe {
    bool HAS_DATA = false;
    uint16_t LEN = 0;
    uint8_t DATA[512]{};
};

struct LinkEnd {
    ncp::NcpLinkInfo INFO{};
    Pipe* INCOMING = nullptr;
    Pipe* OUTGOING = nullptr;
};

inline ncp::NcpLinkInfo GetInfo(void* ctx) {
    return static_cast<LinkEnd*>(ctx)->INFO;
}

inline ncp::Status TryRead(void* ctx, ncp::NcpRxFrame& out) {
    auto* end = static_cast<LinkEnd*>(ctx);
    if (!end->INCOMING->HAS_DATA) return ncp::Status::NO_DATA;
    if (out.CAPACITY < end->INCOMING->LEN) return ncp::Status::TOO_LARGE;
    std::memcpy(out.DATA, end->INCOMING->DATA, end->INCOMING->LEN);
    out.LEN = end->INCOMING->LEN;
    end->INCOMING->HAS_DATA = false;
    end->INCOMING->LEN = 0;
    return ncp::Status::OK;
}

inline ncp::Status TryWrite(void* ctx, const uint8_t* data, uint16_t len) {
    auto* end = static_cast<LinkEnd*>(ctx);
    if (len > sizeof(end->OUTGOING->DATA)) return ncp::Status::TOO_LARGE;
    if (end->OUTGOING->HAS_DATA) return ncp::Status::BUSY;
    std::memcpy(end->OUTGOING->DATA, data, len);
    end->OUTGOING->LEN = len;
    end->OUTGOING->HAS_DATA = true;
    return ncp::Status::OK;
}

inline ncp::NcpLink MakeLink(LinkEnd& end, ncp::InterfaceId id,
                             Pipe& incoming, Pipe& outgoing) {
    end.INFO.LINK_ID = id;
    end.INFO.MTU_BYTES = sizeof(end.OUTGOING->DATA);
    end.INFO.FRAG_ALLOWED = false;
    end.INCOMING = &incoming;
    end.OUTGOING = &outgoing;
    ncp::NcpLink link{};
    link.CTX = &end;
    link.INFO = &GetInfo;
    link.TRY_READ = &TryRead;
    link.TRY_WRITE = &TryWrite;
    return link;
}

inline ncp::Status InitNode(ncp::Ncp& node, ncp::NodeId id) {
    ncp::NcpConfig cfg{};
    cfg.LOCAL_NODE = id;
    cfg.LIMITS.MAX_LINKS = 4;
    cfg.LIMITS.MAX_PACKET_BYTES = 256;
    return node.Init(cfg);
}

inline ncp::Status ReceiveAndPrint(void* ctx, const ncp::NcpDecoded& packet) {
    const auto localNode = *static_cast<ncp::NodeId*>(ctx);
    std::printf("[node 0x%02X] received from 0x%02X on port %u: ",
                localNode, packet.hdr.SRC_NODE, packet.hdr.DST_PORT);
    for (size_t i = 0; i < packet.payload.SIZE; ++i)
        std::printf("%02X ", packet.payload.DATA[i]);
    std::printf("\n");
    return ncp::Status::OK;
}

inline ncp::Status RegisterPrinter(ncp::Ncp& node, ncp::NodeId& id, ncp::PortId port) {
    ncp::NcpEndpoint endpoint{};
    endpoint.CTX = &id;
    endpoint.ON_PACKET = &ReceiveAndPrint;
    return node.RegisterPort(port, endpoint);
}

} // namespace demo
