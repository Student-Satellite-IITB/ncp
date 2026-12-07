// include/ncp_status.hpp
#pragma once
#include <cstdint>

namespace ncp {

enum class Status : uint8_t {
    OK = 0,

    // Non-fatal / flow control
    NO_DATA,       // nothing available right now
    BUSY,          // resource busy; retry later

    // Configuration / usage
    NOT_INIT,
    BAD_ARG,
    NOT_ALLOWED,
    NOT_FOUND,
    PORT_IN_USE,

    // Packet / decode
    TOO_SMALL,     // input shorter than minimum header+crc
    TOO_LARGE,     // exceeds configured max sizes
    PARSE_FAIL,    // malformed fields/lengths
    CRC_FAIL,      // end-to-end CRC mismatch
    VERSION_UNSUP, // unsupported NCP_VERSION

    // Routing / delivery
    NO_ROUTE,
    PORT_UNREG,    // destination port not registered
    QUEUE_FULL,    // destination port queue full (if queue-based)

    // Link / IO
    IO_FAIL,
    MTU_EXCEEDED,
    TX_FAIL,
    RX_FAIL,

    INITIAL_CAN_INIT_FAILED //This is specifically for the stm32 init function if it fails
};

const char* NcpStatusToString(Status s);
//Y THO?
} // namespace ncp
