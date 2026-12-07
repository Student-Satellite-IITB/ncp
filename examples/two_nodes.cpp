#include <cstdio>

#include "ncp.hpp"
#include "demo_memory_link.hpp"

namespace {

struct ReceiverContext {
    ncp::NodeId NODE_ID = ncp::NCP_NODE_INVALID;
};

ncp::Status OnTelemetry(void* ctx, const ncp::NcpDecoded& packet) {
    const auto* receiver = static_cast<ReceiverContext*>(ctx);
    std::printf("[node 0x%02X telemetry callback] from node 0x%02X: ",
                receiver->NODE_ID, packet.hdr.SRC_NODE);
    for (size_t i = 0; i < packet.payload.SIZE; ++i)
        std::putchar(static_cast<char>(packet.payload.DATA[i]));
    std::putchar('\n');
    return ncp::Status::OK;
}

ncp::Status RegisterTelemetry(ncp::Ncp& node, ReceiverContext& ctx, ncp::PortId port) {
    ncp::NcpEndpoint endpoint{};
    endpoint.CTX = &ctx;
    endpoint.ON_PACKET = &OnTelemetry;
    return node.RegisterPort(port, endpoint);
}

// Keep polling until there are no more frames waiting on this node's links.
void PollUntilIdle(ncp::Ncp& receiver) {
    while(true){
        const ncp::Status s = receiver.PollOnce();
        if (s == ncp::Status::NO_DATA) break;
        if (s != ncp::Status::OK) {
            std::printf("poll failed: %u\n", static_cast<unsigned>(s));
            break;
        }
    }
}

} // namespace

int main() {
    using namespace ncp;
    // Port IDs are local to each node. Both handlers below represent telemetry,
    // but node A and node B choose different local port numbers.
    constexpr PortId NODE_A_TELEMETRY_PORT = 10;
    constexpr PortId NODE_B_TELEMETRY_PORT = 20;

    Ncp nodeA, nodeB;
    NodeId idA = 0x01, idB = 0x02;
    ReceiverContext nodeAContext{idA}, nodeBContext{idB};
    if (demo::InitNode(nodeA, idA) != Status::OK ||
        demo::InitNode(nodeB, idB) != Status::OK) return 1;

    // The two pipes represent the two directions of one physical connection.
    demo::Pipe aToB{}, bToA{};
    demo::LinkEnd aLink{}, bLink{};
    if (nodeA.AddLink(demo::MakeLink(aLink, 1, bToA, aToB)) != Status::OK ||
        nodeB.AddLink(demo::MakeLink(bLink, 1, aToB, bToA)) != Status::OK) return 2;

    // Direct routes: each destination uses this node's local link ID.
    if (nodeA.SetRoute(idB, 1) != Status::OK || nodeB.SetRoute(idA, 1) != Status::OK)
        return 3;
    if (RegisterTelemetry(nodeA, nodeAContext, NODE_A_TELEMETRY_PORT) != Status::OK ||
        RegisterTelemetry(nodeB, nodeBContext, NODE_B_TELEMETRY_PORT) != Status::OK) return 4;

    // Node A sends telemetry to node B's telemetry port (20).
    const uint8_t messageAtoB[] = {'A', '-', 't', 'e', 'l'};
    NcpSendSpec send{};
    send.SRC_NODE = idA;
    send.DST_NODE = idB;
    send.SRC_PORT = NODE_A_TELEMETRY_PORT;
    send.DST_PORT = NODE_B_TELEMETRY_PORT;
    Status s = nodeA.Send(send, ByteBufConst{messageAtoB, sizeof(messageAtoB)});
    if (s != Status::OK) {
        std::printf("send failed: %u\n", static_cast<unsigned>(s));
        return 5;
    }
    // Node B's link reads the complete frame. NCP decodes it, looks up
    // destination port 20, then calls nodeB's OnTelemetry endpoint, which prints.
    PollUntilIdle(nodeB);

    return 0;
}
