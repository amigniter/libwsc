# WebSocket Server

Since v1.2.0, `libwsc` provides an optional C++11 WebSocket server built on libevent. It supports plain WebSocket (WS), TLS-protected WebSocket (WSS), application-defined authentication during the HTTP upgrade, text/binary messaging and automatic PING/PONG heartbeat (configurable since v1.3.3; defaults: 30-second interval, 10-second timeout).

The client library remains available independently. Server support is **disabled by default**.

## Build

Install the dependencies described in [BUILDING.md](BUILDING.md), then configure:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DLIBWSC_BUILD_SERVER=ON -DUSE_TLS=ON
cmake --build build -j$(nproc)
```

`LIBWSC_BUILD_SERVER=ON` adds `WebSocketServer.cpp` to the `libwsc` library. `USE_TLS=ON` enables TLS for **both client and server**, linking OpenSSL and the libevent OpenSSL component. To build a plain WS-only server, set `USE_TLS=OFF`. Calling `listenTLS()` without TLS support returns `false`.

The `examples/websocket_server.cpp` file is provided as source only and is **not built by CMake**.

## TLS certificates (WSS)

For **local development only**, create a self-signed certificate and private key:

```bash
openssl req -x509 -newkey rsa:2048 -nodes \
  -keyout server.key -out server.crt -days 30 \
  -subj "/CN=localhost" \
  -addext "subjectAltName=DNS:localhost,IP:127.0.0.1"
chmod 600 server.key
```

Use the resulting paths with `listenTLS(address, port, certFile, keyFile)`. A self-signed certificate is not trusted by clients automatically; use a certificate issued by a trusted CA (with the correct hostname) for production. Protect the private key and never commit certificates' private keys or production credentials to Git. The `-nodes` option creates an unencrypted key for unattended local testing; protect production keys appropriately.

## Authentication

At least one authentication callback must be registered before starting either listener.

### Bearer authentication (legacy API)

When only `setAuthCallback()` is registered, the server reads the following header during the WebSocket HTTP upgrade:

```http
Authorization: Bearer <token>
```

It passes the extracted nonempty token to the registered callback. Missing or invalid tokens receive HTTP **401 Unauthorized**; accepted tokens allow the upgrade to proceed.

**Token generation, secure storage, validation, revocation and expiration are entirely application responsibilities.** `libwsc` does not implement SHA-256 verification, JWT validation or any other token policy. The callback below uses a literal token **only for illustration**; real applications should use a secure verification mechanism and avoid hardcoded secrets.

```cpp
server.setAuthCallback([](const std::string& token) {
    return token == "local-demo-token"; // demo only
});
```

Use **WSS** whenever Bearer tokens cross untrusted networks. WS sends headers without transport encryption.

### Request-based authentication

`setRequestAuthCallback()` provides access to the HTTP request during the WebSocket upgrade, including requests without an Authorization header.

```cpp
using Headers = std::map<std::string, std::string>;
using RequestAuthCallback = std::function<bool(
    ConnectionId, const std::string&, const Headers&)>;
```

The callback receives the connection ID, request path (including the query string), and HTTP headers with lowercase names. The path and header references are valid only during the callback.

```cpp
server.setRequestAuthCallback(
    [](WebSocketServer::ConnectionId id,
       const std::string& path,
       const WebSocketServer::Headers& headers) -> bool {
        (void)id;
        const auto origin = headers.find("origin");
        return path == "/connect?token=local-demo-token" &&
               origin != headers.end() &&
               origin->second == "https://example.com";
    });
```

This example illustrates request inspection only. Production applications must implement secure token validation and any required query parsing, expiration, replay protection and authorization. Origin validation is not a substitute for authentication. Avoid logging URLs containing credentials and use WSS over untrusted networks.

* The request callback can be registered independently of the legacy Bearer callback.
* If both callbacks are registered, the request callback takes precedence. Rejection does not fall back to the Bearer callback.
* Returning `true` allows the upgrade to proceed; returning `false` or throwing an exception results in HTTP **401 Unauthorized**.
* Authentication runs before `onConnect()`. Successful authentication does not guarantee that the upgrade completes; applications must not rely on `onDisconnect()` to clean up state created for a request that never completes the upgrade.
* Keep authentication callbacks nonblocking. The library does not implement application-specific authentication or authorization policies.

Existing applications using only `setAuthCallback()` require no changes.

## Server admission control (v1.3.2)

These optional server APIs apply to both WS and WSS listeners. Configure them before starting the listener.

```cpp
using AcceptCallback = std::function<bool(const std::string& remoteIp)>;

void setAcceptCallback(AcceptCallback callback);
void setMaxConnections(std::size_t limit);
void setHandshakeTimeout(uint32_t seconds);
```

### TCP admission callback

`setAcceptCallback()` registers an application-defined admission policy. The callback receives the numeric IPv4 or IPv6 peer address, without a DNS lookup. It runs on the server event loop before TLS allocation and must not block. Returning `false` or throwing an exception closes the TCP socket without an HTTP response. An empty callback disables this check (the default).

The address identifies the immediate TCP peer, which may be a proxy or NAT gateway; it is not an authenticated user identity. Per-IP rate limiting and other admission policies are application responsibilities. Admission does not replace HTTP upgrade authentication.

### Connection capacity

`setMaxConnections()` limits accepted sockets, including connections that have not completed TLS or WebSocket authentication. The default is `0` (unlimited). New sockets exceeding the limit are closed. Closing an existing connection releases capacity; lowering the limit does not evict existing connections.

### Absolute handshake deadline

`setHandshakeTimeout()` sets the absolute TCP-to-WebSocket handshake deadline in seconds for newly accepted sockets. The default is `15`. The deadline is independent of incoming activity and is checked by the periodic maintenance timer, so closure may occur up to approximately one timer interval later under normal scheduling. Since v1.3.3, the configured value also controls the handshake inactivity timeout; setting it to `0` disables both handshake timeouts. Upgraded WebSocket connections are not subject to this handshake deadline.

### Example

```cpp
server.setMaxConnections(4096);
server.setHandshakeTimeout(15);
server.setAcceptCallback([](const std::string& remoteIp) {
    // Replace with a nonblocking application admission policy.
    return !remoteIp.empty();
});
```

The example values are illustrative, not universal deployment limits. Configure capacity according to available resources and expected concurrency. These APIs do not change the WebSocket client implementation.

## Server transport settings (v1.3.3)

Configure these settings before starting either the WS or WSS listener:

```cpp
server.setListenBacklog(128);
server.setHandshakeTimeout(15);
server.setPingInterval(30);
server.setPongTimeout(10);
```

| Method | Default | Accepted values / behavior |
| --- | --- | --- |
| `setListenBacklog(int)` | 128 | Positive TCP listen backlog; effective size is subject to OS limits. |
| `setHandshakeTimeout(uint32_t)` | 15 s | Zero disables both handshake timeouts. |
| `setPingInterval(int)` | 30 s | Zero disables active server pings. Negative values are ignored. |
| `setPongTimeout(int)` | 10 s | Positive deadline for receiving the matching PONG after a server PING. |

Nonpositive backlog and pong timeout values are ignored. Backlog is not a concurrent connection limit; use `setMaxConnections()` for accepted socket capacity. Choose these settings according to workload, network conditions and resource limits.

Disabling active server pings does not disable responses to incoming PING frames. The maintenance timer continues to enforce handshake and close deadlines independently of the heartbeat configuration. Disabling handshake timeouts is generally appropriate only in controlled environments with other admission safeguards.

## Server API

```cpp
#include "WebSocketServer.h"

WebSocketServer server;

server.setAuthCallback([](const std::string& token) {
    return token == "local-demo-token"; // demo only
});

server.onConnect([&server](WebSocketServer::ConnectionId id) {
    server.send(id, "Connected");
});

server.onMessage([&server](WebSocketServer::ConnectionId id,
                           const std::string& message, bool binary) {
    server.send(id, message, binary); // echo text or binary
});

server.onDisconnect([](WebSocketServer::ConnectionId id) {
    (void)id;
});

if (!server.listen("127.0.0.1", 8081)) {
    // handle startup failure
}

// Keep the application alive while the server runs.
// Later, from outside callbacks: server.stop();
```

Use `listenTLS("127.0.0.1", 8443, "server.crt", "server.key")` instead of `listen()` for WSS. Both return `false` on startup failure. `isRunning()` reports server state.

The library supplies a `ConnectionId` to callbacks. It identifies the **current connection**, not a persistent user; it may change after reconnecting. Pass it to `send(id, payload, binary)` to reply to that connection. `send()` returns `false` if the connection is missing, the server is stopped or the queue is full. `broadcast(payload, binary)` sends to all connected clients. The default `binary` value is `false` for both methods.

### Disconnecting an individual connection (v1.3.3)

```cpp
bool accepted = server.disconnect(id);
```

`disconnect()` schedules closure on the server event loop. It is thread-safe and may be called from server callbacks. It returns `false` if the server is not running or the connection is missing. A return value of `true` indicates acceptance of the request, not completion of the close handshake.

For upgraded connections, the server initiates a WebSocket Close handshake with status code 1000 (normal closure). If the peer does not complete the handshake, the connection is dropped after a bounded close timeout (3 seconds, subject to maintenance timer scheduling). Connections that have not upgraded are closed without a WebSocket Close frame. `onDisconnect()` is invoked when an upgraded connection is removed. Pending application messages are not guaranteed to be delivered during closure.

Call `stop()` **outside server callbacks** to shut down the entire server. The server handles heartbeat PING/PONG automatically according to its configuration.

## Standalone example

See [`examples/websocket_server.cpp`](../examples/websocket_server.cpp). The example accepts `ws` or `wss`, a port, and (for WSS) certificate and key paths. It reads its demonstration Bearer token from `LIBWSC_EXAMPLE_TOKEN`.

With a **static** default build, you can compile it manually from the repository root (assuming the required development packages and `pkg-config` are installed):

```bash
g++ -std=c++11 -I./src examples/websocket_server.cpp \
  ./build/libwsc.a -o websocket_server \
  $(pkg-config --cflags --libs libevent_openssl libevent_pthreads openssl zlib) \
  -pthread
```

The command above assumes `USE_TLS=ON` and a static library at `build/libwsc.a`; adjust the library path and linkage for other build configurations.

```bash
export LIBWSC_EXAMPLE_TOKEN='replace-with-a-test-token'
./websocket_server ws 8081
./websocket_server wss 8443 server.crt server.key
```

Clients must send the same token in the HTTP `Authorization: Bearer ...` header during the handshake. The example listens on loopback for local testing; use appropriate binding, firewall and TLS configuration when deploying a real service.
