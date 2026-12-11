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
web/src/login-scene.mjs  the animated canvas scene behind the login window
web/src/net.mjs       WebSocket framing, requests, result codes
web/src/session.mjs   the one socket, auth token, and role
web/src/home.mjs      home-town renderer, HUD, click handling
web/src/passwd.mjs    the 探索设置 passwd form
web/assets/home/      background and building sprites
web/assets/hud/       HUD icons (portrait, currencies, buttons)
web/assets/login/     9-slice frames, field, buttons, logo
web/assets/login/scene/  stars, clouds, crystals, orb, halos, earth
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

`web/src/login-scene.mjs` draws the scene behind the login window on a canvas,
using the sprites `gui_login_main.ccbi` stacks: the star field
(`ui_login_06/ui_login_bg_08`), the full-screen light column
(`ui_login_00/ui_login_bg`), the cloud banks (`ui_login_02/ui_login_bg_00`,
`_01`, `_02`), the floating crystals with their shards (`ui_login_01`:
`ui_login_bg_03` and `ui_login_bg_04` plus children `_0`..`_6`), the orb
(`ui_login_03/ui_login_bg_05`), the logo rays and halos (`frm_15_1/eff_gt_01`,
`frm_14/eff_pm_guangyun_02`, `frm_25/eff_guangyun`), and the earth
(`pic_login_2/pic_login_bg_bottom`). The ccbi coordinates target the original
640 x 1222.5 portrait space, so the renderer re-places the sprites for a
1920 x 720 landscape window and keeps their motion (float, drift, slow
rotation) instead of copying the portrait positions. `assets/login/scene/earth.png`
is the shipped plate dimmed to 62% so the window stays readable over it.

Frames, fields, and buttons are 9-slice sprites: `ui_9/9_tap_bg_01` outer
frame, `ui_9/9_tap_bg_02` content plate, `ui_9/team_name_bg` input,
`btn_1/btn_normal_00` and `btn_normal_01` buttons.

## Passwd

- 忘记密码 (`0x7E23` then `0x7E25`) works from the login form on an anonymous
  socket: one code by mail, then email, code, and new passwd. The server revokes
  every token, so the form returns to login with the address prefilled.
- 探索设置 in the HUD opens the passwd form (`0x7E21`, current and new). The
  server revokes every token and closes the socket, so the client drops
  `sessionStorage` and reloads onto the login form.

Both need a reachable SMTP server on the game server (or a local capture) for
the mail step; login and the home town do not.
