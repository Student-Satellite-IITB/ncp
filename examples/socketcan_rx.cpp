#include <cstdio>
#include <cstdint>
#include <time.h>

#include "ncp.hpp"
#include "links/ncp_link_socketcan.hpp"
#include "ncp_link_socketcan_linux.hpp"

using namespace ncp;

static Status OnRx(void*, const NcpDecoded& pkt) {
    std::printf("[RX] from 0x%02X:%u -> port %u, %zu bytes: ",
                pkt.hdr.SRC_NODE, pkt.hdr.SRC_PORT, pkt.hdr.DST_PORT, pkt.payload.SIZE);
    std::fwrite(pkt.payload.DATA, 1, pkt.payload.SIZE, stdout);
    std::printf("\n");
    return Status::OK;
}

int main() {
    Ncp n;

    NcpConfig cfg{};
    cfg.LOCAL_NODE = 0x02;
    cfg.SYSTEM_BUS_LINK = 1;
    cfg.LIMITS.MAX_LINKS = 1;
    cfg.LIMITS.MAX_PACKET_BYTES = 64;

    Status s = n.Init(cfg, nullptr);
    if (s != Status::OK) return 1;

    // SocketCAN link
    NcpSocketCanCtx can{};
    NcpSocketCanConfig ccfg{};
    ccfg.LINK_ID = 1;
    ccfg.IFNAME = "vcan0";
    ccfg.MTU_BYTES = 32; // Match the STM32 adapter's fixed 32-byte CAN-FD frames.
    ccfg.CAN_ID = 0x321;
    ccfg.NONBLOCKING = true;
    ccfg.FRAG_ALLOWED = true;

    s = NcpSocketCanInit(can, ccfg);
    if (s != Status::OK) return 2;

    s = n.AddLink(NcpMakeSocketCanLink(can));
    if (s != Status::OK) return 3;

    // Register port 20
    NcpEndpoint ep{};
    ep.CTX = nullptr;
    ep.ON_PACKET = &OnRx;
    s = n.RegisterPort(20, ep);
    if (s != Status::OK) return 4;

    std::printf("[RX] Listening on vcan0, CAN_ID=0x%X, DST_NODE=0x02, PORT=20\n", ccfg.CAN_ID);

    while (true) {
        n.PollMany(50);
        // tiny sleep to avoid maxing CPU
        struct timespec ts{};
        ts.tv_sec = 0;
        ts.tv_nsec = 5 * 1000 * 1000; // 5 ms
        nanosleep(&ts, nullptr);
    }

    NcpSocketCanClose(can);
    return 0;
}
