// Opens the web build in headless Chrome, plays a few keys, saves a
// screenshot and fails if the page reported an error. Needs Node 22+ and
// Chrome (or CHROME=path to another Chromium browser).
//
//   node scripts/check_web.mjs [--dir DIR | --url URL] [--scene NAME] [--keys STEPS]
//                              [--query TEXT] [--shot FILE] [--profile DIR] [--software]
//                              [--online] [--port N] [--service URL] [--delete-guest]
//                              [--policy FILE] [--slow MBPS] [--fail TEXT] [--listen]
//
// --url checks a page that is already served, such as the published one.
// --query adds page options, such as "join=127.0.0.1:6869&name=Ann".
// --software draws without a GPU, as a CI runner must.
// --online lets the player sign in, from port 8081 or 8082, whichever is free:
// the development service accepts only those, and other projects use them too.
// --service signs in to one of your own.
// The sign-in at the end is printed without its token, and --delete-guest then
// deletes that player from its service and this browser.
// --policy sends a content security policy with the page, as the online page's
// host does; anything it blocks is an error. The file maps each directive to
// its sources, as src/platform/web/content-security-policy.json does.
// --slow downloads at that many megabits a second. --fail refuses the first
// request for each file with TEXT in its name. --listen prints how loud each
// half second was, from 0 to 1.
// STEPS are separated by commas: a key name (KeyD, Enter, ArrowDown) taps
// it, KEY:MS holds it, a number waits that many milliseconds, and Stall:MS
// freezes the page, as a browser does to a hidden tab. Reload loads it again.
// TouchStart:X:Y and TouchMove:X:Y use 720x480 game-screen coordinates;
// TouchEnd or TouchCancel ends the contact.

import { spawn } from 'node:child_process';
import { createReadStream, existsSync, mkdirSync, readFileSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { connect } from 'node:net';
import { dirname, extname, join, normalize, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const { values: opt } = parseArgs({ options: {
  dir: { type: 'string', default: join(root, 'build/web/site') },
  url: { type: 'string', default: '' },
  scene: { type: 'string', default: '' },
  query: { type: 'string', default: '' },
  keys: { type: 'string', default: '1000' },
  shot: { type: 'string', default: '' },
  online: { type: 'boolean', default: false },
  port: { type: 'string', default: '' },
  service: { type: 'string', default: '' },
  policy: { type: 'string', default: '' },
  slow: { type: 'string', default: '' },
  fail: { type: 'string', default: '' },
  listen: { type: 'boolean', default: false },
  'delete-guest': { type: 'boolean', default: false },
  software: { type: 'boolean', default: false },
  profile: { type: 'string', default: join(root, 'build/web/check-profile') },
} });

const chrome = [process.env.CHROME,
  'C:/Program Files/Google/Chrome/Application/chrome.exe',
  '/usr/bin/google-chrome', '/usr/bin/chromium',
].find((path) => path && existsSync(path));
if (!chrome) throw new Error('no Chrome found; set CHROME');

const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
const site = resolve(opt.dir);
const headers = {};
if (opt.policy) {
  const policy = JSON.parse(readFileSync(opt.policy, 'utf8'));
  if (opt.service) policy['connect-src'].push(opt.service);
  headers['content-security-policy'] = Object.entries(policy).map(([name, sources]) => `${name} ${sources.join(' ')}`).join('; ');
  headers['x-content-type-options'] = 'nosniff';
}
const refused = new Set();
const server = createServer((request, response) => {
  const name = normalize(decodeURIComponent(new URL(request.url, 'http://x').pathname));
  const file = join(site, /[\\/]$/.test(name) ? 'index.html' : name);
  if (!file.startsWith(site) || !existsSync(file) || !statSync(file).isFile()) {
    response.writeHead(404).end();
    return;
  }
  if (opt.fail && name.includes(opt.fail) && !refused.has(name)) {
    refused.add(name);
    response.writeHead(503).end();
    return;
  }
  response.writeHead(200, { ...headers, 'content-type': types[extname(file)] ?? 'application/octet-stream' });
  if (opt.online && file === join(site, 'index.html')) {
    response.end(readFileSync(file, 'utf8').replace('<html ', '<html data-online '));
    return;
  }
  createReadStream(file).pipe(response);
});
// Whether a server answers. Windows can let two servers open one port.
const isPortUsed = (port) => new Promise((done) => {
  const probe = connect({ host: 'localhost', port });
  const finish = (used) => { probe.destroy(); done(used); };
  probe.on('connect', () => finish(true)).on('error', () => finish(false));
  setTimeout(() => finish(false), 1000);  // a free port on Windows is slow to say so
});
let port = Number(opt.port);
if (opt.online && !opt.url) {
  const ports = port ? [port] : [8081, 8082];
  port = 0;
  for (const choice of ports) if (!port && !await isPortUsed(choice)) port = choice;
  if (!port) throw new Error(`in use by another server: port ${ports.join(' and ')}`);
}
await new Promise((done) => server.listen(port, '127.0.0.1', done));
const url = new URL(opt.url || `http://${opt.online ? 'localhost' : '127.0.0.1'}:${server.address().port}/`);
if (opt.service) url.searchParams.set('service', opt.service);
for (const [name, value] of new URLSearchParams(opt.query)) url.searchParams.set(name, value);
if (opt.scene) url.searchParams.set('scene', opt.scene);

const wait = (ms) => new Promise((done) => setTimeout(done, ms));
async function until(what, seconds, test) {
  for (const end = Date.now() + seconds * 1000; Date.now() < end; await wait(100)) {
    const result = await test();
    if (result) return result;
  }
  throw new Error(`timed out waiting for ${what}`);
}

const portFile = join(opt.profile, 'DevToolsActivePort');
mkdirSync(opt.profile, { recursive: true });
rmSync(portFile, { force: true });
const browser = spawn(chrome, ['--headless=new', '--remote-debugging-port=0', `--user-data-dir=${resolve(opt.profile)}`,
  '--no-first-run', '--window-size=1080,720', '--mute-audio',
  ...(opt.software ? ['--use-angle=swiftshader', '--enable-unsafe-swiftshader'] : []), 'about:blank'], { stdio: 'ignore' });

const problems = [];
let socket;
try {
  const port = await until('Chrome', 20, () => existsSync(portFile) && readFileSync(portFile, 'utf8').split('\n')[0]);
  const page = await until('a tab', 10, async () =>
    (await (await fetch(`http://127.0.0.1:${port}/json`)).json()).find((target) => target.type === 'page'));
  socket = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((done, fail) => { socket.onopen = done; socket.onerror = fail; });

  let next = 0;
  const pending = new Map();
  const send = (method, params = {}) => new Promise((done, fail) => {
    pending.set(++next, { done, fail });
    socket.send(JSON.stringify({ id: next, method, params }));
  });
  socket.onmessage = ({ data }) => {
    const message = JSON.parse(data);
    if (message.id) {
      const { done, fail } = pending.get(message.id);
      pending.delete(message.id);
      if (message.error) fail(new Error(message.error.message)); else done(message.result);
    } else if (message.method === 'Runtime.consoleAPICalled') {
      const { type, args } = message.params;
      const text = args.map((arg) => arg.value ?? arg.description ?? '').join(' ');
      console.log(`[${type}] ${text}`);
      if (type === 'error' || type === 'assert') problems.push(text);
    } else if (message.method === 'Runtime.exceptionThrown') {
      const { exceptionDetails: details } = message.params;
      problems.push(details.exception?.description ?? details.exception?.value ?? details.text);
    } else if (message.method === 'Log.entryAdded' && message.params.entry.level === 'error'
               && !(opt.fail && message.params.entry.url?.includes(opt.fail))) {
      problems.push(`${message.params.entry.text} ${message.params.entry.url ?? ''}`);
    }
  };
  const evaluate = async (expression) =>
    (await send('Runtime.evaluate', { expression, returnByValue: true })).result.value;

  await send('Runtime.enable');
  await send('Log.enable');
  await send('Page.enable');
  if (opt.slow) {
    await send('Network.enable');
    await send('Network.emulateNetworkConditions', { offline: false, latency: 20,
      downloadThroughput: Number(opt.slow) * 125000, uploadThroughput: -1 });
  }
  if (opt.listen) {
    await send('Page.addScriptToEvaluateOnNewDocument', { source: `{
      const connect = AudioNode.prototype.connect;
      window.loudness = [];
      AudioNode.prototype.connect = function (to, ...rest) {
        if (to instanceof AudioDestinationNode) {
          const meter = new AnalyserNode(this.context, { fftSize: 32768 });
          connect.call(this, meter);
          const samples = new Float32Array(meter.fftSize);
          setInterval(() => {
            meter.getFloatTimeDomainData(samples);
            window.loudness.push(Math.sqrt(samples.reduce((sum, v) => sum + v * v, 0) / samples.length).toFixed(3));
          }, 500);
        }
        return connect.call(this, to, ...rest);
      };
    }` });
  }
  const started = Date.now();
  await send('Page.navigate', { url: url.href });
  const running = () => until('the game to start', 30,
    () => problems.length > 0 || evaluate("document.body?.dataset.state === 'running'"));
  await running();
  console.log(`started after ${Date.now() - started} ms`);

  const key = (type, code) => {
    const text = code === 'Enter' ? '\r' : undefined;
    const name = code.replace(/^(Key|Digit)/, '');
    const windowsVirtualKeyCode = { Enter: 13, Escape: 27, Space: 32, ArrowLeft: 37, ArrowUp: 38,
      ArrowRight: 39, ArrowDown: 40, ShiftLeft: 16, Tab: 9 }[code] ?? name.charCodeAt(0);
    return send('Input.dispatchKeyEvent', { type, code, windowsVirtualKeyCode, text: type === 'keyDown' ? text : undefined,
      key: name.length === 1 ? name.toLowerCase() : code === 'Space' ? ' ' : code });
  };
  for (const step of opt.keys.split(',').filter(Boolean)) {
    if (/^\d+$/.test(step)) { await wait(Number(step)); continue; }
    const touch = /^(TouchStart|TouchMove):(\d+):(\d+)$/.exec(step);
    if (touch) {
      const { left, top, width, height } = await evaluate("document.querySelector('canvas').getBoundingClientRect().toJSON()");
      const x = left + Number(touch[2]) * width / 720;
      const y = top + Number(touch[3]) * height / 480;
      const type = touch[1] === 'TouchStart' ? 'touchStart' : 'touchMove';
      await send('Input.dispatchTouchEvent', { type, touchPoints: [{ x, y }] });
      await wait(80);  // let at least one game tick sample the contact
      continue;
    }
    if (step === 'TouchEnd' || step === 'TouchCancel') {
      const type = step === 'TouchEnd' ? 'touchEnd' : 'touchCancel';
      await send('Input.dispatchTouchEvent', { type, touchPoints: [] });
      continue;
    }
    const [code, ms] = step.split(':');
    if (code === 'Stall') {
      await evaluate(`{ const end = performance.now() + ${Number(ms)}; while (performance.now() < end); }`);
      continue;
    }
    if (code === 'Reload') {
      await evaluate("delete document.body.dataset.state");
      await send('Page.reload');
      await running();
      continue;
    }
    await key('keyDown', code);
    await wait(Number(ms ?? 80));
    await key('keyUp', code);
    await wait(80);
  }

  // How often the browser is getting frames through, over one second.
  const fps = (await send('Runtime.evaluate', { awaitPromise: true, returnByValue: true, expression:
    `new Promise((done) => { let n = 0; const start = performance.now();
      const tick = (now) => { ++n; now - start < 1000 ? requestAnimationFrame(tick) : done(n); };
      requestAnimationFrame(tick); })` })).result.value;
  console.log(`${fps} frames in one second`);
  if (opt.shot) {
    const { data } = await send('Page.captureScreenshot', { format: 'png' });
    mkdirSync(dirname(resolve(opt.shot)), { recursive: true });
    writeFileSync(opt.shot, Buffer.from(data, 'base64'));
    console.log(`saved ${opt.shot}`);
  }
  if (opt.listen) console.log(`loudness: ${await evaluate("window.loudness.join(' ')")}`);
  if (opt.online) {
    // The token stays in the page.
    console.log((await send('Runtime.evaluate', { awaitPromise: true, returnByValue: true, expression: `(async () => {
      const text = localStorage.getItem('pocket-lab-credential');
      if (!text) return 'signed out';
      const saved = Object.fromEntries(text.split('\\n').map((line) => line.split(' = ')));
      const player = saved.display_name + ' (' + saved.player_id + ')';
      if (!${opt['delete-guest']}) return 'signed in as ' + player;
      const session = await fetch(saved.service + '/v1/sessions', { method: 'POST',
        headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ refresh_token: saved.refresh_token }) });
      if (!session.ok) return 'NOT deleted: ' + player + ', session ' + session.status;
      const { access_token } = await session.json();
      const deleted = await fetch(saved.service + '/v1/me', { method: 'DELETE', headers: { Authorization: 'Bearer ' + access_token } });
      if (!deleted.ok) return 'NOT deleted: ' + player + ', ' + deleted.status;
      localStorage.removeItem('pocket-lab-credential');
      return 'deleted ' + player;
    })()` })).result.value);
  }
  await send('Browser.close').catch(() => {});
} catch (error) {
  problems.push(error.message);
} finally {
  socket?.close();
  browser.kill();
  server.close();
  server.closeAllConnections();
}
for (const problem of problems) console.error(`problem: ${problem}`);
process.exitCode = problems.length ? 1 : 0;
