// Home town: the floating island from pic_home_bg with the buildings placed at
// the coordinates recorded in obj_home_state1.ccbi. The original design is a
// 640 x 1222.5 portrait screen; here the same sprites are laid out for a
// landscape window, with the HUD regrouped into one top bar.
//
// Every number in the HUD comes from the role the server returned for 0x8001
// and from the ccbi that ships the same part (gui_role_header for the role
// board, gui_main_castle for the buttons).

import { session } from './session.mjs';
import { openPasswdDialog } from './passwd.mjs';

const DESIGN = { height: 640 };

const ASSETS = {
  bg: './assets/home/bg.png',
  task: './assets/home/task.png',
  factory: './assets/home/factory.png',
  timo: './assets/home/timo.png',
  mine: './assets/home/mine.png',
  labelBg: './assets/home/label_bg.png',
  labelTask: './assets/home/label_task.png',
  labelFactory: './assets/home/label_factory.png',
  labelTimo: './assets/home/label_tiom.png',
  mail: './assets/hud/mail.png',
  friend: './assets/hud/friend.png',
  notice: './assets/hud/notice.png',
  grimoire: './assets/hud/grimoire.png',
  growth: './assets/hud/growth.png',
  title: './assets/hud/title.png',
  mirage: './assets/hud/mirage.png',
  settings: './assets/hud/settings.png',
  quit: './assets/hud/quit.png',
  gold: './assets/hud/gold.png',
  gem: './assets/hud/gem.png',
  tili: './assets/hud/tili.png',
  roleHeader: './assets/hud/role_header.png',
  roleName: './assets/hud/role_name.png',
  roleLv: './assets/hud/role_lv.png',
  roleExpBg: './assets/hud/role_exp_bg.png',
  roleExp: './assets/hud/role_exp.png',
  roleSlot: './assets/hud/role_slot.png',
  roleFrame: './assets/hud/role_frame.png',
  roleFace: './assets/hud/role_face.png',
  digit0: './assets/hud/digit_0.png',
  digit1: './assets/hud/digit_1.png',
  digit2: './assets/hud/digit_2.png',
  digit3: './assets/hud/digit_3.png',
  digit4: './assets/hud/digit_4.png',
  digit5: './assets/hud/digit_5.png',
  digit6: './assets/hud/digit_6.png',
  digit7: './assets/hud/digit_7.png',
  digit8: './assets/hud/digit_8.png',
  digit9: './assets/hud/digit_9.png',
};

// The buttons gui_main_castle ships along the left and right edge of the town.
// `sprite` is the atlas frame each icon was exported from and `scale` the ccbi
// scale of that sprite, so the row keeps the original relative sizes; only the
// arrangement changes, from two portrait columns to one landscape row.
const HUD_BUTTONS = [
  { icon: 'mail', title: '邮件', sprite: 'pic_index_func/new_btn_email', scale: 1.0 },
  { icon: 'friend', title: '好友', sprite: 'pic_index_func/new_btn_friend', scale: 0.9 },
  { icon: 'notice', title: '通知', sprite: 'pic_notices/pic_notices_icon', scale: 0.9 },
  // These four sit in the ccbi's "more" panel; in one row they need no expander
  // and keep their own captions (宝典, 称号, 成长计划, 幻影精灵).
  { icon: 'grimoire', title: '宝典', sprite: 'pic_index_func/new_btn_grimoire', scale: 1.0 },
  { icon: 'title', title: '称号', sprite: 'ui_title_04/ui_title_bg_icon', scale: 1.0 },
  { icon: 'growth', title: '成长计划', sprite: 'pic_index_func/new_btn_growthplan', scale: 1.0 },
  { icon: 'mirage', title: '幻影精灵', sprite: 'pic_mirage/pic_mirage_entrance', scale: 1.0 },
  // ui_fog_button_setting and btn_close_10 are the two entries the town adds for
  // the client: the passwd form and leaving the account.
  { icon: 'settings', title: '探索设置', scale: 1.0, action: 'passwd' },
  { icon: 'quit', title: '退出', scale: 1.0, action: 'exit' },
];

// Building anchors follow obj_home_state1.ccbi; the x position is relative to
// the island width so the layout stays balanced on any landscape window.
const HOME = {
  buildings: [
    {
      id: 'factory',
      title: '种植园',
      xRatio: 0.14,
      y: 250,
      scale: 1.0,
      image: 'factory',
      label: 'labelFactory',
      labelX: 40,
      labelY: -79,
      labelBgY: -80,
    },
    {
      id: 'task',
      title: '任务大厅',
      xRatio: 0.38,
      y: 330,
      scale: 1.0,
      image: 'task',
      label: 'labelTask',
      labelX: 33,
      labelY: -69,
      labelBgY: -70,
    },
    {
      id: 'timo',
      title: '魔藤',
      xRatio: 0.86,
      y: 230,
      scale: 0.95,
      image: 'timo',
      label: 'labelTimo',
      labelX: 35,
      labelY: -129,
      labelBgY: -130,
    },
    {
      id: 'mine',
      title: '矿场',
      xRatio: 0.64,
      y: 210,
      scale: 1.6,
      image: 'mine',
      label: null,
      labelX: 0,
      labelY: -70,
      labelBgY: 0,
    },
  ],
};

const canvas = document.getElementById('stage');
const ctx = canvas.getContext('2d');
const images = {};
const state = {
  time: 0,
  scale: 1,
  worldWidth: 640,
  hovered: null,
  hudRects: [],
  dialog: null,
  dialogRects: [],
  loggedOut: false,
  loginRects: [],
  toast: null,
  toastUntil: 0,
};

// The island background is a portrait sprite; it is scaled up to cover the
// landscape window and cropped top/bottom.

function loadImage(src) {
  return new Promise((resolve, reject) => {
    const image = new Image();
    image.src = src;
    image.onload = () => resolve(image);
    image.onerror = () => reject(new Error(`missing asset: ${src}`));
  });
}

function resize() {
  const dpr = Math.min(window.devicePixelRatio || 1, 2);
  const width = canvas.clientWidth;
  const height = canvas.clientHeight;
  canvas.width = Math.floor(width * dpr);
  canvas.height = Math.floor(height * dpr);
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  state.scale = height / DESIGN.height;
  state.worldWidth = width / state.scale;
}

function toScreen(x, y) {
  return { x: x * state.scale, y: (DESIGN.height - y) * state.scale };
}

function hitTest(clientX, clientY) {
  for (const building of HOME.buildings) {
    const rect = building.rect;
    if (rect === undefined) continue;
    if (
      clientX >= rect.x &&
      clientX <= rect.x + rect.width &&
      clientY >= rect.y &&
      clientY <= rect.y + rect.height
    ) {
      return building;
    }
  }
  return null;
}

function buildingX(building) {
  return building.xRatio * state.worldWidth;
}

function drawBackground() {
  const image = images.bg;
  // Cover the window with one copy of the island instead of mirror tiles, so
  // there is no repeated tree or waterfall. The grass shelf is pinned around
  // the middle of the screen and the top/bottom overflow is cropped.
  const cover = Math.max(state.worldWidth / image.width, DESIGN.height / image.height);
  const width = image.width * cover;
  const height = image.height * cover;
  // Keep the grass shelf in frame: crop away some sky at the top and some
  // hanging vines at the bottom, proportionally to how much is cropped.
  const visible = DESIGN.height / cover;
  const sourceTop = (image.height - visible) * 0.32;
  const x = state.worldWidth / 2 - width / 2;
  ctx.drawImage(image, x, -sourceTop * cover, width, height);

  // Darken the top and bottom so the HUD and the buildings read clearly.
  const wash = ctx.createLinearGradient(0, 0, 0, DESIGN.height);
  wash.addColorStop(0, 'rgba(6, 26, 24, 0.35)');
  wash.addColorStop(0.45, 'rgba(6, 26, 24, 0)');
  wash.addColorStop(1, 'rgba(6, 26, 24, 0.35)');
  ctx.fillStyle = wash;
  ctx.fillRect(0, 0, state.worldWidth, DESIGN.height);
}

function drawLabel(building) {
  const bg = images.labelBg;
  const label = images[building.label];
  const bgCenter = { x: building.screenX, y: DESIGN.height - (building.y + building.labelBgY) };
  ctx.drawImage(
    bg,
    bgCenter.x - bg.width / 2,
    bgCenter.y - bg.height / 2,
    bg.width,
    bg.height
  );

  const labelCenter = {
    x: building.screenX + building.labelX,
    y: DESIGN.height - (building.y + building.labelY),
  };
  ctx.drawImage(
    label,
    labelCenter.x - label.width / 2,
    labelCenter.y - label.height / 2,
    label.width,
    label.height
  );
}

function drawBuilding(building, active) {
  const bob = Math.sin(state.time * 1.2 + building.xRatio * 10) * 2;
  const image = images[building.image];
  const width = image.width * building.scale;
  const height = image.height * building.scale;
  const center = { x: building.screenX, y: DESIGN.height - building.y };
  const x = center.x - width / 2;
  const y = center.y - height / 2 + bob;

  if (active) {
    const glow = ctx.createRadialGradient(
      center.x,
      center.y,
      width * 0.05,
      center.x,
      center.y,
      width * 0.75
    );
    glow.addColorStop(0, 'rgba(255, 236, 160, 0.35)');
    glow.addColorStop(1, 'rgba(255, 236, 160, 0)');
    ctx.fillStyle = glow;
    ctx.fillRect(x - width, y - height, width * 3, height * 3);
  }

  ctx.drawImage(image, x, y, width, height);

  const screen = toScreen(building.screenX, building.y);
  building.rect = {
    x: screen.x - (width * state.scale) / 2,
    y: screen.y - (height * state.scale) / 2 + bob * state.scale,
    width: width * state.scale,
    height: height * state.scale,
  };
  if (building.label) {
    drawLabel(building);
  } else {
    drawTextLabel(building);
  }
}

function drawTextLabel(building) {
  const text = building.title;
  const center = {
    x: building.screenX,
    y: DESIGN.height - (building.y + building.labelY),
  };
  ctx.save();
  ctx.font = '600 18px system-ui, sans-serif';
  const width = ctx.measureText(text).width + 28;
  const height = 30;
  ctx.fillStyle = 'rgba(8, 20, 18, 0.55)';
  ctx.beginPath();
  ctx.roundRect(center.x - width / 2, center.y - height / 2, width, height, 8);
  ctx.fill();
  ctx.fillStyle = '#e8f4ee';
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';
  ctx.fillText(text, center.x, center.y + 1);
  ctx.restore();
}

// Numbers past 10k read better as 万 / 亿 than as a long digit string.
function formatNumber(value) {
  if (value < 10000) return String(value);
  if (value < 100000000) return `${(value / 10000).toFixed(1).replace(/\.0$/, '')}万`;
  return `${(value / 100000000).toFixed(1).replace(/\.0$/, '')}亿`;
}

// The protocol carries accumulated exp but no level table, so this curve only
// supplies the denominator of the bar.
function expForLevel(level) {
  return 100 * level;
}

function fitText(text, maxWidth) {
  if (ctx.measureText(text).width <= maxWidth) return text;
  let cut = text;
  while (cut.length > 1 && ctx.measureText(`${cut}…`).width > maxWidth) {
    cut = cut.slice(0, -1);
  }
  return `${cut}…`;
}

// The HUD is laid out in 720p reference pixels and scaled with the window, so a
// 1080p window shows the same bar larger instead of a bar that fits the same
// fraction of the island.
const HUD = { reference: 720, pad: 14 };

// Role board geometry, straight from gui_role_header.ccbi. The ccbi centres a
// 640 x 116 header on x = 0 at y = 524 in the 640 x 1222.5 design space and
// stacks avatar, name, level, exp bar and currency around it; the numbers below
// are those positions moved to the header's top-left corner (x + 320, 582 - y)
// so the board can be drawn at any width. Only the parts we have data for are
// listed: no vip, power or reputation row.
const ROLE = {
  width: 560,
  height: 116,
  sourceWidth: 640,
  // avatar: pic_fem_4 inside peak_level_0, both at the ccbi scale 0.8
  face: { x: 62, y: 57, size: 96 * 0.8, frame: 132 * 0.8 },
  name: { x: 135, y: 17.5, width: 210, height: 27, text: 150 },
  level: { labelX: 123, labelY: 42, labelWidth: 36, labelHeight: 34, digitY: 46.5, digitX: 154 },
  exp: { x: 198, y: 51, width: 384, height: 20, text: 590 },
  // Three of the ccbi's four currency pills: the reputation column is empty in
  // this role, so energy takes its slot instead of leaving a hole.
  slots: [
    { x: 143, icon: 'gold', label: 'gold' },
    { x: 268, icon: 'gem', label: 'diamond' },
    { x: 393, icon: 'tili', label: 'energy' },
  ],
  slotWidth: 114,
  slotHeight: 35,
  slotY: 80.5,
  slotIconOffset: 17,
  // The ccbi puts the value 57 px into the pill, left aligned, because the game
  // writes compact values there. Our 万/亿 strings are wider, so the value is
  // right aligned against the pill's inside edge instead.
  slotTextInset: 9,
};

function hudScale() {
  return Math.min(1.8, canvas.clientHeight / HUD.reference);
}

function pushHudRect(x, y, width, height, item) {
  const k = hudScale();
  state.hudRects.push({ x: x * k, y: y * k, width: width * k, height: height * k, ...item });
}

function drawSprite(name, x, y, width, height) {
  ctx.drawImage(images[name], x, y, width, height);
}

function drawLevel(level, s, ox, oy) {
  drawSprite('roleLv', ox + ROLE.level.labelX * s, oy + ROLE.level.labelY * s, 36 * s, 34 * s);
  const digits = String(Math.max(0, Math.min(999, level))).split('');
  // The ccbi lays the three digits out 13 px apart, right of the 等级 label.
  digits.forEach((digit, index) => {
    const x = ox + (ROLE.level.digitX + index * 13) * s;
    drawSprite(`digit${digit}`, x, oy + ROLE.level.digitY * s, 22 * s, 25 * s);
  });
}

function drawRoleBoard(role) {
  const s = ROLE.width / ROLE.sourceWidth;
  const ox = HUD.pad;
  const oy = HUD.pad;

  drawSprite('roleHeader', ox, oy, ROLE.width, ROLE.height * s);

  // Portrait: the shipped trainer face clipped to the frame's opening.
  const faceX = ox + ROLE.face.x * s;
  const faceY = oy + ROLE.face.y * s;
  const radius = (ROLE.face.size / 2) * s;
  ctx.save();
  ctx.beginPath();
  ctx.arc(faceX, faceY, radius, 0, Math.PI * 2);
  ctx.clip();
  drawSprite(
    'roleFace',
    faceX - radius,
    faceY - radius,
    ROLE.face.size * s,
    ROLE.face.size * s
  );
  ctx.restore();
  const frame = ROLE.face.frame * s;
  drawSprite('roleFrame', faceX - frame / 2, faceY - frame / 2, frame, frame);

  // Name plate and the level digits.
  drawSprite(
    'roleName',
    ox + ROLE.name.x * s,
    oy + ROLE.name.y * s,
    ROLE.name.width * s,
    ROLE.name.height * s
  );
  ctx.save();
  ctx.fillStyle = '#eaf4ff';
  ctx.font = `700 ${Math.round(15 * s)}px system-ui, sans-serif`;
  ctx.textAlign = 'left';
  ctx.textBaseline = 'middle';
  ctx.fillText(
    fitText(role.name || 'Pika', ROLE.name.width * s - 30 * s),
    ox + ROLE.name.text * s,
    oy + (ROLE.name.y + ROLE.name.height / 2) * s
  );
  ctx.restore();
  drawLevel(role.level || 1, s, ox, oy);

  // Exp bar: the shipped track plus the orange fill clipped to the ratio. The
  // server sends accumulated exp without a level table, so the denominator is
  // still the client-side curve.
  const expNext = expForLevel(role.level || 1);
  const expRatio = expNext > 0 ? Math.min(1, (role.exp || 0) / expNext) : 0;
  drawSprite('roleExpBg', ox + ROLE.exp.x * s, oy + ROLE.exp.y * s, ROLE.exp.width * s, ROLE.exp.height * s);
  if (expRatio > 0) {
    ctx.save();
    ctx.beginPath();
    ctx.rect(
      ox + ROLE.exp.x * s,
      oy + ROLE.exp.y * s,
      ROLE.exp.width * s * expRatio,
      ROLE.exp.height * s
    );
    ctx.clip();
    drawSprite('roleExp', ox + ROLE.exp.x * s, oy + ROLE.exp.y * s, ROLE.exp.width * s, ROLE.exp.height * s);
    ctx.restore();
  }
  ctx.save();
  ctx.fillStyle = '#cfe6ff';
  ctx.font = `600 ${Math.round(11 * s)}px system-ui, sans-serif`;
  ctx.textAlign = 'left';
  ctx.textBaseline = 'middle';
  ctx.fillText(
    `${formatNumber(role.exp || 0)}/${formatNumber(expNext)}`,
    ox + ROLE.exp.text * s,
    oy + (ROLE.exp.y + ROLE.exp.height / 2) * s
  );
  ctx.restore();

  // Currency pills with the shipped coin, diamond and energy icons.
  for (const slot of ROLE.slots) {
    drawSprite(
      'roleSlot',
      ox + slot.x * s,
      oy + ROLE.slotY * s,
      ROLE.slotWidth * s,
      ROLE.slotHeight * s
    );
    // The ccbi's 40 px icon overflows its 35 px pill; the 50 px pic_1 glyphs do
    // the same at this size, so keep their own size instead of forcing 40.
    const icon = images[slot.icon].width * s;
    drawSprite(
      slot.icon,
      ox + (slot.x + ROLE.slotIconOffset) * s - icon / 2,
      oy + (ROLE.slotY + ROLE.slotHeight / 2) * s - icon / 2,
      icon,
      icon
    );
    ctx.save();
    ctx.fillStyle = '#f2f7f4';
    ctx.font = `600 ${Math.round(11 * s)}px system-ui, sans-serif`;
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    ctx.fillText(
      formatNumber(role[slot.label] || 0),
      ox + (slot.x + ROLE.slotWidth - ROLE.slotTextInset) * s,
      oy + (ROLE.slotY + ROLE.slotHeight / 2) * s
    );
    ctx.restore();
  }
}

function drawHud() {
  state.hudRects = [];
  const k = hudScale();
  const role = session.role || {};
  ctx.save();
  ctx.scale(k, k);
  drawRoleBoard(role);
  drawFunctionRow();
  ctx.restore();

  if (state.dialog === 'exit') {
    drawExitDialog();
  }

  if (state.toast && performance.now() < state.toastUntil) {
    ctx.fillStyle = 'rgba(8, 20, 18, 0.78)';
    const text = state.toast;
    ctx.font = '600 14px system-ui, sans-serif';
    const textWidth = ctx.measureText(text).width;
    const boxWidth = textWidth + 36;
    const boxX = canvas.clientWidth / 2 - boxWidth / 2;
    const boxY = canvas.clientHeight - 90;
    ctx.beginPath();
    ctx.roundRect(boxX, boxY, boxWidth, 36, 10);
    ctx.fill();
    ctx.fillStyle = '#f2f7f4';
    ctx.textAlign = 'center';
    ctx.fillText(text, canvas.clientWidth / 2, boxY + 23);
  }
}

// The castle buttons in one right-aligned row, bottom edges on the role board's
// bottom line. Each icon keeps its ccbi scale, so the row has the uneven heights
// the original column has.
function drawFunctionRow() {
  const roleBottom = HUD.pad + ROLE.height * (ROLE.width / ROLE.sourceWidth);
  const width = canvas.clientWidth / hudScale();
  const gap = 10;
  const sizes = HUD_BUTTONS.map((button) => {
    const image = images[button.icon];
    return { width: image.width * button.scale, height: image.height * button.scale };
  });
  const total = sizes.reduce((sum, size) => sum + size.width, 0) + gap * (sizes.length - 1);
  let x = width - HUD.pad - total;
  HUD_BUTTONS.forEach((button, index) => {
    const size = sizes[index];
    const y = roleBottom - size.height;
    drawSprite(button.icon, x, y, size.width, size.height);
    pushHudRect(x, y, size.width, size.height, { title: button.title, action: button.action });
    x += size.width + gap;
  });
}

function drawButtonRect(x, y, width, height, label, primary) {
  ctx.fillStyle = primary ? 'rgba(244, 212, 124, 0.92)' : 'rgba(255, 255, 255, 0.12)';
  ctx.beginPath();
  ctx.roundRect(x, y, width, height, 10);
  ctx.fill();
  ctx.fillStyle = primary ? '#1c2a22' : '#e8f4ee';
  ctx.font = '600 14px system-ui, sans-serif';
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';
  ctx.fillText(label, x + width / 2, y + height / 2 + 1);
  ctx.textBaseline = 'alphabetic';
}

function drawExitDialog() {
  const width = canvas.clientWidth;
  const height = canvas.clientHeight;
  ctx.fillStyle = 'rgba(0, 0, 0, 0.55)';
  ctx.fillRect(0, 0, width, height);

  const boxWidth = 340;
  const boxHeight = 176;
  const x = (width - boxWidth) / 2;
  const y = (height - boxHeight) / 2;
  ctx.fillStyle = 'rgba(10, 24, 20, 0.96)';
  ctx.beginPath();
  ctx.roundRect(x, y, boxWidth, boxHeight, 16);
  ctx.fill();
  ctx.strokeStyle = 'rgba(240, 248, 244, 0.18)';
  ctx.lineWidth = 1;
  ctx.stroke();

  ctx.fillStyle = '#f2f7f4';
  ctx.font = '700 17px system-ui, sans-serif';
  ctx.textAlign = 'center';
  ctx.fillText('退出游戏', x + boxWidth / 2, y + 44);
  ctx.fillStyle = '#9fb7ad';
  ctx.font = '500 13px system-ui, sans-serif';
  ctx.fillText('确定要退出当前账号吗？', x + boxWidth / 2, y + 74);

  state.dialogRects = [
    { x: x + 40, y: y + 110, width: 110, height: 42, action: 'cancel' },
    { x: x + boxWidth - 150, y: y + 110, width: 110, height: 42, action: 'exit' },
  ];
  drawButtonRect(x + 40, y + 110, 110, 42, '取消', false);
  drawButtonRect(x + boxWidth - 150, y + 110, 110, 42, '退出', true);
}

function drawLoggedOut() {
  const width = canvas.clientWidth;
  const height = canvas.clientHeight;
  ctx.fillStyle = '#061412';
  ctx.fillRect(0, 0, width, height);

  ctx.fillStyle = '#f2f7f4';
  ctx.font = '700 26px system-ui, sans-serif';
  ctx.textAlign = 'center';
  ctx.fillText('已退出登录', width / 2, height / 2 - 20);
  ctx.fillStyle = '#6f8b80';
  ctx.font = '500 13px system-ui, sans-serif';
  ctx.fillText('感谢游玩', width / 2, height / 2 + 8);

  const buttonWidth = 140;
  const buttonHeight = 44;
  const bx = width / 2 - buttonWidth / 2;
  const by = height / 2 + 36;
  drawButtonRect(bx, by, buttonWidth, buttonHeight, '重新进入', true);
  state.loginRects = [{ x: bx, y: by, width: buttonWidth, height: buttonHeight }];
}


function render() {
  const width = canvas.clientWidth;
  const height = canvas.clientHeight;
  if (state.loggedOut) {
    drawLoggedOut();
    rafId = requestAnimationFrame(frame);
    return;
  }
  ctx.clearRect(0, 0, width, height);


  const sky = ctx.createLinearGradient(0, 0, 0, height);
  sky.addColorStop(0, '#0a2a26');
  sky.addColorStop(1, '#061413');
  ctx.fillStyle = sky;
  ctx.fillRect(0, 0, width, height);

  // A few slow light motes over the island.
  ctx.save();
  ctx.globalCompositeOperation = 'lighter';
  for (let i = 0; i < 18; ++i) {
    const phase = state.time * 0.25 + i * 1.7;
    const x = (0.1 + 0.8 * ((Math.sin(phase) + 1) / 2)) * width;
    const y = (0.15 + 0.7 * ((Math.cos(phase * 0.8) + 1) / 2)) * height;
    const radius = (1.5 + (i % 3)) * state.scale * 2;
    const glow = ctx.createRadialGradient(x, y, 0, x, y, radius * 4);
    glow.addColorStop(0, 'rgba(190, 255, 210, 0.3)');
    glow.addColorStop(1, 'rgba(190, 255, 210, 0)');
    ctx.fillStyle = glow;
    ctx.fillRect(x - radius * 4, y - radius * 4, radius * 8, radius * 8);
  }
  ctx.restore();

  ctx.save();
  ctx.scale(state.scale, state.scale);
  drawBackground();

  for (const building of HOME.buildings) {
    building.screenX = buildingX(building);
  }
  const ordered = [...HOME.buildings].sort((a, b) => b.y - a.y);
  for (const building of ordered) drawBuilding(building, state.hovered === building);
  ctx.restore();

  drawHud();
  rafId = requestAnimationFrame(frame);
}

let rafId = 0;
let last = performance.now();
function frame(now) {
  const dt = Math.min(0.05, (now - last) / 1000);
  last = now;
  state.time += dt;
  render();
}

canvas.addEventListener('pointermove', (event) => {
  state.hovered = hitTest(event.clientX, event.clientY);
  canvas.style.cursor = state.hovered ? 'pointer' : 'default';
});

canvas.addEventListener('pointerdown', (event) => {
  if (state.loggedOut) {
    for (const rect of state.loginRects) {
      if (
        event.clientX >= rect.x &&
        event.clientX <= rect.x + rect.width &&
        event.clientY >= rect.y &&
        event.clientY <= rect.y + rect.height
      ) {
        sessionStorage.removeItem('pika.token');
        location.hash = '';
        location.reload();
      }
    }
    return;
  }

  if (state.dialog === 'exit') {
    for (const rect of state.dialogRects) {
      if (
        event.clientX >= rect.x &&
        event.clientX <= rect.x + rect.width &&
        event.clientY >= rect.y &&
        event.clientY <= rect.y + rect.height
      ) {
        if (rect.action === 'exit') {
          state.loggedOut = true;
          state.dialog = null;
        } else {
          state.dialog = null;
        }
        return;
      }
    }
    return;
  }

  for (const rect of state.hudRects || []) {
    if (
      event.clientX >= rect.x &&
      event.clientX <= rect.x + rect.width &&
      event.clientY >= rect.y &&
      event.clientY <= rect.y + rect.height
    ) {
      if (rect.action === 'exit') {
        state.dialog = 'exit';
      } else if (rect.action === 'passwd') {
        openPasswdDialog();
      } else {
        state.toast = rect.title;
        state.toastUntil = performance.now() + 1400;
      }
      return;
    }
  }
  const building = hitTest(event.clientX, event.clientY);
  if (!building) return;
  state.hovered = building;
  state.toast = `${building.title}`;
  state.toastUntil = performance.now() + 1400;
});

window.addEventListener('resize', resize);

const ready = Promise.all(Object.entries(ASSETS).map(async ([key, src]) => {
  images[key] = await loadImage(src);
})).catch((error) => {
  console.error(error);
});

let started = false;

export function startHome() {
  return ready.then(() => {
    if (started) return;
    started = true;
    state.loggedOut = false;
    resize();
    rafId = requestAnimationFrame(frame);
  });
}

// Leaving the town (kick, passwd change, logout) must stop the loop; the
// login screen owns the page again until the next startHome.
export function stopHome() {
  started = false;
  if (rafId) cancelAnimationFrame(rafId);
  rafId = 0;
}
