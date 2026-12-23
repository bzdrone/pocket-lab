// Plays the web build with the native one: a native host opens a room,
// headless Chrome joins it over a WebSocket through a ?join= link, and both
// drive themselves. Needs `pl build web`, a native build, Node 22+, Chrome.
//
//   node scripts/check_web_room.mjs --bin FILE [--scene time_to_spare|townsweep]
//                                   [--keys STEPS] [--show] [--dir DIR]
//                                   [--url URL] [--address IP]
//
// --bin is the native pocket_lab. STEPS are check_web.mjs's. --show opens its window; without it the
// host draws nowhere. Both screenshots and the host's log go to DIR
// (build/web/room-SCENE). --url plays a page that is already served, and
// --address reaches the room by another of this computer's addresses. The host signs in to a stand-in for the game
// services backend, run here, so nothing leaves this computer.

import { spawn } from 'node:child_process';
import { closeSync, mkdirSync, openSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { createServer as createTcpServer } from 'node:net';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const { values: opt } = parseArgs({ options: {
  bin: { type: 'string' },
  scene: { type: 'string', default: 'time_to_spare' },
  keys: { type: 'string', default: '15000' },
  show: { type: 'boolean', default: false },
  dir: { type: 'string', default: '' },
  url: { type: 'string', default: '' },
  address: { type: 'string', default: '127.0.0.1' },
} });
if (!opt.bin) throw new Error('give the native build with --bin');
const dir = resolve(opt.dir || join(root, `build/web/room-${opt.scene}`));
const saves = join(dir, 'host-saves');
mkdirSync(saves, { recursive: true });

const freePort = () => new Promise((done) => {
  const probe = createTcpServer().listen(0, () => { const { port } = probe.address(); probe.close(() => done(port)); });
});
const port = await freePort();

let registered = false;
let players = 1;
const service = createServer((request, response) => {
  let body = '';
  request.on('data', (chunk) => { body += chunk; });
  request.on('end', () => {
    let answer = { access_token: 'stand-in', expires_in: 900 };
    if (request.url.includes('/servers')) {
      if (request.method === 'DELETE') { response.writeHead(204).end(); return; }
      registered = true;
      players = Math.max(players, JSON.parse(body || '{}').players ?? 1);
      answer = { server_id: 's_1', service: 'pocketlab.1', reach: 'lan', lan_address: '127.0.0.1', port,
        expires_at: '2100-01-01T00:00:00Z', refresh_after: 30 };
    }
    response.writeHead(200, { 'content-type': 'application/json' }).end(JSON.stringify(answer));
  });
});
await new Promise((done) => service.listen(0, '127.0.0.1', done));
const serviceUrl = `http://127.0.0.1:${service.address().port}`;
writeFileSync(join(saves, 'online-credential'), `pocket-lab-credential 1
service = ${serviceUrl}
player_id = p_host
display_name = Native Host
refresh_token = stand-in
`);

const log = openSync(join(dir, 'host.log'), 'w');
const host = spawn(resolve(opt.bin), ['--save-dir', saves, '--service-url', serviceUrl, '--server-port', String(port),
  '--local-ip', '127.0.0.1', '--host-room', 'web-check', '--players', '2', '--room-scene', opt.scene, '--autoplay'],
{ stdio: ['ignore', log, log], env: { ...process.env, ...(opt.show ? {} : { SDL_VIDEO_DRIVER: 'dummy', SDL_AUDIO_DRIVER: 'dummy' }) } });
let hostExit = null;
host.on('exit', (code) => { hostExit = code; });

let failed = 0;
try {
  for (const end = Date.now() + 20000; !registered; await new Promise((done) => setTimeout(done, 100))) {
    if (hostExit !== null || Date.now() > end) throw new Error(`the host did not open a room; see ${join(dir, 'host.log')}`);
  }
  const page = spawn(process.execPath, [join(root, 'scripts/check_web.mjs'), '--query', `join=${opt.address}:${port}&name=Web Player&autoplay=1`,
    '--url', opt.url, '--keys', opt.keys, '--shot', join(dir, 'browser.png'), '--profile', join(dir, 'profile')],
  { stdio: 'inherit' });
  failed = await new Promise((done) => page.on('exit', done));
  if (players < 2) throw new Error('the browser never got into the room');
  if (hostExit !== null) throw new Error(`the host stopped with ${hostExit}`);
  console.log(`the room had ${players} players`);
} catch (error) {
  console.error(`problem: ${error.message}`);
  failed = 1;
} finally {
  host.kill();
  service.close();
  service.closeAllConnections();
  closeSync(log);
}
process.exitCode = failed;
