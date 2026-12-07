# Navika Communication Protocol (NCP)

NCP is a small, deterministic network + transport layer library for CubeSat onboard communication.
It provides:
- Node addressing (8-bit Node IDs)
- Port-based service demultiplexing
- Static routing table
- End-to-end packet CRC
- Policy hooks (private node protection, broadcast allowlist, etc.)
- Link abstraction (CAN / UART-framed / RS485 / RF gateways) via a simple read/write frame interface
- Health counters for FDIR and debugging

The core is platform-agnostic C++17. Platform adapters (e.g., Linux SocketCAN, STM32 HAL CAN/FDCAN) live under `platform/` and are built as separate targets to keep HAL/OS dependencies out of the core.

#Meaning Of Various Terms:-
- Node ID identifies an NCP device on the network. It’s set in NcpConfig.LOCAL_NODE.
- Link is the physical or transport connection, such as CAN, UART, or a custom radio driver. The core only needs callbacks to read and write frames; it doesn’t require Linux or STM32. You can write a small adapter for your hardware.
- Route tells a node which link to use for a destination node ID. For a simple two-device setup on one link, each node needs a route to the other node using its local link ID.
- Port identifies a service on a node, such as telemetry or commands. The receiver registers a callback for the destination port. The sender puts that port in the packet; it doesn’t register the remote port locally.


-For the NCP Endpoint ON_PACKET can be any function of the same func ptr type that we define

---

## Repository layout

- `include/`  
  Public headers for core NCP + stable link APIs (`include/links/...`)

- `src/`  
  Core implementation (no OS/HAL includes)

- `platform/`  
  Platform-specific link adapters (Linux, STM32, etc.)

- `tests/`  
  Unit tests (pure, no kernel modules required)

- `examples/`  
  Small runnable programs for platform bring-up (e.g., SocketCAN demo)





---

## Build options (CMake)

NCP exposes only three build options:

- `NCP_BUILD_TESTS` (default: ON)  
  Build unit tests.

- `NCP_PLATFORM_LINUX` (default: OFF)  
  Build Linux platform adapters (e.g., SocketCAN).

- `NCP_PLATFORM_STM32` (default: OFF)  
  Build STM32 platform adapters (e.g., HAL CAN/FDCAN) — implementation may be added later.

### Example: build core + tests only
```bash
cmake -S . -B build
cmake --build build -j
```
### Example: build Linux SocketCAN adapter + examples
```bash
cmake -S . -B build -DNCP_PLATFORM_LINUX=ON -DNCP_BUILD_TESTS=OFF
cmake --build build -j
```
---

