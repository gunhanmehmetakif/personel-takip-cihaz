# Local patches

Source: links2004/WebSockets 2.7.3 (PlatformIO registry), copied from the registry package
(`src/`, `library.json`, `library.properties`, `LICENSE`, `README.md`; examples and travis omitted).

Why vendored: the project needs behavior fixes that upstream does not provide. Keeping the
source in `lib/` makes the patches reproducible and independent of the registry download.

## Patches

1. `src/WebSocketsClient.cpp`, `WebSocketsClient::clientIsConnected`
   - Change: the condition `client->tcp->connected()` became
     `client->tcp->connected() || client->tcp->available() > 0`.
   - Why: when the server answers the handshake with e.g. `HTTP/1.1 401` and closes the socket,
     the unread reply was still in the buffer but the library reported "Connection lost" and
     discarded it. Now the buffered data is processed, so the failure arrives as
     "WebSocket handshake failed - HTTP 401". See docs/BULGULAR.md B21.

2. `src/WebSocketsClient.cpp`, `WebSocketsClient::handleHeader` (handshake-failed `else` branch)
   - Change: `if(clientIsConnected(client)) {` before `write(client, "This is a webSocket client!")`
     became `if(client->tcp && client->tcp->connected()) {`.
   - Why: `clientIsConnected` has a side effect: when the socket is already closed it calls
     `clientDisconnect(client, "Connection lost")` itself. The following
     `clientDisconnect(client, "WebSocket handshake failed - HTTP 401")` then produced no event, so the
     DISCONNECTED payload was "Connection lost" although `cCode: 401` had been parsed (seen in the
     library debug log on the board). The side-effect free check lets the HTTP code reach the event.
     See docs/BULGULAR.md B21.

3. `src/WebSockets.h` (`WSclient_t`) and `src/WebSockets.cpp` (`handleWebsocket`, `WSop_close` case)
   - Change: new field `uint16_t closeCode`, set to the status code of a received close frame (1005 when the
     frame has no payload). The DISCONNECTED event carries no code, so `net.cpp` reads `_client.closeCode`
     from its `Wsc` subclass inside the event callback.
   - Why: the contract needs 4409 / 4426 told apart from a plain network loss (docs/cihaz-api-sozlesmesi.md 2.3).

## License

LGPL-2.1 (see `LICENSE`). This folder contains modified library source; the modifications are
listed above.
