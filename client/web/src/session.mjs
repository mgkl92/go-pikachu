// The page-wide client session: one socket, one auth token, one role, and the
// homeland buildings the town draws.
//
// Both screens import this module instead of passing objects around. The token
// survives a reload in sessionStorage; the role never does, because the server
// is the only source of player data.

import { Connection } from './net.mjs?v=13';

export const session = {
  connection: null,
  token: '',
  email: '',
  zoneId: 0,
  role: null,
  buildings: [],
};

export async function connect(url) {
  if (session.connection && !session.connection.closed) return session.connection;
  const connection = new Connection(url);
  await connection.open();
  session.connection = connection;
  return connection;
}

// Login, registration verification, and resume all hand back a fresh token.
export function remember(result) {
  session.token = result.token;
  sessionStorage.setItem('pika.token', result.token);
  if (session.connection) session.connection.startHeartbeat();
}

// The token is the only session state. The address and the server url stay in
// sessionStorage because they are form hints, not credentials.
export function clear() {
  session.token = '';
  session.email = '';
  session.zoneId = 0;
  session.role = null;
  session.buildings = [];
  sessionStorage.removeItem('pika.token');
  if (session.connection) {
    session.connection.close();
    session.connection = null;
  }
}
