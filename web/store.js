// Hitters and hits. SQLite through the Mac app, localStorage in a plain browser.
const bridge = window.webkit?.messageHandlers?.hitlab;
export const isApp = Boolean(bridge);

/// Ask the Mac app to do something. Rejects with a readable message.
export const native = (cmd, args = {}) => bridge.postMessage({ cmd, ...args });

const local = {
  read: (key) => JSON.parse(localStorage.getItem(`hitlab.${key}`) || '[]'),
  write: (key, value) => localStorage.setItem(`hitlab.${key}`, JSON.stringify(value)),
  add(key, row) {
    const rows = this.read(key);
    const saved = { id: rows.reduce((m, r) => Math.max(m, r.id), 0) + 1, ...row };
    this.write(key, [...rows, saved]);
    return saved;
  },
};

export const store = {
  hitters: async () => (isApp ? native('hitters.list') : local.read('hitters')),
  addHitter: async (name, age) => (isApp ? native('hitters.add', { name, age }) : local.add('hitters', { name, age })),
  hits: async (hitter) => (isApp ? native('hits.list', { hitter })
    : local.read('hits').filter((h) => h.hitter === hitter).reverse()),
  saveHit: async (hit) => (isApp ? native('hits.save', { hit }) : local.add('hits', hit)),
};
