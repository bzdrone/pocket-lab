// Downloads banks (see scripts/pack_banks.py) and puts their files where the
// game opens them. Part of pocket_lab.js.
Module.banks = (() => {
  const state = {};  // by bank: 'loading', 'ready' or 'failed'; none before it's asked for
  const received = {};  // bytes, by bank
  let index;
  let asking = false;

  async function load(name) {
    state[name] = 'loading';
    received[name] = 0;
    try {
      const file = `bank-${name}.data`;
      const response = await fetch(Module.locateFile ? Module.locateFile(file, '') : file);
      if (!response.ok) throw new Error(`status ${response.status}`);
      const data = new Uint8Array(index[name].bytes);
      for (const reader = response.body.getReader(); ;) {
        const { done, value } = await reader.read();
        if (done) break;
        if (received[name] + value.length > data.length) throw new Error('not the expected size');
        data.set(value, received[name]);
        received[name] += value.length;
      }
      if (received[name] !== data.length) throw new Error('not the expected size');
      let at = 4 + new DataView(data.buffer).getUint32(0, true);
      for (const [path, size] of Object.entries(JSON.parse(new TextDecoder().decode(data.subarray(4, at))))) {
        FS.mkdirTree(`/${path.slice(0, path.lastIndexOf('/'))}`);
        FS.writeFile(`/${path}`, data.subarray(at, at += size), { canOwn: true });
      }
      state[name] = 'ready';
    } catch (error) {
      state[name] = 'failed';
      console.warn(`can't load bank ${name}: ${error.message}`);
    }
  }

  function askToRetry() {
    if (asking) return;
    asking = true;
    const stop = new AbortController();
    const retry = () => {
      stop.abort();
      asking = false;
      for (const name in state) if (state[name] === 'failed') delete state[name];
    };
    for (const type of ['keydown', 'pointerdown']) addEventListener(type, retry, { capture: true, signal: stop.signal });
  }

  return {
    // Whether everything the scene can't start without is here. Starts what
    // is missing, so ask again each frame. Its music follows once it's ready.
    prepare(path) {
      index ??= JSON.parse(FS.readFile('/banks.json', { encoding: 'utf8' }));
      const scene = /(\w+)\.scene$/.exec(path)?.[1];
      const names = Object.keys(index);
      const isFor = (name) => !index[name].scenes || index[name].scenes.includes(scene);
      // In a room the host picks the game, and a wait then would drop the player.
      const needed = names.filter((name) => !index[name].music && (isFor(name) || Module.needsEveryGame));
      if (needed.every((name) => state[name] === 'ready')) {
        for (const name of names) {
          if (index[name].music && isFor(name) && (!state[name] || state[name] === 'failed')) load(name);
        }
        Module.onLoading?.('');
        return true;
      }
      for (const name of needed) if (!state[name]) load(name);
      if (needed.some((name) => state[name] === 'failed')) {
        askToRetry();
        Module.onLoading?.("The game didn't load. Press a key or tap to try again.");
      } else {
        const sum = (sizes) => sizes.reduce((total, size) => total + size, 0);
        const part = sum(needed.map((name) => received[name])) / sum(needed.map((name) => index[name].bytes));
        Module.onLoading?.(`Loading… ${Math.floor(100 * part)}%`);
      }
      return false;
    },
    // For a sound whose file isn't here: 1 if it may still come, 2 if it won't.
    // 0 if no music is missing, so the file should have been here.
    missingMusic() {
      const states = Object.keys(state).filter((name) => index[name].music).map((name) => state[name]);
      return states.includes('loading') ? 1 : states.includes('failed') ? 2 : 0;
    },
  };
})();
