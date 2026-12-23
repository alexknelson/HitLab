import { Ballpark, FIELDS, fenceAt } from './field.js';
import { flight, FT } from './flight.js';
import { isApp, native, store } from './store.js';
import { openSetup, onCameraMessage } from './setup.js';

const $ = (id) => document.getElementById(id);
const DEMO = { id: 0, name: 'Demo', age: '10U' };
const session = Date.now();

const park = new Ballpark($('view'));
let hitter = DEMO;
let fieldKey = '10U';
let sessionHits = [];
let last = null;
let busy = false;

// ---------- fields ----------
const edits = JSON.parse(localStorage.getItem('hitlab.fields') || '{}');
const fieldFor = (key) => ({ ...FIELDS[key], ...edits[key] });

function showFields() {
  $('field').replaceChildren(
    ...Object.keys(FIELDS).map((k) => new Option(`${FIELDS[k].label}, ${fieldFor(k).center} ft`, k)),
    new Option('Edit this field...', 'edit'),
  );
  $('field').value = fieldKey;
}

function useField(key) {
  fieldKey = key;
  showFields();
  park.setField(fieldFor(key));
  drawSpray();
}

$('field').onchange = (e) => {
  if (e.target.value !== 'edit') return useField(e.target.value);
  e.target.value = fieldKey;
  const f = fieldFor(fieldKey);
  for (const name of ['base', 'line', 'center', 'wall']) $('field-form').elements[name].value = f[name];
  $('fields').showModal();
};
$('field-form').onsubmit = (e) => {
  e.preventDefault();
  edits[fieldKey] = Object.fromEntries([...new FormData(e.target)].map(([k, v]) => [k, Number(v)]));
  localStorage.setItem('hitlab.fields', JSON.stringify(edits));
  $('fields').close();
  useField(fieldKey);
};
$('field-reset').onclick = () => {
  delete edits[fieldKey];
  localStorage.setItem('hitlab.fields', JSON.stringify(edits));
  $('fields').close();
  useField(fieldKey);
};

// ---------- a hit ----------
/// Fly the ball on a field: where it goes, what to call it, and how far.
export function judge(hit, field) {
  const f = flight(hit.exit_mph, hit.launch_deg, hit.spray_deg, hit.height_m || 0.75);
  const path = f.points.map(([x, y, z, t]) => [-y * FT, z * FT, -x * FT, t]);
  const angle = (p) => (Math.atan2(p[0], -p[2]) * 180) / Math.PI;
  const kind = hit.launch_deg < 10 ? 'Ground ball' : hit.launch_deg < 25 ? 'Line drive'
    : hit.launch_deg < 50 ? 'Fly ball' : 'Pop up';
  let distance = hit.launch_deg < 10 ? f.total : f.carry;
  let result = kind;

  for (let i = 1; i < path.length; i++) {
    const p = path[i], dist = Math.hypot(p[0], p[2]);
    if (Math.abs(angle(p)) > 45 || dist < fenceAt(field, angle(p))) continue;
    if (p[1] > field.wall && p[3] <= f.hang) {
      const land = path.findIndex((q) => q[3] >= f.hang);
      return { path: path.slice(0, land + 1), result: 'Home run', distance: f.carry };
    }
    // Stopped by the fence: bounce back and drop.
    const [x, y, z, t] = path[i - 1];
    const fall = Math.sqrt(Math.max(0, y) / 16.1) + 0.25;
    const back = [0.35, 0.7, 1].map((k) => [x * (1 - 0.035 * k), Math.max(0.12, y * (1 - k * k)), z * (1 - 0.035 * k), t + fall * k]);
    // A fly ball that lands, then rolls to the fence, still counts where it landed.
    const inAir = p[3] <= f.hang;
    result = inAir ? 'Off the wall' : kind;
    if (inAir || hit.launch_deg < 10) distance = Math.hypot(x, z);
    return { path: [...path.slice(0, i), ...back], result, distance };
  }
  if (Math.abs(hit.spray_deg) > 45) result = 'Foul ball';
  return { path, result, distance };
}

function call(text, homer = false) {
  $('call').textContent = text;
  $('call').className = text ? `on${homer ? ' homer' : ''}` : '';
}

async function show(hit, field) {
  const outcome = judge(hit, field);
  call('');
  $('exit').textContent = hit.exit_mph.toFixed(1);
  $('launch').textContent = `${Math.round(hit.launch_deg)}°`;
  $('distance').textContent = '---';
  $('distance-note').textContent = 'feet, estimated';
  const landed = park.fly(outcome.path);
  // Call it when the ball lands, not when it stops rolling.
  const land = outcome.path.findIndex((p, i) => i > 0 && p[1] < 0.3);
  const when = outcome.path[land < 0 ? outcome.path.length - 1 : land][3];
  setTimeout(() => {
    $('distance').textContent = Math.round(outcome.distance);
    $('distance-note').textContent = hit.direction_measured === false
      ? 'feet, estimated. Direction approximate' : 'feet, estimated';
    call(outcome.result, outcome.result === 'Home run');
  }, when * 1000);
  await landed;
  return outcome;
}

async function onHit(hit) {
  if (busy) return;
  busy = true;
  last = hit;
  setButtons();
  const outcome = judge(hit, fieldFor(fieldKey));
  const row = {
    hitter: hitter.id, session, at: Date.now(), field: fieldKey, result: outcome.result,
    exit_mph: hit.exit_mph, launch_deg: hit.launch_deg, spray_deg: hit.spray_deg,
    distance_ft: outcome.distance, quality: hit.quality ?? 2, direction_measured: hit.direction_measured !== false,
  };
  sessionHits.push(row);
  // Save first: closing the window mid-flight must not lose the hit.
  store.saveHit(row).catch((e) => status(`Could not save that hit: ${e.message || e}`, 'bad'));
  await show(hit, fieldFor(fieldKey));
  drawSpray();
  busy = false;
  setButtons();
}

function setButtons() {
  $('demo').disabled = busy;
  $('replay').disabled = $('big').disabled = busy || !last;
}

async function replay(key) {
  if (busy || !last) return;
  busy = true;
  setButtons();
  const field = fieldFor(key);
  if (key !== fieldKey) { park.setField(field); status(`${field.label}, ${field.center} ft to center`); }
  await show(last, field);
  await new Promise((r) => setTimeout(r, 2500));
  if (key !== fieldKey) { park.setField(fieldFor(fieldKey)); call(''); status(''); }
  busy = false;
  setButtons();
}
$('replay').onclick = () => replay(fieldKey);
$('big').onclick = () => replay('MLB');

$('demo').onclick = () => {
  // Demo hits never land in a real hitter's history.
  if (hitter.id !== 0) choose(DEMO);
  const f = fieldFor(fieldKey);
  const bell = () => (Math.random() + Math.random() + Math.random()) / 1.5 - 1;
  onHit({
    exit_mph: 34 + Math.sqrt(f.center) * 2.5 + bell() * 14,
    launch_deg: 17 + bell() * 24, spray_deg: bell() * 40, direction_measured: true,
  });
};

// ---------- spray chart ----------
function drawSpray() {
  const canvas = $('spray'), g = canvas.getContext('2d'), f = fieldFor(fieldKey);
  const W = canvas.width, H = canvas.height, scale = (H - 34) / Math.max(f.center, f.line);
  const at = (dist, deg) => [W / 2 + Math.sin((deg * Math.PI) / 180) * dist * scale,
    H - 16 - Math.cos((deg * Math.PI) / 180) * dist * scale];
  g.clearRect(0, 0, W, H);
  g.fillStyle = '#2f6b45';
  g.beginPath(); g.moveTo(...at(0, 0));
  for (let d = -45; d <= 45; d += 3) g.lineTo(...at(fenceAt(f, d), d));
  g.fill();
  g.fillStyle = '#a9713f';
  g.beginPath(); g.moveTo(...at(0, 0));
  for (const [d, a] of [[f.base, 45], [f.base * Math.SQRT2, 0], [f.base, -45]]) g.lineTo(...at(d, a));
  g.fill();
  sessionHits.forEach((h, i) => {
    const [x, y] = at(Math.min(h.distance_ft, f.center * 1.06), h.spray_deg);
    g.globalAlpha = i === sessionHits.length - 1 ? 1 : 0.65;
    g.fillStyle = h.result === 'Home run' ? '#f0c43c' : '#f4ead0';
    g.beginPath(); g.arc(x, y, i === sessionHits.length - 1 ? 8 : 5, 0, 7); g.fill();
  });
  g.globalAlpha = 1;
}

// ---------- hitters and history ----------
function choose(next) {
  hitter = next;
  sessionHits = [];
  last = null;
  $('hitter-name').textContent = next.name;
  call('');
  for (const id of ['exit', 'launch']) $(id).textContent = '--';
  $('distance').textContent = '---';
  localStorage.setItem('hitlab.last', String(next.id));
  useField(FIELDS[next.age] ? next.age : '10U');
  setButtons();
}

async function showHitters() {
  const rows = [DEMO, ...(await store.hitters())];
  $('hitter-list').replaceChildren(...rows.map((h) => {
    const li = document.createElement('li'), b = document.createElement('button');
    const name = document.createElement('strong'), age = document.createElement('small');
    name.textContent = h.name;
    age.textContent = h.id ? FIELDS[h.age]?.label ?? h.age : 'Practice hits, kept separate';
    b.append(name, age);
    b.className = h.id === hitter.id ? 'on' : '';
    b.onclick = () => { choose(h); $('hitters').close(); };
    li.append(b);
    return li;
  }));
}
$('hitter-form').elements.age.replaceChildren(...Object.keys(FIELDS).map((k) => new Option(FIELDS[k].label, k)));
$('hitter').onclick = async () => { await showHitters(); $('hitters').showModal(); };
$('hitter-form').onsubmit = async (e) => {
  e.preventDefault();
  const form = e.target;
  choose(await store.addHitter(form.elements.name.value.trim(), form.elements.age.value));
  form.reset();
  $('hitters').close();
};

$('history-open').onclick = async () => {
  const hits = await store.hits(hitter.id);
  $('history-title').textContent = `${hitter.name}: ${hits.length} ${hits.length === 1 ? 'hit' : 'hits'}`;
  const best = (k) => (hits.length ? Math.max(...hits.map((h) => h[k])) : 0);
  const stats = [
    ['Hardest hit', hits.length ? `${best('exit_mph').toFixed(1)} mph` : 'None yet'],
    ['Farthest', hits.length ? `${Math.round(best('distance_ft'))} ft` : 'None yet'],
    ['Home runs', hits.filter((h) => h.result === 'Home run').length],
    ['Sessions', new Set(hits.map((h) => h.session)).size],
  ];
  $('bests').replaceChildren(...stats.map(([k, v]) => {
    const div = document.createElement('div'), dt = document.createElement('dt'), dd = document.createElement('dd');
    dt.textContent = k; dd.textContent = v;
    div.append(dt, dd);
    return div;
  }));
  $('hits').replaceChildren(...hits.slice(0, 300).map((h) => {
    const tr = document.createElement('tr');
    const when = new Date(h.at).toLocaleString([], { dateStyle: 'medium', timeStyle: 'short' });
    for (const v of [when, `${h.exit_mph.toFixed(1)} mph`, `${Math.round(h.launch_deg)}°`,
      `${Math.round(h.distance_ft)} ft`, h.result]) tr.insertCell().textContent = v;
    return tr;
  }));
  $('history').showModal();
};

for (const b of document.querySelectorAll('dialog .close')) b.onclick = () => b.closest('dialog').close();
$('setup-open').onclick = () => { openSetup(); $('setup').showModal(); };
$('setup').addEventListener('close', () => isApp && native('preview', { on: false }));

// ---------- messages from the Mac app ----------
let missTimer;
function status(text, kind = '') {
  $('status').textContent = text;
  $('status').className = kind;
}
window.hitlab = {
  hit: onHit,
  missed(reason) {
    status("Didn't catch that one. Hit another!", 'bad');
    console.info('missed:', reason);
    clearTimeout(missTimer);
    missTimer = setTimeout(() => status(''), 3000);
  },
  state(s) {
    if ($('status').className === 'bad' && s === 'waiting') return;
    if (s === 'armed') status('Ready. Swing away!', 'ready');
    else if (s === 'waiting') status('Put a ball on the tee');
    else if (s === 'off') status('');
  },
  moved: () => status('Camera or tee moved. Find the ball again in Cameras.', 'bad'),
  camera: onCameraMessage,
};

// ---------- start ----------
const known = await store.hitters().catch(() => []);
choose(known.find((h) => String(h.id) === localStorage.getItem('hitlab.last')) ?? DEMO);
if (isApp) native('ready').catch(() => {});
