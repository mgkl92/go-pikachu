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
web/index.html        login, register, reset, naming, and passwd forms; canvas host
web/src/login.mjs     auth forms, zone/role entry, session restore
web/src/net.mjs       WebSocket framing, requests, result codes
web/src/session.mjs   the one socket, auth token, and role
web/src/home.mjs      home-town renderer, HUD, click handling
web/src/passwd.mjs    the 探索设置 passwd form
web/assets/home/      background and building sprites
web/assets/hud/       HUD icons (portrait, currencies, buttons)
web/assets/login/     login scene plates, logo, 9-slice frames, field, buttons
```

Serve the directory with any static server and open it in a browser:

```
cd client/web && python -m http.server 8100
```

The page opens on the login form, which talks to the game server over
WebSocket (`ws://127.0.0.1:12526` by default).

## Entry

Login (`0x7E01`) and registration (`0x7E11` request, `0x7E13` verify) both end
with an authenticated socket. The client then reads the zone list (`0x7F01`),
selects the first active zone that already has a role (`0x7F03`), and asks the
player for a name if that zone has none (`0x8003`). The role itself comes from
`0x8001`, so the HUD shows the name, level, exp, gold, diamond, and energy the
server owns; nothing is derived from the login address.

A reload keeps the token in `sessionStorage` but not the socket, so the page
resumes with `0x7E03` and repeats the zone/role exchange. An authenticated
socket idles out after 60 seconds on the server, so the client sends `0x7E05`
every 25 seconds; a failed heartbeat or a server kick clears the session and
returns to the login form.

The exp bar needs a threshold the protocol does not carry yet, so its
denominator is a client-side curve (`100 x level`) until the server owns level
progression.

## Login scene

The login screen stacks the shipped layers in their original draw order: the
daylight plate (`pic_login_1/pic_login_bg`), the translucent light column
(`ui_login_00/ui_login_bg`), the earth (`pic_login_2/pic_login_bg_bottom`), and
the logo (`pic_login/pic_login_logo_00`). The column was painted for a night
sky, so the daylight plate is shifted to that palette in CSS instead of being
repainted. Frames, fields, and buttons are 9-slice sprites: `ui_9/9_tap_bg_01`
outer frame, `ui_9/9_tap_bg_02` content plate, `ui_9/team_name_bg` input,
`btn_1/btn_normal_00` and `btn_normal_01` buttons. The landscape layout crops
these portrait plates with `object-fit` rather than rescaling their coordinates.

## Passwd

- 忘记密码 (`0x7E23` then `0x7E25`) works from the login form on an anonymous
  socket: one code by mail, then email, code, and new passwd. The server revokes
  every token, so the form returns to login with the address prefilled.
- 探索设置 in the HUD opens the passwd form (`0x7E21`, current and new). The
  server revokes every token and closes the socket, so the client drops
  `sessionStorage` and reloads onto the login form.

Both need a reachable SMTP server on the game server (or a local capture) for
the mail step; login and the home town do not.
