#pragma once
#include <cstdint>
#include "ncp_link.hpp"
#include "ncp_status.hpp"

namespace ncp {

struct NcpSocketCanConfig {
    InterfaceId LINK_ID = 1;
    const char* IFNAME = "vcan0";

    // Maximum encoded NCP frame size accepted by this link.
    uint16_t MTU_BYTES = 8;

    // Enable NCP-level fragmentation when an encoded packet exceeds MTU_BYTES.
    bool FRAG_ALLOWED = false;

    // CAN identifier used to carry NCP frames (simple v1 approach)
    uint32_t CAN_ID = 0x321;

    bool NONBLOCKING = true;
};

struct NcpSocketCanCtx;  // opaque (defined in platform/linux/socketcan)

Status NcpSocketCanInit(NcpSocketCanCtx& CTX, const NcpSocketCanConfig& CFG);
void   NcpSocketCanClose(NcpSocketCanCtx& CTX);

// After init, returns an NcpLink whose callbacks use CTX.
NcpLink NcpMakeSocketCanLink(NcpSocketCanCtx& CTX);

} // namespace ncp
