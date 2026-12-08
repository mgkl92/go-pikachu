// Login and registration screen. Opens one WebSocket to the game server, runs
// the 0x7E01 login / 0x7E11+0x7E13 registration exchange, then hands the window
// over to the home-town renderer.

import { Connection } from './net.mjs';

const els = {
  login: document.getElementById('login'),
  server: document.getElementById('server'),
  viewLogin: document.getElementById('view-login'),
  viewRegister: document.getElementById('view-register'),
  email: document.getElementById('email'),
  passwd: document.getElementById('passwd'),
  doLogin: document.getElementById('do-login'),
  toRegister: document.getElementById('to-register'),
  toLogin: document.getElementById('to-login'),
  regEmail: document.getElementById('reg-email'),
  regCode: document.getElementById('reg-code'),
  regPasswd: document.getElementById('reg-passwd'),
  fieldCode: document.getElementById('field-code'),
  fieldPasswd: document.getElementById('field-passwd'),
  doRequest: document.getElementById('do-request'),
  doVerify: document.getElementById('do-verify'),
  status: document.getElementById('status'),
};

let connection = null;

function setStatus(text, ok = false) {
  els.status.textContent = text;
  els.status.className = ok ? 'ok' : '';
}

function busy(flag) {
  for (const button of [els.doLogin, els.doRequest, els.doVerify]) {
    button.disabled = flag;
  }
}

async function connect() {
  if (connection && !connection.closed) return connection;
  const url = els.server.value.trim();
  if (!url) throw new Error('请输入服务器地址');
  connection = new Connection(url);
  await connection.open();
  connection.onKick = () => {
    setStatus('账号已在其他地方登录');
    document.getElementById('login').classList.remove('hidden');
  };
  return connection;
}

async function enterHome() {
  els.login.classList.add('hidden');
  location.hash = '#home';
  const { startHome } = await import('./home.mjs');
  await startHome();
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
    const net = await connect();
    const result = await net.login(email, passwd);
    sessionStorage.setItem('pika.token', result.token);
    sessionStorage.setItem('pika.email', email);
    setStatus('', true);
    await enterHome();
  } catch (error) {
    setStatus(error.message);
  } finally {
    busy(false);
  }
});

els.passwd.addEventListener('keydown', (event) => {
  if (event.key === 'Enter') els.doLogin.click();
});

els.toRegister.addEventListener('click', () => {
  els.viewLogin.hidden = true;
  els.viewRegister.hidden = false;
  els.regEmail.value = els.email.value;
  setStatus('');
});

els.toLogin.addEventListener('click', () => {
  els.viewRegister.hidden = true;
  els.viewLogin.hidden = false;
  els.fieldCode.hidden = true;
  els.fieldPasswd.hidden = true;
  els.doVerify.hidden = true;
  els.doRequest.hidden = false;
  setStatus('');
});

els.doRequest.addEventListener('click', async () => {
  const email = els.regEmail.value.trim();
  if (!email) {
    setStatus('请输入邮箱');
    return;
  }
  busy(true);
  setStatus('发送中…', true);
  try {
    const net = await connect();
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
    const net = await connect();
    const result = await net.registerVerify(email, code, passwd);
    sessionStorage.setItem('pika.token', result.token);
    sessionStorage.setItem('pika.email', email);
    await enterHome();
  } catch (error) {
    setStatus(error.message);
  } finally {
    busy(false);
  }
});

els.regPasswd.addEventListener('keydown', (event) => {
  if (event.key === 'Enter') els.doVerify.click();
});

if (location.hash === '#home') {
  els.login.classList.add('hidden');
  import('./home.mjs').then(({ startHome }) => startHome());
}
