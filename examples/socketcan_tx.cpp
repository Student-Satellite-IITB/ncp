#include <cstdio>
#include <cstdint>
#include <unistd.h>

#include "ncp.hpp"
#include "links/ncp_link_socketcan.hpp"
#include "ncp_link_socketcan_linux.hpp"

using namespace ncp;

int main() {
    Ncp n;

    NcpConfig cfg{};
    cfg.LOCAL_NODE = 0x01;
    cfg.SYSTEM_BUS_LINK = 1;
    cfg.LIMITS.MAX_LINKS = 1;
    cfg.LIMITS.MAX_PACKET_BYTES = 64;

    Status s = n.Init(cfg, nullptr);
    if (s != Status::OK) return 1;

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

    // Route to node 0x02 via link 1
    s = n.SetRoute(0x02, ccfg.LINK_ID);
    if (s != Status::OK) return 4;

    static constexpr char message[] = "HI HELLO HOW ARE YOU DOING 123";

    NcpSendSpec spec{};
    spec.SRC_NODE = 0x01;
    spec.DST_NODE = 0x02;
    spec.SRC_PORT = 10;
    spec.DST_PORT = 20;
    spec.ACK_REQUESTED = false;
    bool once=false;
    while(true){
            s = n.Send(spec, ByteBufConst{
        reinterpret_cast<const uint8_t*>(message), sizeof(message) - 1});
        if(!once){once=true;std::printf("[TX] send status=%d\n", static_cast<int>(s));}
    }


    NcpSocketCanClose(can);
    return (s == Status::OK) ? 0 : 5;
}
