// Passwd change (0x7E21) opened from the home-town HUD.
//
// The server revokes every token and closes the socket after a successful
// change, so the client drops the session and reloads onto the login screen.

import { session, clear } from './session.mjs?v=13';

const els = {
  overlay: document.getElementById('passwd-overlay'),
  current: document.getElementById('pw-current'),
  next: document.getElementById('pw-new'),
  submit: document.getElementById('pw-submit'),
  cancel: document.getElementById('pw-cancel'),
  status: document.getElementById('pw-status'),
};

function setStatus(text, ok = false) {
  els.status.textContent = text;
  els.status.className = ok ? 'ok' : '';
}

function close() {
  els.overlay.classList.add('hidden');
  els.submit.disabled = false;
  els.current.value = '';
  els.next.value = '';
  setStatus('');
}

async function submit() {
  if (els.submit.disabled) return;
  const current = els.current.value;
  const next = els.next.value;
  if (!current || !next) {
    setStatus('请输入当前密码和新密码');
    return;
  }
  els.submit.disabled = true;
  setStatus('提交中…', true);
  try {
    await session.connection.passwdChange(current, next);
    close();
    clear();
    location.hash = '';
    location.reload();
  } catch (error) {
    setStatus(error.message);
    els.submit.disabled = false;
  }
}

els.submit.addEventListener('click', submit);
els.cancel.addEventListener('click', close);
els.next.addEventListener('keydown', (event) => {
  if (event.key === 'Enter') submit();
});

export function openPasswdDialog() {
  if (!session.connection || session.connection.closed) return false;
  els.overlay.classList.remove('hidden');
  setStatus('');
  els.current.value = '';
  els.next.value = '';
  els.current.focus();
  return true;
}
