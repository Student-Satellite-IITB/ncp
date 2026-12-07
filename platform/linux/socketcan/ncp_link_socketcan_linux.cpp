#include "ncp_link_socketcan_linux.hpp"

#include <cerrno>
#include <cstring>
#include <cstdio>

#include <unistd.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>

#include <linux/can.h>
#include <linux/can/raw.h>

namespace ncp {

static NcpLinkInfo CB_Info(void* ctx) {
    auto* c = static_cast<NcpSocketCanCtx*>(ctx);
    return c->INFO;
}

static Status CB_TryWrite(void* ctx, const uint8_t* data, uint16_t len) {
    auto* c = static_cast<NcpSocketCanCtx*>(ctx);
    if (c->FD < 0) return Status::BAD_ARG;
    if (!data && len > 0) return Status::BAD_ARG;

    if (len > c->INFO.MTU_BYTES) return Status::TOO_LARGE;
    if (len > 64) return Status::TOO_LARGE;

    // When configured with a 32-byte MTU, match the STM32 adapter's fixed-size
    // CAN-FD frames. NCP packets can be shorter; the zero-initialized tail is
    // padding and is ignored by the NCP decoder after CRC validation.
    constexpr uint16_t STM32_COMPAT_FD_BYTES = 32;
    const bool fixed32ByteFd = c->INFO.MTU_BYTES == STM32_COMPAT_FD_BYTES;

    // Classic CAN frame for links configured for classic CAN.
    if (len <= 8 && !fixed32ByteFd && c->INFO.MTU_BYTES <= 8) {
        struct can_frame fr{};
        fr.can_id  = static_cast<canid_t>(c->CFG.CAN_ID);
        fr.can_dlc = static_cast<__u8>(len);
        if (len > 0) std::memcpy(fr.data, data, len);

        const ssize_t n = ::write(c->FD, &fr, sizeof(fr));
        if (n == static_cast<ssize_t>(sizeof(fr))) return Status::OK;
        return Status::IO_FAIL;
    }

    // CAN-FD frame. In STM32-compatible mode, send a padded 32-byte frame.
    struct canfd_frame fr{};
    fr.can_id = static_cast<canid_t>(c->CFG.CAN_ID);
    fr.len    = static_cast<__u8>(fixed32ByteFd ? STM32_COMPAT_FD_BYTES : len);
    std::memcpy(fr.data, data, len);

    const ssize_t n = ::write(c->FD, &fr, sizeof(fr));
    if (n == static_cast<ssize_t>(sizeof(fr))) return Status::OK;
    return Status::IO_FAIL;
}

static Status CB_TryRead(void* ctx, NcpRxFrame& out) {
    auto* c = static_cast<NcpSocketCanCtx*>(ctx);
    if (c->FD < 0) return Status::BAD_ARG;
    if (!out.DATA || out.CAPACITY == 0) return Status::BAD_ARG;

    // Read into a buffer that can hold either can_frame or canfd_frame
    alignas(8) uint8_t buf[sizeof(struct canfd_frame)]{};
    const ssize_t n = ::read(c->FD, buf, sizeof(buf));

    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) return Status::NO_DATA;
        return Status::IO_FAIL;
    }

    // Classic CAN
    if (n == static_cast<ssize_t>(sizeof(struct can_frame))) {
        const auto* fr = reinterpret_cast<const struct can_frame*>(buf);

        if (fr->can_id != static_cast<canid_t>(c->CFG.CAN_ID)) return Status::NO_DATA;

        const uint16_t dlc = static_cast<uint16_t>(fr->can_dlc);
        if (dlc > out.CAPACITY) return Status::TOO_LARGE;

        if (dlc > 0) std::memcpy(out.DATA, fr->data, dlc);
        out.LEN = dlc;
        return Status::OK;
    }

    // CAN-FD
    if (n == static_cast<ssize_t>(sizeof(struct canfd_frame))) {
        const auto* fr = reinterpret_cast<const struct canfd_frame*>(buf);

        if (fr->can_id != static_cast<canid_t>(c->CFG.CAN_ID)) return Status::NO_DATA;

        const uint16_t len = static_cast<uint16_t>(fr->len);
        if (len > out.CAPACITY) return Status::TOO_LARGE;

        if (len > 0) std::memcpy(out.DATA, fr->data, len);
        out.LEN = len;
        return Status::OK;
    }

    // Unexpected short read
    return Status::IO_FAIL;
}

Status NcpSocketCanInit(NcpSocketCanCtx& ctx, const NcpSocketCanConfig& cfg) {
    ctx = NcpSocketCanCtx{};
    ctx.CFG = cfg;

    if (!cfg.IFNAME) return Status::BAD_ARG;
    if (cfg.MTU_BYTES == 0) return Status::BAD_ARG;
    if (cfg.MTU_BYTES > 64) return Status::BAD_ARG;

    const int fd = ::socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (fd < 0) return Status::IO_FAIL;

    // Enable CAN-FD frames if MTU requires it (safe even if you still send <=8)
    if (cfg.MTU_BYTES > 8) {
        int enable = 1;
        if (::setsockopt(fd, SOL_CAN_RAW, CAN_RAW_FD_FRAMES, &enable, sizeof(enable)) < 0) {
            ::close(fd);
            return Status::IO_FAIL;
        }
    }

    // Nonblocking if requested
    if (cfg.NONBLOCKING) {
        const int flags = ::fcntl(fd, F_GETFL, 0);
        if (flags < 0) { ::close(fd); return Status::IO_FAIL; }
        if (::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) { ::close(fd); return Status::IO_FAIL; }
    }

    // Resolve interface index
    struct ifreq ifr{};
    ::snprintf(ifr.ifr_name, IFNAMSIZ, "%s", cfg.IFNAME);
    if (::ioctl(fd, SIOCGIFINDEX, &ifr) < 0) {
        ::close(fd);
        return Status::IO_FAIL;
    }

    // Bind socket to interface
    struct sockaddr_can addr{};
    addr.can_family  = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;
    if (::bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        return Status::IO_FAIL;
    }

    // Kernel-level filter: accept only our chosen CAN_ID (non-fatal if fails)
    struct can_filter flt{};
    flt.can_id   = static_cast<canid_t>(cfg.CAN_ID);
    flt.can_mask = CAN_SFF_MASK;
    (void)::setsockopt(fd, SOL_CAN_RAW, CAN_RAW_FILTER, &flt, sizeof(flt));

    // Do not receive our own transmitted messages (optional)
    int recv_own = 0;
    (void)::setsockopt(fd, SOL_CAN_RAW, CAN_RAW_RECV_OWN_MSGS, &recv_own, sizeof(recv_own));

    ctx.FD = fd;
    ctx.INFO.LINK_ID = cfg.LINK_ID;
    ctx.INFO.MTU_BYTES = cfg.MTU_BYTES;
    ctx.INFO.FRAG_ALLOWED = cfg.FRAG_ALLOWED;

    return Status::OK;
}

void NcpSocketCanClose(NcpSocketCanCtx& ctx) {
    if (ctx.FD >= 0) {
        ::close(ctx.FD);
        ctx.FD = -1;
    }
}

NcpLink NcpMakeSocketCanLink(NcpSocketCanCtx& ctx) {
    NcpLink L{};
    L.CTX = &ctx;
    L.INFO = &CB_Info;
    L.TRY_READ = &CB_TryRead;
    L.TRY_WRITE = &CB_TryWrite;
    return L;
}

} // namespace ncp
