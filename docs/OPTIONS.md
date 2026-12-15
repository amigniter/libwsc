## Additional Options

After setting up your URL and callbacks, you can tweak these behaviors before calling `connect()`:

- **Compression**  
  per-message deflate is enabled by default and offered in websocket handshake. To disable it use:

  ```cpp
  client.enableCompression(false);
  ```

- **Ping interval**  
  The interval is specified in seconds. The default is `0` (automatic pings disabled). Negative values are ignored.

  ```cpp
  client.setPingInterval(3);
  ```

- **Maximum missed pongs (since v1.3.3)**
  The default is `2`. If the configured number of pings remains unanswered at the next heartbeat check, the client reports `PING_TIMEOUT` and closes the connection. Receiving a pong resets the counter. Values below `1` are ignored. This option applies only when automatic pings are enabled.

  ```cpp
  client.setMaxMissedPongs(2);
  ```

- **Connection timeout**  
  The default is `1` second. Since v1.3.3, setting the timeout to `0` disables the connection timer. Negative values are ignored.

  ```cpp
  client.setConnectionTimeout(3);
  ```

- **Custom HTTP Headers**  
  Add or override any handshake headers:

  ```cpp
  WebSocketHeaders hdrs;
  hdrs.set("X-My-Header", "Value");
  hdrs.set("User-Agent", "libwsc/1.0.0");
  client.setHeaders(hdrs);
  ```

- **TLS Settings**  
  Provide certificates, cipher suites, and peer-verification options via `WebSocketTLSOptions`.
  Other options remain at their defaults.

  ```cpp
  WebSocketTLSOptions tls;
  tls.certFile                = "/path/to/client.crt";
  tls.keyFile                 = "/path/to/client.key";
  tls.caFile                  = "NONE";               // disable peer verification
  tls.ciphers                 = WebSocketTLSOptions::getDefaultCiphers();
  tls.disableHostnameValidation = true;
  client.setTLSOptions(tls);
  ```

  - Disabling certificate or hostname verification is intended for local testing only. Use trusted certificates and hostname verification in production. Unmodified TLS options retain their defaults.
