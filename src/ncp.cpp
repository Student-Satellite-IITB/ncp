#include "ncp.hpp"

namespace ncp {

Ncp::Ncp() {}

Status Ncp::Init(const NcpConfig& CFG, const NcpTopology* TOPO) {
     
    mCfg = CFG;
    mTopo = TOPO;
    mLinkCount = 0;
    mRoutes.Clear();
    mPorts.Clear();
    mHealth.Clear();
    mNextSeq = 0;
    ClearFragmentAssembly();

    if (mCfg.LOCAL_NODE == NCP_NODE_INVALID) return Status::BAD_ARG;

    // Hard safety: scratch buffers must fit configured max packet size
    if (mCfg.LIMITS.MAX_PACKET_BYTES > sizeof(mRxBuf) ||
        mCfg.LIMITS.MAX_PACKET_BYTES > sizeof(mTxBuf) ||
        mCfg.LIMITS.MAX_PAYLOAD_BYTES > sizeof(mFragAssemblies[0].DATA) ||
        mCfg.LIMITS.MAX_PAYLOAD_BYTES >
            sizeof(mTxBuf) - NCP_HEADER_WIRE_BYTES - NCP_CRC_WIRE_BYTES) {
        return Status::BAD_ARG;
    }

    mInit = true;
    return Status::OK;
}

Status Ncp::AddLink(const NcpLink& LINK) {
    if (!mInit) return Status::NOT_INIT;
    if (!LINK.INFO || !LINK.TRY_READ || !LINK.TRY_WRITE) return Status::BAD_ARG;

    if (mLinkCount >= NCP_MAX_LINKS_INTERNAL) return Status::TOO_LARGE;
    if (mLinkCount >= mCfg.LIMITS.MAX_LINKS) return Status::TOO_LARGE;

    // Prevent duplicate LINK_ID
    const NcpLinkInfo inf = NcpLinkGetInfo(LINK);

    //This is just to make sure that the Same LINK is not 
    //put into the arr again
    for (uint8_t i = 0; i < mLinkCount; ++i) {
        if (NcpLinkGetInfo(mLinks[i]).LINK_ID == inf.LINK_ID) return Status::BAD_ARG;
    }

    mLinks[mLinkCount++] = LINK;
    return Status::OK;
}

Status Ncp::SetRoute(NodeId DST_NODE, InterfaceId OUT_LINK) {
    if (!mInit) return Status::NOT_INIT;
    //Not the same func lol 
    //View ncp_route.hpp
    return mRoutes.SetRoute(DST_NODE, OUT_LINK);
}

Status Ncp::RegisterPort(PortId PORT, const NcpEndpoint& EP) {
    if (!mInit) return Status::NOT_INIT;
    return mPorts.Register(PORT, EP);
}

Status Ncp::UnregisterPort(PortId PORT) {
    if (!mInit) return Status::NOT_INIT;
    return mPorts.Unregister(PORT);
}

int Ncp::FindLinkIndex(InterfaceId LINK_ID) const {
    for (uint8_t i = 0; i < mLinkCount; ++i) {
        if (NcpLinkGetInfo(mLinks[i]).LINK_ID == LINK_ID) return static_cast<int>(i);
    }
    return -1;
}

bool Ncp::IsTxAllowed(const NcpHeader& HDR, InterfaceId /*OUT_LINK*/) const {
    // Block invalid nodes
    if (HDR.SRC_NODE == NCP_NODE_INVALID || HDR.DST_NODE == NCP_NODE_INVALID) return false;

    // Broadcast only for explicitly allowed ports
    if (HDR.DST_NODE == NCP_NODE_BROADCAST) {
        return NcpBcastAllowed(mTopo, HDR.DST_PORT);
    }

    // Private node protection: only owner can address private node
    if (NcpIsPrivate(mTopo, HDR.DST_NODE)) {
        const NodeId owner = NcpOwnerOf(mTopo, HDR.DST_NODE);
        return (owner != NCP_NODE_INVALID) && (HDR.SRC_NODE == owner);
    }

    return true;
}

bool Ncp::IsRxAllowed(const NcpHeader& HDR, InterfaceId IN_LINK) const {
    // Drop invalid node ids
    if (HDR.SRC_NODE == NCP_NODE_INVALID || HDR.DST_NODE == NCP_NODE_INVALID) return false;

    // Broadcast must be port-allowed
    if (HDR.DST_NODE == NCP_NODE_BROADCAST) {
        return NcpBcastAllowed(mTopo, HDR.DST_PORT);
    }

    // Private node containment: never allow private-dest packets to appear on system bus
    if (IN_LINK == mCfg.SYSTEM_BUS_LINK && NcpIsPrivate(mTopo, HDR.DST_NODE)) {
        return false;
    }

    return true;
}

Status Ncp::DeliverLocal(const NcpDecoded& PKT) {
    NcpEndpoint ep{};
    if (!mPorts.Find(PKT.hdr.DST_PORT, ep)) {
        mHealth.DROP_PORT_UNREG++;
        return Status::PORT_UNREG;
    }
    if (!ep.ON_PACKET) {
        mHealth.DROP_PORT_UNREG++;
        return Status::PORT_UNREG;
    }
    return ep.ON_PACKET(ep.CTX, PKT);
}

void Ncp::ClearFragmentAssembly() {
    for (uint8_t slot = 0; slot < NCP_REASSEMBLY_SLOTS; ++slot)
        mFragAssemblies[slot] = NcpFragAssembly{};
    mFragEvictIndex = 0;
}

Status Ncp::ProcessFragment(const NcpDecoded& PKT, InterfaceId IN_LINK) {
    const int linkIndex = FindLinkIndex(IN_LINK);
    if (linkIndex < 0) return Status::BAD_ARG;
    const NcpLinkInfo info = NcpLinkGetInfo(mLinks[linkIndex]);
    if (info.MTU_BYTES <= NCP_HEADER_WIRE_BYTES + NCP_CRC_WIRE_BYTES) return Status::PARSE_FAIL;

    uint16_t chunkBytes = static_cast<uint16_t>(
        info.MTU_BYTES - NCP_HEADER_WIRE_BYTES - NCP_CRC_WIRE_BYTES);
    if (chunkBytes > NCP_FRAGMENT_PAYLOAD_BYTES) chunkBytes = NCP_FRAGMENT_PAYLOAD_BYTES;
    const uint8_t count = PKT.hdr.total_to_send;
    const uint8_t index = PKT.hdr.curr_index;
    if (count < 2 || count > NCP_MAX_FRAGMENTS_INTERNAL || index == 0 || index > count ||
        PKT.payload.SIZE == 0 || PKT.payload.SIZE > chunkBytes) {
        return Status::PARSE_FAIL;
    }

    // Non-final chunks must have the link's full chunk size. This makes each
    // fragment's byte offset deterministic without another offset field.
    if (index < count && PKT.payload.SIZE != chunkBytes)
        return Status::PARSE_FAIL;

    const size_t worstCaseBytes = static_cast<size_t>(count) * chunkBytes;
    if (worstCaseBytes > sizeof(mFragAssemblies[0].DATA) ||
        worstCaseBytes > mCfg.LIMITS.MAX_PAYLOAD_BYTES + chunkBytes - 1) {
        return Status::TOO_LARGE;
    }

    NcpFragAssembly* assembly = nullptr;
    NcpFragAssembly* freeSlot = nullptr;
    for (uint8_t slot = 0; slot < NCP_REASSEMBLY_SLOTS; ++slot) {
        auto& candidate = mFragAssemblies[slot];
        if (!candidate.ACTIVE) {
            if (!freeSlot) freeSlot = &candidate;
            continue;
        }
        if (candidate.HEADER.SRC_NODE == PKT.hdr.SRC_NODE &&
            candidate.HEADER.DST_NODE == PKT.hdr.DST_NODE &&
            candidate.HEADER.SRC_PORT == PKT.hdr.SRC_PORT &&
            candidate.HEADER.DST_PORT == PKT.hdr.DST_PORT &&
            candidate.HEADER.SEQ == PKT.hdr.SEQ &&
            candidate.HEADER.FLAGS == PKT.hdr.FLAGS &&
            candidate.HEADER.total_to_send == count &&
            candidate.LINK == IN_LINK && candidate.CHUNK_BYTES == chunkBytes) {
            assembly = &candidate;
            break;
        }
    }
    if (!assembly) {
        if (!freeSlot) {
            // Missing fragments can leave an old partial message occupying a
            // slot. A new first fragment may recycle a slot in round-robin order.
            if (index != 1) return Status::BUSY;
            assembly = &mFragAssemblies[mFragEvictIndex];
            mFragEvictIndex = static_cast<uint8_t>((mFragEvictIndex + 1) % NCP_REASSEMBLY_SLOTS);
            *assembly = NcpFragAssembly{};
        } else {
            assembly = freeSlot;
        }
        assembly->ACTIVE = true;
        assembly->HEADER = PKT.hdr;
        assembly->LINK = IN_LINK;
        assembly->CHUNK_BYTES = chunkBytes;
    }

    const uint16_t slot = static_cast<uint16_t>(index - 1);
    const size_t offset = static_cast<size_t>(slot) * chunkBytes;
    if (offset + PKT.payload.SIZE > sizeof(assembly->DATA)) {
        *assembly = NcpFragAssembly{};
        return Status::TOO_LARGE;
    }

    if (!assembly->SEEN[slot]) {
        for (size_t i = 0; i < PKT.payload.SIZE; ++i)
            assembly->DATA[offset + i] = PKT.payload.DATA[i];
        assembly->SEEN[slot] = true;
        assembly->LENGTHS[slot] = static_cast<uint16_t>(PKT.payload.SIZE);
        ++assembly->RECEIVED_COUNT;
    }

    if (assembly->RECEIVED_COUNT != count) return Status::NO_DATA;

    const uint16_t lastLength = assembly->LENGTHS[count - 1];
    if (lastLength == 0 || lastLength > chunkBytes) {
        *assembly = NcpFragAssembly{};
        return Status::PARSE_FAIL;
    }
    const size_t fullLength = static_cast<size_t>(count - 1) * chunkBytes + lastLength;
    if (fullLength > mCfg.LIMITS.MAX_PAYLOAD_BYTES || fullLength > sizeof(assembly->DATA)) {
        *assembly = NcpFragAssembly{};
        return Status::TOO_LARGE;
    }

    NcpDecoded complete{};
    complete.hdr = assembly->HEADER;
    complete.hdr.FLAGS = static_cast<uint8_t>(complete.hdr.FLAGS &
        static_cast<uint8_t>(~NCP_FLAG(NcpFlag::IS_FRAGMENT)));
    complete.hdr.curr_index = 1;
    complete.hdr.total_to_send = 1;
    complete.hdr.PAYLOAD_LEN = static_cast<uint16_t>(fullLength);
    complete.payload.DATA = assembly->DATA;
    complete.payload.SIZE = fullLength;

    const Status delivered = DeliverLocal(complete);
    *assembly = NcpFragAssembly{};
    return delivered;
}

Status Ncp::Forward(ByteBufConst /*ENCODED*/, const NcpHeader& /*HDR*/) {
    // Forwarding is not implemented yet (only local delivery is supported).
    mHealth.DROP_NO_ROUTE++;
    return Status::NO_ROUTE;
}

Status Ncp::Send(const NcpSendSpec& SPEC, ByteBufConst PAYLOAD) {
    if (!mInit) return Status::NOT_INIT;
    if (PAYLOAD.SIZE > mCfg.LIMITS.MAX_PAYLOAD_BYTES) return Status::TOO_LARGE;
    if (PAYLOAD.SIZE > 0 && PAYLOAD.DATA == nullptr) return Status::BAD_ARG;

    NcpHeader hdr{};
    hdr.VERSION = NCP_VERSION;
    hdr.FLAGS = 0;
    if (SPEC.ACK_REQUESTED) hdr.FLAGS |= NCP_FLAG(NcpFlag::ACK_REQUESTED);

    hdr.SRC_NODE = SPEC.SRC_NODE;
    hdr.DST_NODE = SPEC.DST_NODE;
    hdr.SRC_PORT = SPEC.SRC_PORT;
    hdr.DST_PORT = SPEC.DST_PORT;
    hdr.SEQ = mNextSeq++;

    if (PAYLOAD.SIZE > 0xFFFFu) return Status::TOO_LARGE;

    //0xFFFFu=65535 this is the max number of bytes we can send currently at once

    hdr.PAYLOAD_LEN = static_cast<uint16_t>(PAYLOAD.SIZE);

    // Decide outgoing link
    InterfaceId outLink = 0xFF;

    if (hdr.DST_NODE == NCP_NODE_BROADCAST) {
        outLink = mCfg.SYSTEM_BUS_LINK;
    } else {
        if (!mRoutes.GetRoute(hdr.DST_NODE, outLink)) {
            mHealth.DROP_NO_ROUTE++;
            return Status::NO_ROUTE;
        }
    }

    if (!IsTxAllowed(hdr, outLink)) {
        mHealth.DROP_NOT_ALLOWED++;
        return Status::NOT_ALLOWED;
    }

    const int idx = FindLinkIndex(outLink);
    if (idx < 0) return Status::BAD_ARG;

    const NcpLinkInfo inf = NcpLinkGetInfo(mLinks[idx]);
    size_t encLen = 0;
    Status s = NcpEncode(hdr, PAYLOAD, ByteBuf{mTxBuf, sizeof(mTxBuf)}, encLen);
    if (s != Status::OK) return s;

    if (encLen <= inf.MTU_BYTES) {
        s = NcpLinkTryWrite(mLinks[idx], mTxBuf, static_cast<uint16_t>(encLen));
        if (s == Status::OK) mHealth.TX_OK++;
        else mHealth.TX_FAIL++;
        return s;
    }

    if (!inf.FRAG_ALLOWED || inf.MTU_BYTES <= NCP_HEADER_WIRE_BYTES + NCP_CRC_WIRE_BYTES)
        return Status::MTU_EXCEEDED;

    uint16_t fragmentPayloadBytes = static_cast<uint16_t>(
        inf.MTU_BYTES - NCP_HEADER_WIRE_BYTES - NCP_CRC_WIRE_BYTES);
    if (fragmentPayloadBytes > NCP_FRAGMENT_PAYLOAD_BYTES)
        fragmentPayloadBytes = NCP_FRAGMENT_PAYLOAD_BYTES;
    const size_t fragmentCountSize = (PAYLOAD.SIZE + fragmentPayloadBytes - 1) / fragmentPayloadBytes;
    if (fragmentCountSize < 2 || fragmentCountSize > NCP_MAX_FRAGMENTS_INTERNAL)
        return Status::TOO_LARGE;
    const uint8_t fragmentCount = static_cast<uint8_t>(fragmentCountSize);

    hdr.FLAGS = static_cast<uint8_t>(hdr.FLAGS | NCP_FLAG(NcpFlag::IS_FRAGMENT));
    hdr.total_to_send = fragmentCount;
    for (uint8_t i = 0; i < fragmentCount; ++i) {
        const size_t offset = static_cast<size_t>(i) * fragmentPayloadBytes;
        const size_t remaining = PAYLOAD.SIZE - offset;
        const size_t partLength = (remaining < fragmentPayloadBytes) ? remaining : fragmentPayloadBytes;
        hdr.curr_index = static_cast<uint8_t>(i + 1);
        hdr.PAYLOAD_LEN = static_cast<uint16_t>(partLength);
        s = NcpEncode(hdr, ByteBufConst{PAYLOAD.DATA + offset, partLength},
                      ByteBuf{mTxBuf, sizeof(mTxBuf)}, encLen);
        if (s != Status::OK || encLen > inf.MTU_BYTES) {
            if (s == Status::OK) s = Status::MTU_EXCEEDED;
            mHealth.TX_FAIL++;
            return s;
        }
        s = NcpLinkTryWrite(mLinks[idx], mTxBuf, static_cast<uint16_t>(encLen));
        if (s != Status::OK) {
            mHealth.TX_FAIL++;
            return s;
        }
        mHealth.TX_OK++;
    }
    return Status::OK;
}

Status Ncp::PollOnce() {
    if (!mInit) return Status::NOT_INIT;

    bool didWork = false;

    for (uint8_t i = 0; i < mLinkCount; ++i) {
        NcpRxFrame fr{};
        fr.DATA = mRxBuf;
        fr.CAPACITY = static_cast<uint16_t>(sizeof(mRxBuf));
        fr.LEN = 0;

        Status rs = NcpLinkTryRead(mLinks[i], fr);
        if (rs == Status::NO_DATA) continue;
        if (rs != Status::OK) {
            mHealth.RX_FAIL++;
            continue;
        }

        didWork = true;

        // Decode
        NcpDecoded pkt{};
        const Status ds = NcpDecode(ByteBufConst{mRxBuf, fr.LEN}, pkt);
        if (ds != Status::OK) {
            if (ds == Status::TOO_SMALL) mHealth.RX_TOO_SMALL++;
            else if (ds == Status::TOO_LARGE) mHealth.RX_TOO_LARGE++;
            else if (ds == Status::CRC_FAIL) mHealth.RX_CRC_FAIL++;
            else if (ds == Status::VERSION_UNSUP) mHealth.RX_VER_FAIL++;
            else mHealth.RX_PARSE_FAIL++;
            continue;
        }

        const InterfaceId inLink = NcpLinkGetInfo(mLinks[i]).LINK_ID;
        if (!IsRxAllowed(pkt.hdr, inLink)) {
            mHealth.DROP_NOT_ALLOWED++;
            continue;
        }

        // Local delivery rules
        if (pkt.hdr.DST_NODE == mCfg.LOCAL_NODE || pkt.hdr.DST_NODE == NCP_NODE_BROADCAST) {
            const InterfaceId inLink = NcpLinkGetInfo(mLinks[i]).LINK_ID;
            Status del = NCP_HAS_FLAG(pkt.hdr.FLAGS, NcpFlag::IS_FRAGMENT)
                ? ProcessFragment(pkt, inLink)
                : DeliverLocal(pkt);
            if (del == Status::OK) mHealth.RX_OK++;
            else if (del == Status::QUEUE_FULL) mHealth.DROP_QUEUE_FULL++;
            else if (del != Status::NO_DATA && del != Status::PORT_UNREG) mHealth.RX_PARSE_FAIL++;
            // PORT_UNREG counter is incremented in DeliverLocal()
            continue;
        }

        // Not for me → v1 drop (no forwarding)
        (void)Forward(ByteBufConst{mRxBuf, fr.LEN}, pkt.hdr);
    }

    return didWork ? Status::OK : Status::NO_DATA;
}

Status Ncp::PollMany(uint32_t MAX_STEPS) {
    if (!mInit) return Status::NOT_INIT;
    for (uint32_t i = 0; i < MAX_STEPS; ++i) {
        Status s = PollOnce();
        if (s == Status::NO_DATA) return Status::NO_DATA;
        if (s != Status::OK) return s;
    }
    return Status::OK;
}

} // namespace ncp
