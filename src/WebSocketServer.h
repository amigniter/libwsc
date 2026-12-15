#pragma once

#include <cstdint>
#include <cstddef>
#include <functional>
#include <memory>
#include <map>
#include <string>

/** @brief Standalone WebSocket server with optional TLS, bearer authentication, and automatic PING/PONG heartbeat (30s/10s). */
class WebSocketServer {
public:
	using ConnectionId = uint64_t;
	using AcceptCallback = std::function<bool(const std::string& remoteIp)>;
	using ConnectCallback = std::function<void(ConnectionId)>;
	using MessageCallback = std::function<void(ConnectionId, const std::string&, bool binary)>;
	using AuthCallback = std::function<bool(const std::string& bearerToken)>;
	using Headers = std::map<std::string, std::string>;
	using RequestAuthCallback = std::function<bool(ConnectionId, const std::string& path, const Headers& headers)>;
	using DisconnectCallback = std::function<void(ConnectionId)>;

	WebSocketServer();
	~WebSocketServer();

	WebSocketServer(const WebSocketServer&) = delete;
	WebSocketServer& operator=(const WebSocketServer&) = delete;

	/** @brief Start listening for plain WebSocket connections. Returns false on failure. */
	bool listen(const std::string& address = "127.0.0.1", uint16_t port = 8081);

	/** @brief Start a TLS WebSocket listener using the supplied certificate and key.
	 *  @return False if startup fails or TLS support was disabled at build time.
	 */
	bool listenTLS(const std::string& address, uint16_t port,
	               const std::string& certFile, const std::string& keyFile);

	/** @brief Stop the server and release connections. Call outside server callbacks. */
	void stop();

	/** @brief Check whether the server is running. */
	bool isRunning() const;

	/** @brief Queue a text or binary message for one connection.
	 *  @return False if the connection is missing, the server is stopped, or the queue is full.
	 */
	bool send(ConnectionId id, const std::string& payload, bool binary = false);

	/** @brief Schedule graceful WebSocket closure on the server event loop.
	 * Thread-safe, including from callbacks. True means accepted, not completed.
	 * An upgraded connection receives onDisconnect when removed.
	 * Upgraded peers receive Close 1000; unresponsive peers are dropped after a bounded timeout.
	 */
	bool disconnect(ConnectionId id);

	/** @brief Queue a text or binary message for all connected clients. */
	void broadcast(const std::string& payload, bool binary = false);

	/**
	 * @brief Register the Bearer token validator (required before listen/listenTLS).
	 *
	 * Receives the token from the Authorization: Bearer header before upgrade.
	 * Return true to accept the connection, false to reject it with HTTP 401.
	 * Token validation and storage are application responsibilities.
	 */
	void setAuthCallback(AuthCallback callback);

	/** @brief Register a pre-upgrade request validator. Takes precedence over Bearer validation.
	 *  Path includes the query string; header names are lowercase. References are valid
	 *  only during the callback. False or an exception rejects the request with HTTP 401.
	 *  A successful validation does not guarantee upgrade completion.
	 */
	void setRequestAuthCallback(RequestAuthCallback callback);

	/** @brief Optional TCP admission callback, before TLS allocation. Numeric peer IP only.
	 * False or an exception closes the socket. Runs on the server event loop; do not block.
	 * An empty callback disables this check.
	 */
	void setAcceptCallback(AcceptCallback callback);

	/** @brief Maximum accepted sockets including pending handshakes; zero means unlimited. */
	void setMaxConnections(std::size_t limit);

	/** @brief Absolute TCP-to-WebSocket handshake deadline in seconds; zero disables it.
	 * Default 15 seconds. Applies to newly accepted sockets; checked by the heartbeat.
	 */
	void setHandshakeTimeout(uint32_t seconds);

	/** @brief Listen backlog (default 128). Positive values only; configure before listen. */
	void setListenBacklog(int backlog);

	/** @brief Active ping interval (default 30s); zero disables active pings.
	 * Configure before listen; negative values are ignored.
	 */
	void setPingInterval(int seconds);

	/** @brief Pong deadline (default 10s). Positive values only; configure before listen. */
	void setPongTimeout(int seconds);

	/** @brief Register a callback invoked after a successful WebSocket upgrade. */
	void onConnect(ConnectCallback callback);

	/** @brief Register a callback for incoming messages. */
	void onMessage(MessageCallback callback);

	/** @brief Register a callback for disconnected upgraded connections. */
	void onDisconnect(DisconnectCallback callback);

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};
