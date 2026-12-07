#include <cstdio>
#include <cstring>

#include "ncp.hpp"
#include "ncp_link_can_stm32.hpp"


/*
An examples on how to use the API between a  sender
and receiver
*/


//The below variable should automaticall came from 
//cubeMX I don't know how

#ifdef __cplusplus
extern "C" {
#endif

extern FDCAN_HandleTypeDef hfdcan1;

#ifdef __cplusplus
}
#endif



/*


*/

static ncp::Ncp ncp;
static ncp::NcpStm32CanCtx canCtx;


//This step is common to both sender and receiver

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


static void SendMessage()
{

    /*
    SetRoute(DST NODE and LINK) 
    and checks whether there can be a route

    VIMP(For current iteration there is no
    forwarding implemented so there must exist
    a connection between 2 nodes directly
    to send data
    */
    if (ncp.SetRoute(0x02, 1) != ncp::Status::OK) {
        printf("Could not set route\n");
        return;
    }

    static const char message[] = "HI HELLO HOW ARE YOU DOING 123";
    //Make sure that  message is of  type uint8_t any time you are sending
    //data
    ncp::NcpSendSpec spec{};
    spec.SRC_NODE = 0x01;
    spec.DST_NODE = 0x02;
    spec.SRC_PORT = 10;
    spec.DST_PORT = 20;

    const auto status = ncp.Send(
        spec,
        ncp::ByteBufConst{
            reinterpret_cast<const uint8_t*>(message),
            sizeof(message) - 1  // send text bytes without the terminating '\0'
        });

    printf("Send status: %d\n", static_cast<int>(status));
}

