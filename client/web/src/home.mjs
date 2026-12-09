// Home town: the floating island from pic_home_bg with the buildings placed at
// the coordinates recorded in obj_home_state1.ccbi. The original design is a
// 640 x 1222.5 portrait screen; here the same sprites are laid out for a
// landscape window, with the top-bar entries from gui_main_castle in one row.
//
// Every number in the HUD comes from the role the server returned for 0x8001.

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
  avatar: './assets/hud/avatar.png',
  mail: './assets/hud/mail.png',
  friend: './assets/hud/friend.png',
  notice: './assets/hud/notice.png',
  grimoire: './assets/hud/grimoire.png',
  growth: './assets/hud/growth.png',
  title: './assets/hud/title.png',
  energy: './assets/hud/energy.png',
  mirage: './assets/hud/mirage.png',
  rank: './assets/hud/rank.png',
  union: './assets/hud/union.png',
  shop: './assets/hud/shop.png',
  activity: './assets/hud/activity.png',
  coin: './assets/hud/coin.png',
  diamond: './assets/hud/diamond.png',
  settings: './assets/hud/settings.png',
  quit: './assets/hud/quit.png',
};

// Top-bar entries shipped in gui_main_castle (mail, friends, notice, grimoire,
// growth plan, title, energy, mirage, ranking, union, shop, activity, settings),
// plus a quit button for the one action the APK row does not ship.
const HUD_BUTTONS = [
  { icon: 'mail', title: '邮件' },
  { icon: 'friend', title: '好友' },
  { icon: 'notice', title: '公告' },
  { icon: 'grimoire', title: '宝典' },
  { icon: 'growth', title: '成长计划' },
  { icon: 'title', title: '称号' },
  { icon: 'energy', title: '体力' },
  { icon: 'mirage', title: '幻境' },
  { icon: 'rank', title: '排行' },
  { icon: 'union', title: '联盟' },
  { icon: 'shop', title: '商店' },
  { icon: 'activity', title: '活动' },
  // The gear sprite carries the 探索设置 caption from gui_main_castle, and the
  // red close button is btn_close_10 from btn_1.
  { icon: 'settings', title: '探索设置', action: 'passwd' },
  { icon: 'quit', title: '退出', action: 'exit' },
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

function drawHud() {
  const width = canvas.clientWidth;
  const pad = 8;
  const hudWidth = 300;
  const barHeight = 84;
  state.hudRects = [];

  // Every value below was read from the role the server returned for 0x8001.
  const role = session.role || {};
  const level = role.level || 1;
  const exp = role.exp || 0;
  const gold = role.gold || 0;
  const diamond = role.diamond || 0;
  const energy = role.energy || 0;

  ctx.fillStyle = 'rgba(5, 16, 14, 0.72)';
  ctx.beginPath();
  ctx.roundRect(pad, pad, hudWidth, barHeight, 16);
  ctx.fill();

  const radius = 22;
  const avatarX = pad + 12 + radius;
  const avatarY = pad + barHeight / 2 - 4;
  ctx.save();
  ctx.beginPath();
  ctx.arc(avatarX, avatarY, radius, 0, Math.PI * 2);
  ctx.clip();
  const crop = Math.min(images.avatar.width, images.avatar.height);
  ctx.drawImage(
    images.avatar,
    (images.avatar.width - crop) / 2,
    (images.avatar.height - crop) / 2,
    crop,
    crop,
    avatarX - radius,
    avatarY - radius,
    radius * 2,
    radius * 2
  );
  ctx.restore();
  ctx.strokeStyle = 'rgba(240, 248, 244, 0.55)';
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.arc(avatarX, avatarY, radius, 0, Math.PI * 2);
  ctx.stroke();

  const textX = avatarX + radius + 12;
  ctx.font = '700 18px system-ui, sans-serif';
  const name = fitText(role.name || 'Pika', 96);
  const levelX = textX + ctx.measureText(name).width + 8;
  ctx.fillStyle = '#f2f7f4';
  ctx.textAlign = 'left';
  ctx.textBaseline = 'alphabetic';
  ctx.fillText(name, textX, pad + 28);
  ctx.font = '500 12px system-ui, sans-serif';
  ctx.fillStyle = '#9fb7ad';
  ctx.fillText(`Lv ${level}`, levelX, pad + 28);

  // Experience bar. The server sends the accumulated exp without a level
  // table, so the denominator is a client-side curve until it owns one.
  const expX = textX;
  const expY = pad + 36;
  const expWidth = 112;
  const expHeight = 8;
  const expNext = expForLevel(level);
  const expRatio = expNext > 0 ? Math.min(1, exp / expNext) : 0;
  ctx.fillStyle = 'rgba(255, 255, 255, 0.14)';
  ctx.beginPath();
  ctx.roundRect(expX, expY, expWidth, expHeight, 4);
  ctx.fill();
  if (expRatio > 0) {
    ctx.fillStyle = '#f4d47c';
    ctx.beginPath();
    ctx.roundRect(expX, expY, expWidth * expRatio, expHeight, 4);
    ctx.fill();
  }
  ctx.strokeStyle = 'rgba(244, 212, 124, 0.45)';
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.roundRect(expX + 0.5, expY + 0.5, expWidth - 1, expHeight - 1, 4);
  ctx.stroke();
  ctx.fillStyle = '#7f9b90';
  ctx.font = '500 10px system-ui, sans-serif';
  ctx.fillText(`${formatNumber(exp)} / ${formatNumber(expNext)}`, expX, expY + 21);

  // Currency rows with shipped icons.
  const iconX = expX + expWidth + 18;
  const iconSize = 22;
  const valueX = iconX + iconSize + 8;
  const drawCurrency = (icon, value, rowY) => {
    ctx.drawImage(images[icon], iconX, rowY, iconSize, iconSize);
    ctx.fillStyle = '#f2f7f4';
    ctx.font = '600 14px system-ui, sans-serif';
    ctx.textAlign = 'left';
    ctx.fillText(value, valueX, rowY + iconSize - 5);
  };

  drawCurrency('coin', formatNumber(gold), pad + 8);
  drawCurrency('diamond', formatNumber(diamond), pad + 32);
  drawCurrency('energy', formatNumber(energy), pad + 56);

  // The panel sits on the left and the icon group is right aligned: fixed
  // icon spacing, group flush with the right edge, and the icons shrink only
  // when the window is too narrow for the group.
  const gap = 6;
  const available = width - pad * 2 - hudWidth - 8;
  let size = 78;
  let total = size * HUD_BUTTONS.length + gap * (HUD_BUTTONS.length - 1);
  if (total > available) {
    size = Math.max(40, (available - gap * (HUD_BUTTONS.length - 1)) / HUD_BUTTONS.length);
    total = size * HUD_BUTTONS.length + gap * (HUD_BUTTONS.length - 1);
  }
  const startX = width - pad - total;
  const rowY = pad + (barHeight - size) / 2;
  let x = startX;
  for (const button of HUD_BUTTONS) {
    ctx.fillStyle = 'rgba(6, 20, 18, 0.6)';
    ctx.beginPath();
    ctx.arc(x + size / 2, rowY + size / 2, size / 2, 0, Math.PI * 2);
    ctx.fill();
    ctx.strokeStyle = 'rgba(240, 248, 244, 0.25)';
    ctx.lineWidth = 1.5;
    ctx.stroke();

    const icon = images[button.icon];
    const iconSize = size * 0.85;
    ctx.drawImage(
      icon,
      x + (size - iconSize) / 2,
      rowY + (size - iconSize) / 2,
      iconSize,
      iconSize
    );
    state.hudRects.push({
      x,
      y: rowY,
      width: size,
      height: size,
      title: button.title,
      action: button.action,
    });
    x += size + gap;
  }

  if (state.dialog === 'exit') {
    drawExitDialog();
  }

  if (state.toast && performance.now() < state.toastUntil) {
    ctx.fillStyle = 'rgba(8, 20, 18, 0.78)';
    const text = state.toast;
    ctx.font = '600 14px system-ui, sans-serif';
    const textWidth = ctx.measureText(text).width;
    const boxWidth = textWidth + 36;
    const boxX = width / 2 - boxWidth / 2;
    const boxY = canvas.clientHeight - 90;
    ctx.beginPath();
    ctx.roundRect(boxX, boxY, boxWidth, 36, 10);
    ctx.fill();
    ctx.fillStyle = '#f2f7f4';
    ctx.textAlign = 'center';
    ctx.fillText(text, width / 2, boxY + 23);
  }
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
