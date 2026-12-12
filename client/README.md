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
web/assets/hud/       role board, currency, level digits, function buttons
web/assets/login/     9-slice frames, field, buttons, logo
web/assets/login/scene/  stars, clouds, crystals, orb, halos, earth
```

Every intra-app import carries the same `?v=N` query as the `login.mjs` script
tag, because a static server serves modules from cache by URL: bump `N` in
`index.html` and in every `./*.mjs?v=` specifier after editing any of them.

Serve the directory with any static server and open it in a browser:

```
cd client/web && python -m http.server 8100
```

### Home HUD

`web/src/home.mjs` composes the top bar from two more shipped ccbi files rather
than from drawn placeholders:

- the role board is `gui_role_header.ccbi`: the `ui_peak_level_03/ui_header_new_001`
  banner, the `ui_peak_level_01/peak_level_0` portrait frame with
  `pic_2/pic_fem_4` inside it, `ui_roleheader/roleheader_name_bg`, the
  `roleheader_lv` label with `number_vip/level_0..9` digits, the
  `roleheader_exp_bg` / `roleheader_exp` bar, and the four
  `roleheader_coin_bg` currency pills with the `pic_1` coin, gem and energy
  glyphs plus `ui_roleheader/roleheader_reputation` for 徽章. The ccbi centres
  the 640 x 116 board at y = 524; `ROLE` in `home.mjs` keeps every part's
  position relative to its top-left corner so the board draws at 560 px wide on
  a 720p window;
- the buttons are `gui_main_castle.ccbi`'s two edge columns (email, friends,
  notices, and the four icons its "more" panel holds) plus the client's own
  探索设置 and quit entries. Each icon keeps the ccbi scale of its sprite
  (`mail` 1.0, `friend` 0.9, ...) and the row is right aligned with its bottom
  edge on the role board's, so a landscape window gets one top bar instead of
  two portrait columns.

The HUD is laid out in 720p reference pixels and scaled with the window height,
so a taller window shows the same bar larger instead of a bar that covers the
same fraction of the island. The exp denominator comes from the server; see
below.

### Buildings

Each building carries its own ccbi geometry, measured from that file's root
node and kept in design units: `sprite` is the `m_pPic` position drawn at the
node's scale, `labelBg` is `bg_home_labelbg`, and `labelAt` is the
`label_home_<kind>` name plate. The numbers are in `HOME.buildings` next to the
ccbi they came from, so a plate sits where the shipped scene puts it relative
to its building instead of at a hand-tuned offset. Only the placement on the
island (`xRatio`, `y`) is ours, because the ccbi scenes are portrait and this
one is laid out for a landscape window. The mine has no ccbi of its own, so it
draws its name on the shared plate.

The level cluster of the same node (`label_home_lv` plus one `number_vip` digit
per level digit, 14 px apart) is drawn from `0x5142`, keyed by the shipped
server build type: 1 任务大厅, 2 种植园, 3 魔藤. A building the reply does not
carry, or one whose level is 0, keeps its name plate alone instead of showing a
made-up `Lv.0`.

The page opens on the login form, which talks to the game server over
WebSocket (`ws://127.0.0.1:12526` by default).

## Entry

Login (`0x7E01`) and registration (`0x7E11` request, `0x7E13` verify) both end
with an authenticated socket. The client then reads the zone list (`0x7F01`),
selects the first active zone that already has a role (`0x7F03`), and asks the
player for a name if that zone has none (`0x8003`). The role itself comes from
`0x8001`, so the HUD shows the name, level, exp, gold, diamond, 徽章 and energy
the server owns; nothing is derived from the login address.

A reload keeps the token in `sessionStorage` but not the socket, so the page
resumes with `0x7E03` and repeats the zone/role exchange. An authenticated
socket idles out after 60 seconds on the server, so the client sends `0x7E05`
every 25 seconds; a failed heartbeat or a server kick clears the session and
returns to the login form.

The exp bar's denominator is the last field of `0x8001`, the exp-to-next for the
role's level from the server's `role_level_exp` table, so the client holds no
curve of its own; a `0` (no table loaded) leaves the bar empty and shows the exp
alone. The fill is `ui_roleheader/roleheader_exp` clipped to that ratio.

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

The ccbi also carries the scene's particle systems inline (a
`CCParticleSystemQuad` node keeps `emissionRate`, `life`, `startSize`/`endSize`,
`speed`, `angle`, `gravity` and the texture name in its props, not in a plist).
Two of the nine belong to the background and run as CPU emitters from those
values: the drifting star motes (`gui_login_main.json` node `/6/2/0`, texture
`ptc_star_3.png`) and the smoke bank (`/8/6/6`, `ptc_yanwu.png`). Both textures
are standalone `resources-iphonehd/*.pvr.ccz` files exported to
`assets/login/scene/particle_star.png` and `particle_smoke.png`; the emitter
tables in `login-scene.mjs` quote the ccbi numbers and only widen the star spawn
box for the landscape scene.

Frames, fields, and buttons are 9-slice sprites: `ui_9/9_tap_bg_01` outer
frame, `ui_9/9_tap_bg_02` content plate, `ui_9/team_name_bg` input,
`btn_1/btn_normal_00` and `btn_normal_01` buttons.

### Home dialogs

The town uses the same windows: 退出游戏 and 已退出登录 are `#confirm` and
`#left-town`, two `.overlay > .panel > .panel-inner` blocks in `index.html`, so
`home.mjs` only shows and hides them. Clicking 退出 stops the town loop, which
leaves the last island frame under the blurred overlay. Button feedback on the
town is `#home-toast`, a `ui_9/team_name_bg`-bordered strip.

## Passwd

- 忘记密码 (`0x7E23` then `0x7E25`) works from the login form on an anonymous
  socket: one code by mail, then email, code, and new passwd. The server revokes
  every token, so the form returns to login with the address prefilled.
- 探索设置 in the HUD opens the passwd form (`0x7E21`, current and new). The
  server revokes every token and closes the socket, so the client drops
  `sessionStorage` and reloads onto the login form.

Both need a reachable SMTP server on the game server (or a local capture) for
the mail step; login and the home town do not.
