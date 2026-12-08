# client

The game client lives here and is written for this repository only. No DOM
client, protocol shim, or asset tree from an earlier project is copied in.

The client must implement the server wire contract:

- transport: WebSocket on the same port as raw frames;
- framing: `[u32 BE total][u8 kind][u16 BE cmd][payload]` server to client,
  `[u16 BE total][u8 flag][u16 BE cmd][payload]` client to server;
- commands, replies (`request + 1`), and result codes: `server/README.md` and
  `server/src/wire/commands.h`, `server/src/account/account.h`.

## web/

Canvas home-town slice. The layout is taken from the shipped
`obj_home_state1.ccbi` (640 x 1222.5 design space, bottom-left origin) and the
sprites are exported from the original APK (`pic_home_bg.plist`,
`pic_home.plist`). It is a renderer, not a copy of the old client code.

```
web/index.html        login screen and canvas host
web/src/login.mjs     login / registration form, session hand-off
web/src/net.mjs       WebSocket framing, auth requests, result codes
web/src/home.mjs      home-town renderer, click handling
web/assets/home/      background and building sprites
web/assets/hud/       HUD icons (portrait, currencies, buttons)
```

Serve the directory with any static server and open it in a browser:

```
cd client/web && python -m http.server 8100
```

The page opens on the login form, which talks to the game server over
WebSocket (`ws://127.0.0.1:12526` by default). Registration needs a reachable
SMTP server on the game server; the client shows the verification mail flow and
enters the home town once the account is created. Logging out from the HUD
returns to the login form.
