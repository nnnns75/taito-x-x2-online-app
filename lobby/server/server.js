'use strict';
// Serveur du lobby Type X Recomp : HTTP (/health) + WebSocket sur le même port.
const http = require('node:http');
const { WebSocketServer } = require('ws');
const { openStore } = require('./store');
const { createHub } = require('./hub');

const MAX_CONN = 64;
const AUTH_PER_MIN = 10;
const AUTH_TYPES = new Set(['login', 'register', 'resume']);

function start({ port = Number(process.env.LOBBY_PORT) || 8765, db = process.env.LOBBY_DB || '/app/data/lobby.db', quiet = false } = {}) {
  const store = openStore(db);
  let stopping = false;
  const hub = createHub(store);
  const attempts = new Map(); // ip -> [instants]
  const tooMany = (ip) => {
    const now = Date.now(), list = (attempts.get(ip) || []).filter((t) => now - t < 60000);
    list.push(now); attempts.set(ip, list);
    return list.length > AUTH_PER_MIN;
  };
  const server = http.createServer((req, res) => {
    if (req.url === '/health') { res.writeHead(200, { 'content-type': 'text/plain' }); res.end('ok'); return; }
    res.writeHead(404); res.end();
  });
  const wss = new WebSocketServer({ server, maxPayload: 70000 });
  wss.on('connection', (ws, req) => {
    if (wss.clients.size > MAX_CONN) { ws.close(1013, 'complet'); return; }
    const ip = req.socket.remoteAddress || '';
    const h = hub.connect({
      send: (o) => { if (ws.readyState === 1) ws.send(JSON.stringify(o)); },
      close: () => ws.close(4000, 'remplacé'),
      ip,
    });
    ws.on('message', (raw) => {
      let m;
      try { m = JSON.parse(raw); } catch { return; }
      if (m && AUTH_TYPES.has(m.type) && tooMany(ip)) {
        ws.send(JSON.stringify({ type: 'error', message: 'Trop de tentatives, réessayez dans une minute' }));
        return;
      }
      if (stopping) return;
      try { h.message(m); } catch (e) { if (!quiet) console.error('erreur', e); }
    });
    ws.on('close', () => { if (!stopping) h.close(); });
    ws.on('error', () => {});
  });
  return new Promise((resolve) => server.listen(port, () => {
    const p = server.address().port;
    if (!quiet) console.log(`Lobby en écoute sur le port ${p}`);
    resolve({
      port: p,
      close: () => new Promise((r) => { stopping = true; for (const c of wss.clients) c.terminate(); wss.close(); server.close(() => { store.close(); r(); }); }),
    });
  }));
}

if (require.main === module) start();
module.exports = { start };
