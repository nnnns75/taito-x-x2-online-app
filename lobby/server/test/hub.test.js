const test = require('node:test');
const assert = require('node:assert/strict');
const { openStore } = require('../store');
const { createHub } = require('../hub');

function fakeTimers() {
  let t = 0, seq = 0; const list = new Map();
  return {
    set(fn, ms) { const id = ++seq; list.set(id, { at: t + ms, fn }); return id; },
    clear(id) { list.delete(id); },
    advance(ms) { t += ms; for (const [id, x] of [...list]) if (x.at <= t) { list.delete(id); x.fn(); } },
  };
}
function setup() {
  const store = openStore(':memory:');
  const timers = fakeTimers();
  const hub = createHub(store, { timers });
  const conns = [];
  const client = (pseudo, { games = ['hsf2'], ip = '100.64.0.' + (conns.length + 1), register = true } = {}) => {
    const c = { got: [], closed: false, send(o) { this.got.push(o); }, close() { this.closed = true; } };
    c.h = hub.connect(c);
    c.say = (o) => c.h.message(o);
    c.last = (type) => [...c.got].reverse().find((m) => m.type === type);
    c.all = (type) => c.got.filter((m) => m.type === type);
    if (register && !store.exists(pseudo)) store.register(pseudo, 'motdepasse');
    c.say({ type: 'login', pseudo, password: 'motdepasse' });
    c.say({ type: 'games', ids: games });
    c.say({ type: 'tailnet', ip });
    conns.push(c);
    return c;
  };
  return { store, timers, hub, client };
}
const startMatch = (a, b, game = 'hsf2') => {
  a.say({ type: 'challenge', to: b.last('welcome').pseudo, game });
  b.say({ type: 'accept', from: a.last('welcome').pseudo });
  return a.last('match').match;
};

test('connexion : welcome avec jeton, et « en ligne » annoncé aux autres seulement', () => {
  const { client } = setup();
  const a = client('Nico');
  assert.equal(a.last('welcome').pseudo, 'Nico');
  assert.match(a.last('welcome').token, /^[0-9a-f]{64}$/);
  const b = client('Ryuji');
  assert.deepEqual(a.all('online').map((m) => m.pseudo), ['Ryuji']);
  assert.equal(b.all('online').length, 0, 'pas de fenêtre pour les joueurs déjà là');
  const pl = b.last('players').players;
  assert.deepEqual(pl.map((p) => [p.pseudo, p.status]).sort(), [['Nico', 'online'], ['Ryuji', 'online']]);
  assert.deepEqual(pl.find((p) => p.pseudo === 'Nico').games, ['hsf2']);
});

test('même compte connecté ailleurs : l\'ancienne connexion est remplacée sans nouvelle annonce', () => {
  const { client } = setup();
  const b = client('Ryuji');
  const a1 = client('Nico');
  const a2 = client('Nico');
  assert.equal(a1.last('kicked').reason, 'Connecté ailleurs');
  assert.equal(a1.closed, true);
  a1.h.close();
  assert.equal(b.all('online').length, 1);
  assert.equal(b.all('offline').length, 0);
  assert.ok(a2.last('welcome'));
  assert.equal(b.last('players').players.filter((p) => p.pseudo === 'Nico').length, 1);
});

test('reprise de session avec le jeton', () => {
  const { hub, client } = setup();
  const a = client('Nico');
  const tok = a.last('welcome').token;
  a.h.close();
  const c = { got: [], send(o) { this.got.push(o); }, close() {} };
  hub.connect(c).message({ type: 'resume', token: tok });
  assert.equal(c.got.find((m) => m.type === 'welcome').pseudo, 'Nico');
  const d = { got: [], send(o) { this.got.push(o); }, close() {} };
  hub.connect(d).message({ type: 'resume', token: 'faux' });
  assert.equal(d.got[0].type, 'error');
});

test('défi accepté : match pour les deux, hôte = qui défie, adresse de l\'autre', () => {
  const { client } = setup();
  const a = client('Nico', { ip: '100.64.0.1' });
  const b = client('Ryuji', { ip: '100.64.0.2' });
  a.say({ type: 'challenge', to: 'Ryuji', game: 'hsf2' });
  assert.equal(b.last('challenge').from, 'Nico');
  assert.equal(b.last('challenge').game, 'hsf2');
  b.say({ type: 'accept', from: 'Nico' });
  const ma = a.last('match'), mb = b.last('match');
  assert.equal(ma.match, mb.match);
  assert.equal(ma.side, 1); assert.equal(mb.side, 2);
  assert.equal(ma.peer, '100.64.0.2'); assert.equal(mb.peer, '100.64.0.1');
  assert.equal(ma.delay, 3);
  assert.deepEqual(ma.me, { rank: 0, pts: 0 });
  assert.equal(ma.opponent.pseudo, 'Ryuji');
  assert.equal(a.last('players').players.find((p) => p.pseudo === 'Ryuji').status, 'match');
});

test('match en cours : l\'hôte annonce de quoi le regarder (spectateurs)', () => {
  const { client } = setup();
  const a = client('Nico', { ip: '100.64.0.1' });
  const b = client('Ryuji', { ip: '100.64.0.2' });
  const c = client('Ken', { ip: '100.64.0.3' });
  a.say({ type: 'challenge', to: 'Ryuji', game: 'hsf2' });
  b.say({ type: 'accept', from: 'Nico' });
  const list = c.last('players').players;
  const host = list.find((p) => p.pseudo === 'Nico'), guest = list.find((p) => p.pseudo === 'Ryuji');
  assert.equal(host.watch.game, 'hsf2');
  assert.equal(host.watch.opponent, 'Ryuji');
  assert.equal(host.watch.ip, '100.64.0.1');
  assert.deepEqual(host.watch.ranks, [0, 0]);
  assert.equal(host.watch.match, a.last('match').match);
  assert.equal(guest.watch, undefined);
  a.say({ type: 'match_end', match: a.last('match').match });
  assert.equal(c.last('players').players.find((p) => p.pseudo === 'Nico').watch, undefined);
});

test('partie solo diffusée : regardable sans adversaire, jusqu\'à cast_end', () => {
  const { client } = setup();
  const a = client('Nico', { ip: '100.64.0.1', games: ['raiden3'] });
  const c = client('Ken', { ip: '100.64.0.3' });
  a.say({ type: 'cast_start', game: 'vsav' });
  assert.equal(a.last('error').message, 'Jeu inconnu');
  a.say({ type: 'cast_start', game: 'raiden3' });
  const w = c.last('players').players.find((p) => p.pseudo === 'Nico').watch;
  assert.equal(w.game, 'raiden3');
  assert.equal(w.solo, true);
  assert.equal(w.opponent, '');
  assert.equal(w.ip, '100.64.0.1');
  a.say({ type: 'cast_end' });
  assert.equal(c.last('players').players.find((p) => p.pseudo === 'Nico').watch, undefined);
});

test('défi sur un jeu que l\'autre n\'a pas : refusé', () => {
  const { client } = setup();
  const a = client('Nico', { games: ['hsf2', 'vsav'] });
  const b = client('Ryuji', { games: ['hsf2'] });
  a.say({ type: 'challenge', to: 'Ryuji', game: 'vsav' });
  assert.equal(a.last('error').message, "Vous n'avez pas ce jeu tous les deux");
  assert.equal(b.all('challenge').length, 0);
});

test('défi sans réponse pendant 60 s : expiré des deux côtés', () => {
  const { client, timers } = setup();
  const a = client('Nico'); const b = client('Ryuji');
  a.say({ type: 'challenge', to: 'Ryuji', game: 'hsf2' });
  timers.advance(59000);
  assert.equal(b.all('challenge_gone').length, 0);
  timers.advance(1000);
  assert.equal(b.last('challenge_gone').from, 'Nico');
  assert.equal(a.last('challenge_gone').to, 'Ryuji');
  b.say({ type: 'accept', from: 'Nico' });
  assert.equal(a.all('match').length, 0);
});

test('défi refusé', () => {
  const { client } = setup();
  const a = client('Nico'); const b = client('Ryuji');
  a.say({ type: 'challenge', to: 'Ryuji', game: 'hsf2' });
  b.say({ type: 'decline', from: 'Nico' });
  assert.equal(a.last('declined').by, 'Ryuji');
});

test('résultats concordants : combat compté, statistiques à jour', () => {
  const { client, store } = setup();
  const a = client('Nico'); const b = client('Ryuji');
  const m = startMatch(a, b);
  a.say({ type: 'result', match: m, round: 0, won: true });
  assert.equal(a.all('round').length, 0, 'en attente de l\'autre');
  b.say({ type: 'result', match: m, round: 0, won: false });
  assert.equal(a.last('round').state, 'counted');
  assert.equal(a.last('round').me.delta, 100);
  assert.equal(b.last('round').me.losses, 1);
  assert.equal(store.stat('Nico', 'hsf2').wins, 1);
});

test('résultats divergents : rien n\'est compté', () => {
  const { client, store } = setup();
  const a = client('Nico'); const b = client('Ryuji');
  const m = startMatch(a, b);
  a.say({ type: 'result', match: m, round: 0, won: true });
  b.say({ type: 'result', match: m, round: 0, won: true });
  assert.equal(a.last('round').state, 'disputed');
  assert.equal(b.last('round').state, 'disputed');
  assert.deepEqual(store.stat('Nico', 'hsf2'), { rank: 0, pts: 0, wins: 0, losses: 0 });
});

test('un joueur part en plein match : l\'autre redevient libre, manche non comptée', () => {
  const { client, store } = setup();
  const a = client('Nico'); const b = client('Ryuji');
  const m = startMatch(a, b);
  a.say({ type: 'result', match: m, round: 0, won: true });
  b.h.close();
  assert.equal(a.last('offline').pseudo, 'Ryuji');
  assert.equal(a.last('players').players.find((p) => p.pseudo === 'Nico').status, 'online');
  assert.equal(store.stat('Nico', 'hsf2').wins, 0);
  const c = client('Sakura');
  c.say({ type: 'challenge', to: 'Nico', game: 'hsf2' });
  assert.equal(a.last('challenge').from, 'Sakura', 'Nico peut de nouveau être défié');
});

test('fin de match annoncée par le launcher', () => {
  const { client } = setup();
  const a = client('Nico'); const b = client('Ryuji');
  const m = startMatch(a, b);
  a.say({ type: 'match_end', match: m });
  assert.ok(a.last('players').players.every((p) => p.status === 'online'));
});

test('avatar et profil', () => {
  const { client } = setup();
  const a = client('Nico'); const b = client('Ryuji');
  const url = 'data:image/png;base64,' + Buffer.from('89504e470d0a1a0a0000', 'hex').toString('base64');
  a.say({ type: 'set_avatar', data: url });
  const h = b.last('players').players.find((p) => p.pseudo === 'Nico').avatarHash;
  assert.match(h, /^[0-9a-f]{16}$/);
  b.say({ type: 'avatar', pseudo: 'Nico' });
  assert.equal(b.last('avatar').data, url);
  b.say({ type: 'profile', pseudo: 'Nico' });
  assert.equal(b.last('profile').pseudo, 'Nico');
  a.say({ type: 'set_avatar', data: 'data:image/gif;base64,R0lG' });
  assert.equal(a.last('error').message, 'Image invalide (PNG, WebP ou JPEG)');
});


// ---- salons : un réglage par jeu
const four = (client, games = ['outrun2sdx']) => ['Nico', 'Ryuji', 'Kazuma', 'Goro'].map((n) => client(n, { games }));
const openRoom = (players, game) => {
  const [host, ...guests] = players;
  host.say({ type: 'room_create', game });
  const room = host.last('room_joined').room;
  for (const g of guests) { g.say({ type: 'room_join', room }); g.say({ type: 'room_ready' }); }
  return room;
};

test("salon outrun à 4 : room_go donne les places 0 à 3, les invités ne reçoivent que l'adresse de l'hôte", () => {
  const { client } = setup();
  const p = four(client);
  openRoom(p, 'outrun2sdx');
  p[0].say({ type: 'room_start' });
  const go = p.map((c) => c.last('room_go'));
  assert.deepEqual(go.map((g) => g.slot), [0, 1, 2, 3]);
  assert.deepEqual(go.map((g) => g.players), [4, 4, 4, 4]);
  assert.deepEqual(go.map((g) => g.mode), ['race', 'race', 'race', 'race']);
  assert.deepEqual(go[0].peers, ['100.64.0.2', '100.64.0.3', '100.64.0.4']);
  for (const g of go.slice(1)) assert.deepEqual(g.peers, ['100.64.0.1']);
  assert.equal(new Set(go.map((g) => g.match)).size, 1);
});

test('salon outrun : un 5e joueur est refusé', () => {
  const { client } = setup();
  const p = four(client);
  const room = openRoom(p, 'outrun2sdx');
  const fifth = client('Daigo', { games: ['outrun2sdx'] });
  fifth.say({ type: 'room_join', room });
  assert.equal(fifth.last('error').message, 'Salon complet (4 joueurs)');
});

test('salon paprium : toujours 3 joueurs au plus, mode coop par défaut', () => {
  const { client } = setup();
  const p = four(client, ['paprium']);
  const room = openRoom(p.slice(0, 3), 'paprium');
  p[3].say({ type: 'room_join', room });
  assert.equal(p[3].last('error').message, 'Salon complet (3 joueurs)');
  assert.equal(p[0].last('rooms').rooms[0].mode, 'coop');
});

test('chacun ne voit que les salons de ses jeux', () => {
  const { client } = setup();
  const paprium = client('Nico', { games: ['paprium'] });
  const outrun = client('Ryuji', { games: ['outrun2sdx'] });
  paprium.say({ type: 'room_create', game: 'paprium' });
  outrun.say({ type: 'room_create', game: 'outrun2sdx' });
  assert.deepEqual(paprium.last('rooms').rooms.map((r) => r.game), ['paprium']);
  assert.deepEqual(outrun.last('rooms').rooms.map((r) => r.game), ['outrun2sdx']);
  paprium.say({ type: 'rooms' });
  assert.deepEqual(paprium.last('rooms').rooms.map((r) => r.game), ['paprium']);
});
