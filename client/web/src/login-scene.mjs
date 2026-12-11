// Login scene: the sprites gui_login_main.ccbi stacks behind the login window
// (stars, clouds, floating crystals, orb, light column, rays, earth), laid out
// for a landscape window instead of the original 640 x 1222.5 portrait design.
// Every sprite comes from the APK atlases; nothing here is redrawn.
//
// The original ccbi coordinates are noted next to each entry so the layout can
// be checked against gui_login_main.json.

const DESIGN = { width: 1920, height: 720 };

const PATHS = {
  glow: './assets/login/glow.png', // ui_login_00/ui_login_bg (full-screen column)
  stars: './assets/login/scene/stars.png', // ui_login_06/ui_login_bg_08 (efc_login_xingkong)
  cloudFar: './assets/login/scene/cloud_far.png', // ui_login_02/ui_login_bg_02
  cloudMid: './assets/login/scene/cloud_mid.png', // ui_login_02/ui_login_bg_01
  cloudNear: './assets/login/scene/cloud_near.png', // ui_login_02/ui_login_bg_00
  crystalLeft: './assets/login/scene/crystal_left.png', // ui_login_01/ui_login_bg_04
  crystalRight: './assets/login/scene/crystal_right.png', // ui_login_01/ui_login_bg_03
  orb: './assets/login/scene/orb.png', // ui_login_03/ui_login_bg_05
  rays: './assets/login/scene/rays.png', // frm_15_1/eff_gt_01
  halo: './assets/login/scene/halo.png', // frm_14/eff_pm_guangyun_02
  spark: './assets/login/scene/spark.png', // frm_25/eff_guangyun
  earth: './assets/login/scene/earth.png', // pic_login_2/pic_login_bg_bottom (dimmed)
  particleStar: './assets/login/scene/particle_star.png', // resources-iphonehd/ptc_star_3
  particleSmoke: './assets/login/scene/particle_smoke.png', // resources-iphonehd/ptc_yanwu
  shardL: [
    './assets/login/scene/shard_l0.png',
    './assets/login/scene/shard_l1.png',
    './assets/login/scene/shard_l2.png',
    './assets/login/scene/shard_l3.png',
    './assets/login/scene/shard_l4.png',
    './assets/login/scene/shard_l5.png',
    './assets/login/scene/shard_l6.png',
  ],
  shardR: [
    './assets/login/scene/shard_r0.png',
    './assets/login/scene/shard_r1.png',
    './assets/login/scene/shard_r2.png',
    './assets/login/scene/shard_r3.png',
    './assets/login/scene/shard_r4.png',
    './assets/login/scene/shard_r5.png',
    './assets/login/scene/shard_r6.png',
  ],
};

// Shards hold the original offsets relative to their crystal (ccbi children of
// ui_login_bg_04 / ui_login_bg_03); the pair is scaled and moved as a unit.
const CRYSTAL_LEFT = { x: 118, y: 468, scale: 0.52, rot: -0.08 };
const CRYSTAL_RIGHT = { x: 1786, y: 430, scale: 0.6, rot: 0.1 };
const SHARD_LAYOUT = [
  { x: -62, y: 28, rot: -12, scale: 0.9 },
  { x: 14, y: 96, rot: 8, scale: 0.7 },
  { x: -34, y: -18, rot: 24, scale: 0.8 },
  { x: 42, y: 62, rot: -20, scale: 0.6 },
  { x: -8, y: 128, rot: 6, scale: 0.5 },
  { x: 30, y: -6, rot: -8, scale: 0.7 },
  { x: -48, y: 74, rot: 16, scale: 0.55 },
];

const images = new Map();
const canvas = document.getElementById('login-stage');
const ctx = canvas ? canvas.getContext('2d') : null;

let running = false;
let started = 0;
let raf = 0;
let last = 0;
let viewport = { scale: 1, offsetX: 0, offsetY: 0 };

// The ccbi carries its particle systems inline, so these are the values of the
// CCParticleSystemQuad nodes in gui_login_main.json, re-placed for the
// landscape scene:
//   stars  <- /6/2/0 (emitterMode 0, texture ptc_star_3.png, rate 40, life 2,
//             startSize 10, speed 80 +/- 40, angle -50, gravity (0, 30)). The
//             ccbi splits this over three emitters; one box across the sky
//             keeps the same density in landscape.
//   smoke  <- /8/6/6 (texture ptc_yanwu.png, rate 1, life 20, startSize 300,
//             speed 60 +/- 20, angle 180, totalParticles 25).
const EMITTERS = [
  {
    texture: 'particleStar',
    additive: true,
    origin: [960, 300],
    posVar: [1560, 430],
    rate: 40,
    total: 250,
    life: 2,
    lifeVar: 0,
    startSize: 10,
    endSize: 0,
    speed: 80,
    speedVar: 40,
    angle: -50,
    angleVar: 0,
    gravityY: 30,
    alpha: 0.9,
  },
  {
    texture: 'particleSmoke',
    additive: true,
    origin: [1500, 596],
    posVar: [760, 150],
    rate: 1,
    total: 25,
    life: 20,
    lifeVar: 0.25,
    startSize: 300,
    endSize: 300,
    speed: 60,
    speedVar: 20,
    angle: 180,
    angleVar: 0,
    gravityY: 0,
    alpha: 0.5,
  },
];

const particles = EMITTERS.map((emitter) => ({ emitter, pool: [], emit: 0 }));

function load(name, src) {
  return new Promise((resolve) => {
    const img = new Image();
    img.onload = () => {
      images.set(name, img);
      resolve();
    };
    img.onerror = () => resolve();
    img.src = src;
  });
}

function loadAll() {
  const jobs = [];
  for (const [name, src] of Object.entries(PATHS)) {
    if (Array.isArray(src)) {
      src.forEach((item, index) => jobs.push(load(name + index, item)));
    } else {
      jobs.push(load(name, src));
    }
  }
  return Promise.all(jobs);
}

function resize() {
  if (!canvas) return;
  const dpr = Math.min(window.devicePixelRatio || 1, 2);
  const width = canvas.clientWidth || window.innerWidth;
  const height = canvas.clientHeight || window.innerHeight;
  canvas.width = Math.round(width * dpr);
  canvas.height = Math.round(height * dpr);
  // Keep the 1920 x 720 design space; wider windows get the scene centered
  // instead of stretching it.
  const scale = (height / DESIGN.height) * dpr;
  viewport = {
    scale,
    offsetX: ((width * dpr) - DESIGN.width * scale) / 2,
    offsetY: 0,
  };
}

function drawImageAt(name, x, y, options = {}) {
  const img = images.get(name);
  if (!img) return;
  const { scale = 1, rotation = 0, alpha = 1, anchorX = 0.5, anchorY = 0.5, additive = false } = options;
  ctx.save();
  ctx.globalAlpha = alpha;
  if (additive) ctx.globalCompositeOperation = 'lighter';
  ctx.translate(x, y);
  if (rotation) ctx.rotate(rotation);
  const w = img.width * scale;
  const h = img.height * scale;
  ctx.drawImage(img, -w * anchorX, -h * anchorY, w, h);
  ctx.restore();
}

function drawSky(time) {
  const gradient = ctx.createRadialGradient(960, 240, 60, 960, 240, 1200);
  gradient.addColorStop(0, '#4b3d93');
  gradient.addColorStop(0.45, '#2a2358');
  gradient.addColorStop(1, '#070a1e');
  ctx.fillStyle = gradient;
  ctx.fillRect(-400, -400, DESIGN.width + 800, DESIGN.height + 800);

  // The light column is the full-screen plate from ui_login_00.
  drawImageAt('glow', 960, 320, { scale: 2.5, alpha: 0.55, additive: true });

  // Stars drift slowly behind everything else.
  const starDrift = Math.sin(time * 0.00004) * 30;
  drawImageAt('stars', 960 + starDrift, 330, { scale: 2.1, alpha: 0.5, rotation: time * 0.000006 });
}

function drawClouds(time) {
  const drift = Math.sin(time * 0.00012) * 60;
  const drift2 = Math.sin(time * 0.00009 + 1.7) * 80;
  drawImageAt('cloudFar', 900 + drift, 660, { scale: 1.9, alpha: 0.45, anchorY: 0.5 });
  drawImageAt('cloudMid', 1180 - drift2, 700, { scale: 1.5, alpha: 0.5, anchorY: 0.5 });
  drawImageAt('cloudNear', 420 + drift2 * 0.6, 748, { scale: 1.7, alpha: 0.55, anchorY: 0.5 });
}

function drawCrystals(time) {
  const float = Math.sin(time * 0.00065) * 9;
  const float2 = Math.sin(time * 0.00052 + 2.1) * 11;

  // Left cluster: ui_login_bg_04 sits on the left of the portrait screen.
  const left = CRYSTAL_LEFT;
  drawImageAt('crystalLeft', left.x, left.y + float, { scale: left.scale, rotation: left.rot });
  SHARD_LAYOUT.forEach((shard, index) => {
    const bob = Math.sin(time * 0.0009 + index * 1.3) * 4;
    drawImageAt('shardL' + index, left.x + shard.x * left.scale, left.y + float + shard.y * left.scale + bob, {
      scale: left.scale * shard.scale,
      rotation: shard.rot * 0.0175 + Math.sin(time * 0.0007 + index) * 0.03,
      alpha: 0.9,
    });
  });

  // Right cluster: ui_login_bg_03, mirrored for the landscape layout.
  const right = CRYSTAL_RIGHT;
  drawImageAt('crystalRight', right.x, right.y + float2, { scale: right.scale, rotation: right.rot });
  SHARD_LAYOUT.forEach((shard, index) => {
    const bob = Math.sin(time * 0.0008 + index * 1.7) * 5;
    drawImageAt('shardR' + index, right.x - shard.x * right.scale, right.y + float2 + shard.y * right.scale + bob, {
      scale: right.scale * shard.scale,
      rotation: -shard.rot * 0.0175 + Math.sin(time * 0.0006 + index) * 0.04,
      alpha: 0.85,
    });
  });
}

function drawGlow(time) {
  const breathe = 1 + Math.sin(time * 0.0011) * 0.05;
  // ui_login_bg_05 orb sits above the logo in the portrait design.
  drawImageAt('orb', 960, 150, { scale: 0.85 * breathe, alpha: 0.5, additive: true });
  drawImageAt('halo', 960, 140, { scale: 4.2 * breathe, alpha: 0.3, additive: true });

  // The ccbi fans eleven eff_gt_01 sprites around the logo; redraw that fan.
  for (let i = 0; i < 12; i += 1) {
    const angle = (i / 12) * Math.PI * 2 + time * 0.00006;
    drawImageAt('rays', 960, 140, {
      scale: 4.2,
      rotation: angle,
      alpha: 0.1,
      anchorY: 0.02,
      additive: true,
    });
  }

  const flicker = 0.35 + Math.sin(time * 0.002) * 0.18;
  drawImageAt('spark', 960, 140, { scale: 1.4, alpha: flicker, additive: true });
}

function drawEarth() {
  // pic_login_bg_bottom, kept along the bottom as in gui_login_main's z=8 node.
  drawImageAt('earth', 960, 498, { scale: 2.75, anchorY: 0, alpha: 0.95 });
}

function spawn(emitter, pool) {
  const rand = (spread) => (Math.random() - 0.5) * spread;
  const angle = (emitter.angle + rand(emitter.angleVar)) * (Math.PI / 180);
  const speed = emitter.speed + rand(emitter.speedVar);
  const life = emitter.life + Math.random() * emitter.lifeVar;
  pool.push({
    x: emitter.origin[0] + rand(emitter.posVar[0]),
    y: emitter.origin[1] + rand(emitter.posVar[1]),
    vx: Math.cos(angle) * speed,
    vy: -Math.sin(angle) * speed,
    life,
    ttl: life,
    size: emitter.startSize,
  });
}

// Particle positions are in the same 1920 x 720 design space as the sprites, so
// the scene transform already handles the window size.
function updateParticles(dt) {
  for (const entry of particles) {
    const { emitter, pool } = entry;
    if (pool.length < emitter.total) {
      entry.emit += emitter.rate * dt;
      while (entry.emit >= 1 && pool.length < emitter.total) {
        entry.emit -= 1;
        spawn(emitter, pool);
      }
    }
    for (let i = pool.length - 1; i >= 0; --i) {
      const particle = pool[i];
      particle.ttl -= dt;
      if (particle.ttl <= 0) {
        pool.splice(i, 1);
        continue;
      }
      particle.vy += emitter.gravityY * dt;
      particle.x += particle.vx * dt;
      particle.y += particle.vy * dt;
      const progress = 1 - particle.ttl / particle.life;
      particle.size = emitter.startSize + (emitter.endSize - emitter.startSize) * progress;
    }
  }
}

function drawParticles() {
  for (const { emitter, pool } of particles) {
    const image = images.get(emitter.texture);
    if (!image) continue;
    ctx.save();
    ctx.globalCompositeOperation = emitter.additive ? 'lighter' : 'source-over';
    for (const particle of pool) {
      const progress = 1 - particle.ttl / particle.life;
      // The ccbi fades in over 10% of the life and out to black over the rest.
      const fade = Math.min(1, progress / 0.1) * (1 - progress) ** 1.4;
      const size = Math.max(0.5, particle.size);
      ctx.globalAlpha = emitter.alpha * fade;
      ctx.drawImage(image, particle.x - size / 2, particle.y - size / 2, size, size);
    }
    ctx.restore();
  }
}

function frame(now) {
  if (!running) return;
  if (!started) {
    started = now;
    last = now;
  }
  const time = now - started;
  const dt = Math.min(0.05, (now - last) / 1000);
  last = now;

  ctx.setTransform(1, 0, 0, 1, 0, 0);
  ctx.clearRect(0, 0, canvas.width, canvas.height);
  ctx.setTransform(viewport.scale, 0, 0, viewport.scale, viewport.offsetX, viewport.offsetY);

  drawSky(time);
  drawEarth();
  updateParticles(dt);
  drawParticles();
  drawClouds(time);
  drawGlow(time);
  drawCrystals(time);

  raf = requestAnimationFrame(frame);
}

export function startLoginScene() {
  if (!canvas || running) return;
  running = true;
  resize();
  loadAll().then(() => {
    if (!running) return;
    started = 0;
    last = 0;
    for (const entry of particles) entry.pool.length = 0;
    raf = requestAnimationFrame(frame);
  });
}

export function stopLoginScene() {
  running = false;
  cancelAnimationFrame(raf);
}

if (canvas) {
  window.addEventListener('resize', resize);
}
