#include <cstdio>
#include <cstring>

#include "ncp.hpp"
#include "ncp_link_can_stm32.hpp"


#ifdef __cplusplus
extern "C" {
#endif

extern FDCAN_HandleTypeDef hfdcan1;

#ifdef __cplusplus
}
#endif

static ncp::Ncp ncp;
static ncp::NcpStm32CanCtx canCtx;

static ncp::Status InitNcp(uint8_t localNode)
{
    ncp::NcpConfig cfg{};
    cfg.LOCAL_NODE = localNode;
    cfg.SYSTEM_BUS_LINK = 1;

    ncp::Status status = ncp.Init(cfg);
    if (status != ncp::Status::OK) return status;

    ncp::NcpStm32CanConfig canCfg{};
    canCfg.LINK_ID = 1;
    canCfg.CAN_ID = 0x321;

    status = ncp::NcpStm32CanInit(canCtx, hfdcan1, canCfg);
    if (status != ncp::Status::OK) return status;

    return ncp.AddLink(ncp::NcpMakeStm32CanLink(canCtx));
}


static ncp::Status OnMessage(void*, const ncp::NcpDecoded& packet)
{
    printf("Received from node 0x%02X: ", packet.hdr.SRC_NODE);
    for (size_t i = 0; i < packet.payload.SIZE; ++i) {
        putchar(static_cast<char>(packet.payload.DATA[i]));
    }
    putchar('\n');
    return ncp::Status::OK;
}

static ncp::Status RegisterReceiver()
{
    ncp::NcpEndpoint endpoint{};
    /*
    Here you could add 
    a struct or any datastructue for that 
    matter if you wanted to hold information about 
    the polled messag e
    */
    endpoint.ON_PACKET = &OnMessage;
    return ncp.RegisterPort(20, endpoint);
}

// In the receiver's main loop:
static void PollReceiver()
{
    (void)ncp.PollOnce();
}
