**libwsc: C++11 WebSocket Client and Server Library**

[![Autobahn TestSuite](https://img.shields.io/badge/Autobahn-passing-brightgreen)](https://amigniter.github.io/libwsc/autobahn/)
[![Build libwsc](https://github.com/amigniter/libwsc/actions/workflows/ci.yml/badge.svg)](https://github.com/amigniter/libwsc/actions/workflows/ci.yml)

A lightweight C++ WebSocket client and server library, built for real-time communication and production workloads.

Originally written for [mod_audio_stream](https://github.com/amigniter/mod_audio_stream) to provide low-latency audio streaming from FreeSWITCH to a WebSocket endpoint.

Built on libevent; only zlib (for deflate) and OpenSSL (for TLS) are optional extras.

**libwsc** is a standalone asynchronous WebSocket library. Its client implementation has been validated against the [Autobahn Testsuite](https://github.com/crossbario/autobahn-testsuite).

Published Autobahn WebSocket Testsuite results (including permessage-deflate) are available [here](https://amigniter.github.io/libwsc/autobahn/index.html). The _examples/autobahn.cpp_ example can be used to run the Autobahn Testsuite locally and reproduce the results.

## Features

* RFC 6455–compliant handshake, framing, masking, and control frames
* Per-message deflate compression
* Event-driven, asynchronous I/O using libevent
* Shared client event loop pool with configurable worker count
* Optional TLS/SSL support via OpenSSL (handled internally)
* UTF-8 validation per WebSocket specification
* **Fully thread-safe design** (concurrent connect / disconnect / send / receive)
* Clear separation between public API and internal implementation
* CMake-based build for portability
* Lightweight implementation

### Client architecture (v1.3.0)

* Shared event loop pool replaces the previous per-client event thread model.
* Each worker owns its libevent event loop and asynchronous DNS base. Client connections are distributed across workers in round-robin order.
* Each connection remains assigned to its worker throughout its active lifecycle.
* Thread-safe client API with internal serialization and FIFO send queue handling.
* Client transport operations and callbacks execute on the assigned worker thread. Callbacks for different connections may execute concurrently; avoid blocking callbacks, as other connections may share the same worker.
* Connection contexts are managed via `std::shared_ptr` to keep them alive during asynchronous operations.
* Optimized frame serialization and masking key generation.
* On Linux, small plaintext WebSocket frames can use a direct non-blocking socket write when the output buffer is empty, with buffered fallback for partial writes or backpressure. WSS continues to use the TLS-enabled buffered transport.

#### Configuring client workers

The shared client worker pool defaults to **4 workers**. Applications can configure the worker count through the static `WebSocketClient::setWorkerCount()` method before the pool is first initialized.

```cpp
#include "WebSocketClient.h"

int main() {
    if (!WebSocketClient::setWorkerCount(2)) {
        return 1;
    }

    // Create and connect WebSocket clients as usual.
}
```

Valid worker counts range from 1 to 64. The method returns `false` if the count is invalid or the pool has already been initialized. If no configuration is provided, the default of 4 workers is used.

The worker count is shared across client connections using the pool; it is not a per-connection setting. Choose the count according to the workload, callback processing cost and available CPU resources. This setting does not configure the WebSocket server's event loop.

### Client transport settings (v1.3.3)

Configure these settings before `connect()`:

```cpp
client.setConnectionTimeout(10); // seconds; default 1
client.setPingInterval(10);      // seconds; default 0 (disabled)
client.setMaxMissedPongs(2);     // default 2
```

A connection timeout of `0` disables the connection timer. A ping interval of `0` disables automatic client pings. The missed-pong limit controls how many unanswered pings are tolerated before a subsequent heartbeat check reports a ping timeout. Negative timeout or interval values and missed-pong limits below 1 are ignored. Disabling automatic pings does not disable responses to peer PING frames.

### Asynchronous client disconnect (v1.4.0)

* `requestDisconnect()` initiates graceful WebSocket closure without waiting for transport completion.
* `isStopped()` reports whether the transport has finished.
* `disconnect()` releases the connection context and retains its existing shutdown behavior.

```cpp
client.requestDisconnect();

// Continue other application work.

if (client.isStopped()) {
    client.disconnect();
}
```

This is useful when managing multiple concurrent connection shutdowns without
serializing their close handshakes. Call `disconnect()` before reusing the
client for a new connection.

### WebSocket server (since v1.2.0)

* Optional server build (`LIBWSC_BUILD_SERVER=ON`); the client-only build remains the default.
* Plain WS and TLS-enabled WSS listeners (`USE_TLS=ON` for TLS support).
* Application-defined authentication during the HTTP upgrade: Bearer token or request-aware authentication using the request path and HTTP headers.
* Connection, message and disconnection callbacks; text/binary `send()` and `broadcast()`.
* Optional TCP admission callback and connection capacity limit (since v1.3.2).
* Configurable TCP-to-WebSocket handshake timeout (default 15 seconds).
* Configurable listen backlog and automatic PING/PONG heartbeat (since v1.3.3; defaults: backlog 128, ping interval 30 seconds, pong timeout 10 seconds).
* Graceful per-connection server-side `disconnect()` (since v1.3.3).
* Explicit `stop()` for shutdown (call outside server callbacks).

## Requirements

* C++11 compiler  (e.g., g++ or clang++)
* [libevent](https://libevent.org/) (v2.0+)
* Zlib (for compression)
* OpenSSL (for TLS) - optional for plaintext builds
* CMake (>=3.10)
* Runtime Libs: libevent, zlib, and OpenSSL libraries are typically present by default on most Linux distributions.

## Further reading

- [BUILDING.md](docs/BUILDING.md) — build flags, prerequisites, install and CMAKE integration
- [OPTIONS.md](docs/OPTIONS.md) — Client configuration options
- [SERVER.md](docs/SERVER.md) — Server setup, TLS certificates, authentication and usage

## Client example

You can find working demos in the [`examples/`](examples/) folder:

- **threads.cpp** — shows multi-threaded send/receive (thread-safety demo)
- **autobahn.cpp** — running tests against autobahntestsuite

```cpp
#include <iostream>
#include <string>
#include "WebSocketClient.h"

int main() {

    WebSocketClient client;

    // Configure endpoint ws:// or wss:// if using TLS
    client.setUrl("ws://localhost:3001");

    // compression (permessage-deflate) is enabled by default if supported by server and negotiated
    // you can disable it (do not offer in negotiation)
    // client.enableCompression(false);

    client.setOpenCallback([]() {
        std::cout << "[Open] Connected\n";
    });

    client.setCloseCallback([](int code, const std::string &reason) {
        std::cout << "[Close] Code=" << code
                  << " Reason=\"" << reason << "\"\n";
    });

    client.setMessageCallback([](const std::string &msg) {
        std::cout << "[Text] " << msg << "\n";
    });

    client.setBinaryCallback([](const void *data, size_t len) {
        std::cout << "[Binary] Received " << len << " bytes\n";
        //process data
        const uint8_t* bytes = static_cast<const uint8_t*>(data);
        // ...
    });

    client.setErrorCallback([&client](int code, const std::string &msg) {
        std::cerr << "[Error] Code=" << code
                  << " Message=\"" << msg << "\"\n";
        client.disconnect();
    });

    client.connect();
    // Now the event loop is running in the background.
    // Keep your main thread alive

    // Any calls to client.sendMessage() made before the connection is fully open 
    // will be queued internally and automatically flushed once the socket is ready
    client.sendMessage("HELLO");

    // Interactive loop
    std::string line;
    std::cout << "> " << std::flush;
    while (std::getline(std::cin, line)) {
        client.sendMessage(line);
        std::cout << "> " << std::flush;
    }

    // Clean up
    client.disconnect();
    return 0;
}

```

---

## WebSocket server

Since v1.2.0, libwsc includes an optional asynchronous WebSocket server supporting WS/WSS, application-defined authentication, automatic PING/PONG heartbeat, and text/binary messaging.

Enable the server with `LIBWSC_BUILD_SERVER=ON` and TLS support with `USE_TLS=ON`. The server requires an application-provided authentication callback. Two authentication APIs are available:

* `setAuthCallback()` — receives the extracted Bearer token, preserving the existing API.
* `setRequestAuthCallback()` — receives the connection ID, request path (including the query string), and HTTP headers with lowercase names. It supports application-defined authentication without requiring a Bearer header.

```cpp
server.setRequestAuthCallback(
    [](WebSocketServer::ConnectionId id,
       const std::string& path,
       const WebSocketServer::Headers& headers) -> bool {
        // Apply application-specific authentication policy here.
        return false; // Deny by default.
    });
```

When both callbacks are registered, the request-aware callback takes precedence, without fallback to the Bearer callback. Returning `false` or throwing an exception rejects the upgrade with HTTP 401. The path and headers references are valid only during the callback. Successful authentication does not guarantee that the WebSocket upgrade will complete.

Token validation, authorization policy and credential management remain the responsibility of the application.

### Server admission control (v1.3.2)

Configure optional connection admission and resource limits before starting the listener:

```cpp
server.setMaxConnections(4096);
server.setHandshakeTimeout(15);
server.setAcceptCallback([](const std::string& remoteIp) {
    // Apply application-specific admission policy.
    return !remoteIp.empty();
});
```

The callback receives the numeric peer IP address and runs before TLS allocation. Rejected connections are closed at the TCP level. The connection limit includes pending handshakes; zero means unlimited (the default). The absolute handshake deadline defaults to 15 seconds; since v1.3.3, zero disables both the absolute deadline and the handshake inactivity timeout. Application-specific rate limiting remains the application's responsibility.

### Server transport settings and disconnect (v1.3.3)

Configure before `listen()` or `listenTLS()`:

```cpp
server.setListenBacklog(128);
server.setHandshakeTimeout(15);
server.setPingInterval(30);
server.setPongTimeout(10);
```

All timeout and interval values are in seconds. Setting the server ping interval to `0` disables active server pings, but not responses to incoming pings or handshake and close deadline checks. Backlog and pong timeout must be positive. The effective TCP backlog is subject to operating system limits and is independent of `setMaxConnections()`.

Use `server.disconnect(id)` to schedule graceful closure of an individual connection. The method is thread-safe, including from callbacks. A successful return means the request was accepted, not that closure has completed. Upgraded connections receive Close code 1000; unresponsive peers are dropped after a bounded timeout.

See [Server documentation](docs/SERVER.md) for build instructions, TLS certificates, authentication, API usage and manual compilation of the [server example](examples/websocket_server.cpp). The example is not built automatically.

---

## License

MIT License © 2025–2026 AMSOFTSWITCH LTD.
