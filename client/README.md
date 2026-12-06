# client

The game client lives here and is written for this repository only. No DOM
client, protocol shim, or asset tree from an earlier project is copied in.

Until the first client slice lands, this directory intentionally contains no
code. The contract it must implement is the server one:

- transport: WebSocket on the same port as raw frames;
- framing: `[u32 BE total][u8 kind][u16 BE cmd][payload]` server to client,
  `[u16 BE total][u8 flag][u16 BE cmd][payload]` client to server;
- commands, replies (`request + 1`), and result codes: `server/README.md` and
  `server/src/wire/commands.h`, `server/src/account/account.h`.

The client will be built on the wire contract, not on a copied login screen.
