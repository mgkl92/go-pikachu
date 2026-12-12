// Login, registration, passwd reset, and the hand-off into the home town.
//
// One WebSocket per page. A successful login or registration leaves the socket
// authenticated; the controller then asks the server for the zone list, selects
// a zone, and reads the role with 0x8001 before the home town renders.

import { session, connect, remember, clear } from './session.mjs?v=13';
import { startLoginScene, stopLoginScene } from './login-scene.mjs?v=13';

const els = {
  login: document.getElementById('login'),
  server: document.getElementById('server'),
  viewLogin: document.getElementById('view-login'),
  viewRegister: document.getElementById('view-register'),
  viewReset: document.getElementById('view-reset'),
  email: document.getElementById('email'),
  passwd: document.getElementById('passwd'),
  doLogin: document.getElementById('do-login'),
  tabs: [...document.querySelectorAll('.tab')],
  regEmail: document.getElementById('reg-email'),
  regCode: document.getElementById('reg-code'),
  regPasswd: document.getElementById('reg-passwd'),
  fieldCode: document.getElementById('field-code'),
  fieldPasswd: document.getElementById('field-passwd'),
  doRequest: document.getElementById('do-request'),
  doVerify: document.getElementById('do-verify'),
  resetEmail: document.getElementById('reset-email'),
  resetCode: document.getElementById('reset-code'),
  resetPasswd: document.getElementById('reset-passwd'),
  resetFieldCode: document.getElementById('reset-field-code'),
  resetFieldPasswd: document.getElementById('reset-field-passwd'),
  doReset: document.getElementById('do-reset'),
  doResetVerify: document.getElementById('do-reset-verify'),
  naming: document.getElementById('naming'),
  roleName: document.getElementById('role-name'),
  doCreate: document.getElementById('do-create'),
  cancelNaming: document.getElementById('cancel-naming'),
  namingStatus: document.getElementById('naming-status'),
  status: document.getElementById('status'),
};

const LAST_SERVER = 'pika.server';

// KickReason from server/src/wire/commands.h, plus 0 for a socket that closed
// without a reason.
const KICK_MESSAGE = {
  0: '连接已断开，请重新登录',
  1: '账号已在别处登录',
  2: '账号已在别处登录',
  3: '登录已过期，请重新登录',
  4: '登录已失效，请重新登录',
  6: '账号已被禁用',
};

let connection = null;

function setStatus(text, ok = false) {
  els.status.textContent = text;
  els.status.className = ok ? 'ok' : '';
}

function setNamingStatus(text) {
  els.namingStatus.textContent = text;
}

function busy(flag) {
  for (const button of [
    els.doLogin,
    els.doRequest,
    els.doVerify,
    els.doReset,
    els.doResetVerify,
  ]) {
    button.disabled = flag;
  }
}

function showView(name) {
  els.viewLogin.hidden = name !== 'login';
  els.viewRegister.hidden = name !== 'register';
  els.viewReset.hidden = name !== 'reset';
  for (const tab of els.tabs) tab.classList.toggle('active', tab.dataset.view === name);
  setStatus('');
}

// The three tabs mirror gui_login_login: one form per tab, and switching tabs
// puts that form back in its first step with the typed address carried over.
function resetTab(name) {
  if (name === 'register') {
    if (!els.regEmail.value.trim()) els.regEmail.value = els.email.value.trim();
    els.fieldCode.hidden = true;
    els.fieldPasswd.hidden = true;
    els.doVerify.hidden = true;
    els.doRequest.hidden = false;
  } else if (name === 'reset') {
    if (!els.resetEmail.value.trim()) els.resetEmail.value = els.email.value.trim();
    els.resetFieldCode.hidden = true;
    els.resetFieldPasswd.hidden = true;
    els.doReset.hidden = false;
    els.doResetVerify.hidden = true;
  }
  showView(name);
}

// The server field is the only place the endpoint is typed, so keep it across
// reloads; a resume after F5 needs the same socket target.
function serverUrl() {
  const url = els.server.value.trim();
  if (url) sessionStorage.setItem(LAST_SERVER, url);
  return url;
}

async function openConnection() {
  if (connection && !connection.closed) return connection;
  const url = serverUrl();
  if (!url) throw new Error('请输入服务器地址');
  connection = await connect(url);
  connection.onKick = (reason) => {
    clear();
    connection = null;
    leaveHome();
    setStatus(KICK_MESSAGE[reason] || KICK_MESSAGE[0]);
  };
  return connection;
}

function leaveHome() {
  els.login.classList.remove('hidden');
  startLoginScene();
  location.hash = '';
  els.naming.classList.add('hidden');
  document.getElementById('passwd-overlay').classList.add('hidden');
  import('./home.mjs?v=13').then(({ stopHome }) => stopHome());
}

// A role name is display-only on the server, but the client still needs one
// chooser. The email local part is only a suggestion the player can edit.
function askRoleName() {
  return new Promise((resolve, reject) => {
    els.naming.classList.remove('hidden');
    setNamingStatus('');
    const suggestion = (els.email.value.trim() || 'Pika').split('@')[0].slice(0, 16);
    els.roleName.value = suggestion;
    els.roleName.focus();
    els.roleName.select();

    const finish = () => {
      els.doCreate.removeEventListener('click', submit);
      els.cancelNaming.removeEventListener('click', cancel);
      els.roleName.removeEventListener('keydown', onKey);
      els.naming.classList.add('hidden');
    };
    const submit = () => {
      const name = els.roleName.value.trim();
      if (!name) {
        setNamingStatus('请输入角色名');
        return;
      }
      // The wire carries UTF-8 bytes, and the server caps the name at 32 of them.
      if (new TextEncoder().encode(name).length > 32) {
        setNamingStatus('角色名不能超过 32 字节');
        return;
      }
      finish();
      resolve(name);
    };
    const cancel = () => {
      finish();
      reject(Object.assign(new Error('已取消'), { cancelled: true }));
    };
    const onKey = (event) => {
      if (event.key === 'Enter') submit();
    };
    els.doCreate.addEventListener('click', submit);
    els.cancelNaming.addEventListener('click', cancel);
    els.roleName.addEventListener('keydown', onKey);
  });
}

// Login and registration both stop at an authenticated socket: zone select
// turns it into an in-game session, then 0x8001 supplies every HUD field.
async function enterGame() {
  const net = session.connection;
  try {
    const zones = await net.zoneList();
    const zone =
      zones.find((item) => item.active && item.hasRole) || zones.find((item) => item.active);
    if (!zone) throw new Error('没有可进入的区服');
    const selection = await net.zoneSelect(zone.id);
    if (!selection.hasRole) {
      // The naming form is an overlay; hide the login panel so it does not
      // show through the translucent panel.
      els.login.classList.add('hidden');
      await net.roleCreate(await askRoleName());
    }
    session.zoneId = zone.id;
    session.role = await net.roleInfo();
    session.buildings = (await net.homeInfo()).buildings;
  } catch (error) {
    // Do not leave an authenticated socket behind a failed hand-off.
    try {
      await net.logout();
    } catch {
      // The socket may already be gone; clearing the session is enough.
    }
    clear();
    connection = null;
    els.login.classList.remove('hidden');
    if (error.cancelled) return;
    throw error;
  }

  els.login.classList.add('hidden');
  stopLoginScene();
  location.hash = '#home';
  const { startHome } = await import('./home.mjs?v=13');
  await startHome();
}

async function signIn(email, passwd) {
  const net = await openConnection();
  const result = await net.login(email, passwd);
  remember(result);
  session.email = email;
  sessionStorage.setItem('pika.email', email);
  await enterGame();
}

els.doLogin.addEventListener('click', async () => {
  const email = els.email.value.trim();
  const passwd = els.passwd.value;
  if (!email || !passwd) {
    setStatus('请输入邮箱和密码');
    return;
  }
  busy(true);
  setStatus('登录中…', true);
  try {
    await signIn(email, passwd);
    setStatus('');
  } catch (error) {
    setStatus(error.message);
  } finally {
    busy(false);
  }
});

els.passwd.addEventListener('keydown', (event) => {
  if (event.key === 'Enter') els.doLogin.click();
});

for (const tab of els.tabs) {
  tab.addEventListener('click', () => resetTab(tab.dataset.view));
}

els.doRequest.addEventListener('click', async () => {
  const email = els.regEmail.value.trim();
  if (!email) {
    setStatus('请输入邮箱');
    return;
  }
  busy(true);
  setStatus('发送中…', true);
  try {
    const net = await openConnection();
    await net.registerRequest(email);
    els.fieldCode.hidden = false;
    els.fieldPasswd.hidden = false;
    els.doVerify.hidden = false;
    els.doRequest.hidden = true;
    setStatus('验证码已发送，请查收邮箱', true);
  } catch (error) {
    setStatus(error.message);
  } finally {
    busy(false);
  }
});

els.doVerify.addEventListener('click', async () => {
  const email = els.regEmail.value.trim();
  const code = els.regCode.value.trim();
  const passwd = els.regPasswd.value;
  if (!code || !passwd) {
    setStatus('请输入验证码和密码');
    return;
  }
  busy(true);
  setStatus('注册中…', true);
  try {
    const net = await openConnection();
    const result = await net.registerVerify(email, code, passwd);
    remember(result);
    session.email = email;
    sessionStorage.setItem('pika.email', email);
    await enterGame();
    setStatus('');
  } catch (error) {
    setStatus(error.message);
  } finally {
    busy(false);
  }
});

els.regPasswd.addEventListener('keydown', (event) => {
  if (event.key === 'Enter') els.doVerify.click();
});

// Reset request and verification both need an anonymous socket: 0x7E23 mails
// one code to a registered address, 0x7E25 swaps the passwd and revokes every
// token. An unknown address answers exactly like a known one.
els.doReset.addEventListener('click', async () => {
  const email = els.resetEmail.value.trim();
  if (!email) {
    setStatus('请输入邮箱');
    return;
  }
  busy(true);
  setStatus('发送中…', true);
  try {
    const net = await openConnection();
    await net.passwdResetRequest(email);
    els.resetFieldCode.hidden = false;
    els.resetFieldPasswd.hidden = false;
    els.doReset.hidden = true;
    els.doResetVerify.hidden = false;
    els.resetCode.focus();
    setStatus('验证码已发送，请查收邮箱', true);
  } catch (error) {
    setStatus(error.message);
  } finally {
    busy(false);
  }
});

els.doResetVerify.addEventListener('click', async () => {
  const email = els.resetEmail.value.trim();
  const code = els.resetCode.value.trim();
  const passwd = els.resetPasswd.value;
  if (!code || !passwd) {
    setStatus('请输入验证码和新密码');
    return;
  }
  busy(true);
  setStatus('重设中…', true);
  try {
    const net = await openConnection();
    await net.passwdResetVerify(email, code, passwd);
    // The server revoked every token of that account; the form starts over on
    // the login view with the new passwd still only in the player's head.
    els.resetCode.value = '';
    els.resetPasswd.value = '';
    els.resetFieldCode.hidden = true;
    els.resetFieldPasswd.hidden = true;
    els.doReset.hidden = false;
    els.doResetVerify.hidden = true;
    els.email.value = email;
    els.passwd.value = '';
    showView('login');
    setStatus('密码已重设，请用新密码登录', true);
    els.passwd.focus();
  } catch (error) {
    setStatus(error.message);
  } finally {
    busy(false);
  }
});

els.resetPasswd.addEventListener('keydown', (event) => {
  if (event.key === 'Enter') els.doResetVerify.click();
});

// A reload keeps the token but not the socket, so resume (0x7E03) rebuilds the
// session and the zone/role exchange runs again.
async function restore() {
  const token = sessionStorage.getItem('pika.token');
  const email = sessionStorage.getItem('pika.email');
  els.server.value = sessionStorage.getItem(LAST_SERVER) || els.server.value;
  if (email) els.email.value = email;
  if (!token) {
    location.hash = '';
    return;
  }

  els.naming.classList.add('hidden');
  setStatus('恢复会话…', true);
  try {
    const net = await openConnection();
    const result = await net.resume(token);
    remember(result);
    session.email = email || '';
    await enterGame();
    setStatus('');
  } catch {
    clear();
    connection = null;
    els.server.value = sessionStorage.getItem(LAST_SERVER) || els.server.value;
    location.hash = '';
    els.login.classList.remove('hidden');
    startLoginScene();
    setStatus('登录已失效，请重新登录');
  }
}

els.server.value = sessionStorage.getItem(LAST_SERVER) || els.server.value;
els.email.value = sessionStorage.getItem('pika.email') || els.email.value;
if (location.hash === '#home') {
  restore();
} else {
  startLoginScene();
}
