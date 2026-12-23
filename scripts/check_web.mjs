// Opens the web build in headless Chrome, plays a few keys, saves a
// screenshot and fails if the page reported an error. Needs Node 22+ and
// Chrome (or CHROME=path to another Chromium browser).
//
//   node scripts/check_web.mjs [--dir DIR | --url URL] [--scene NAME] [--keys STEPS]
//                              [--query TEXT] [--shot FILE] [--profile DIR] [--software]
//
// --url checks a page that is already served, such as the published one.
// --query adds page options, such as "join=127.0.0.1:6869&name=Ann".
// --software draws without a GPU, as a CI runner must.
// STEPS are separated by commas: a key name (KeyD, Enter, ArrowDown) taps
// it, KEY:MS holds it, a number waits that many milliseconds, and Stall:MS
// freezes the page, as a browser does to a hidden tab.

import { spawn } from 'node:child_process';
import { createReadStream, existsSync, mkdirSync, readFileSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:http';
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
const server = createServer((request, response) => {
  const name = normalize(decodeURIComponent(new URL(request.url, 'http://x').pathname));
  const file = join(site, /[\\/]$/.test(name) ? 'index.html' : name);
  if (!file.startsWith(site) || !existsSync(file) || !statSync(file).isFile()) {
    response.writeHead(404).end();
    return;
  }
  response.writeHead(200, { 'content-type': types[extname(file)] ?? 'application/octet-stream' });
  createReadStream(file).pipe(response);
});
await new Promise((done) => server.listen(0, '127.0.0.1', done));
const url = new URL(opt.url || `http://127.0.0.1:${server.address().port}/`);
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
    } else if (message.method === 'Log.entryAdded' && message.params.entry.level === 'error') {
      problems.push(`${message.params.entry.text} ${message.params.entry.url ?? ''}`);
    }
  };
  const evaluate = async (expression) =>
    (await send('Runtime.evaluate', { expression, returnByValue: true })).result.value;

  await send('Runtime.enable');
  await send('Log.enable');
  await send('Page.enable');
  const started = Date.now();
  await send('Page.navigate', { url: url.href });
  await until('the game to start', 30, () => problems.length > 0 || evaluate("document.body?.dataset.state === 'running'"));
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
    const [code, ms] = step.split(':');
    if (code === 'Stall') {
      await evaluate(`{ const end = performance.now() + ${Number(ms)}; while (performance.now() < end); }`);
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
