// Starts the game in its page. A separate file, so that a host can forbid
// scripts written into the page itself.
const pageFiles = JSON.parse(document.currentScript.dataset.files ?? '{}');
const status = document.getElementById('status');
const canvas = document.getElementById('canvas');
// ?scene=townsweep opens a game directly. ?join=192.168.1.20&name=Ann joins
// the room hosted there; add :PORT if it isn't on the usual one. &autoplay=1
// has the game play itself.
const options = new URLSearchParams(location.search);
const args = [];
if (/^\w+$/.test(options.get('scene') ?? '')) args.push('--scene', options.get('scene'));
const room = /^([\w.-]+)(?::(\d{1,5}))?$/.exec(options.get('join') ?? '');
if (room) {
  args.push('--join', room[1], '--guest-name',
    (options.get('name') ?? '').replace(/[^ -~]/g, '').trim().slice(0, 24) || 'Guest');
  if (room[2]) args.push('--server-port', room[2]);
}
if (options.get('autoplay') === '1') args.push('--autoplay');
if ('online' in document.documentElement.dataset) {
  args.push('--online');
  // For testing with a service on this computer: &service=http://localhost:8080
  if (location.hostname === 'localhost' && options.get('service')) args.push('--service-url', options.get('service'));
}
var Module = {
  canvas,
  arguments: args,
  // `pl package web` renames the game's files and lists the new names here.
  locateFile: (name, folder) => folder + (pageFiles[name] ?? name),
  setStatus(text) { if (text) status.textContent = text; },
  needsEveryGame: room !== null,
  // Called while a game's files download, with '' at the end.
  onLoading(text) { if (status.textContent !== text) status.textContent = text; },
  // Called by the game once its first frame is drawn.
  onGameStarted() {
    status.textContent = '';
    document.body.dataset.state = 'running';
    canvas.focus();
  },
  onAbort() { status.textContent = 'The game stopped. Reload the page to start again.'; },
};
