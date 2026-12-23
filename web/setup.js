// Camera setup: pick cameras, calibrate the lens once, place the floor markers, find the ball.
import { isApp, native } from './store.js';

const body = () => document.getElementById('setup-body');
let cams = [];          // [{ slot, id, name, fps, lens, placed, tee, views }]
let devices = [];
let message = '';
let clickMode = false;

const el = (tag, props = {}, ...kids) => {
  const n = Object.assign(document.createElement(tag), props);
  n.append(...kids);
  return n;
};
const button = (text, onclick, primary) => el('button', { textContent: text, onclick, className: primary ? 'primary' : '' });

async function run(work) {
  try { message = (await work()) || ''; } catch (e) { message = e.message || String(e); }
  await refresh();
}

async function refresh() {
  ({ cameras: cams, devices } = await native('cameras.state'));
  render();
}

function step(title, done, ...kids) {
  return el('section', { className: `step${done ? ' done' : ''}` }, el('h3', { textContent: title }), ...kids);
}

function render() {
  const every = (k) => cams.length > 0 && cams.every((c) => c[k]);
  const pictures = el('div', { className: 'previews' }, ...cams.map((c) => el('figure', {},
    el('img', { id: `cam-${c.slot}`, alt: `Camera ${c.slot + 1} view`, onclick: (e) => pick(c, e) }),
    el('figcaption', { className: 'fine', textContent: `Camera ${c.slot + 1}: ${c.name}, ${c.fps ? c.fps.toFixed(0) : '--'} frames/s` }))));

  body().replaceChildren(
    step('1. Turn on the camera', cams.length > 0,
      devices.length ? el('div', { className: 'row' }, ...devices.map((d) => button(
        d.slot === null ? `Use ${d.name}` : `Stop ${d.name}`,
        () => run(() => native(d.slot === null ? 'camera.start' : 'camera.stop', { id: d.id })), d.slot === null)))
        : el('p', { textContent: 'No USB camera found. Plug one in, then check again.' }),
      el('div', { className: 'row' }, button('Check again', () => run(async () => '')))),
    pictures,
    step('2. Freeze the motion', cams.length > 0 && cams.every((c) => c.exposure_ok),
      el('p', { textContent: 'Set a 1 ms exposure. The picture will turn dark: raise the gain, then add light until the ball looks bright white.' }),
      el('div', { className: 'row' }, ...[5, 10, 20].map((v) => button(`${v / 10} ms`,
        () => run(() => native('camera.exposure', { value: v })), v === 10))),
      el('div', { className: 'row' }, el('span', { textContent: 'Gain' }),
        ...[['Low', 0], ['Medium', 50], ['High', 100]].map(([name, v]) => button(name,
          () => run(() => native('camera.gain', { value: v })))))),
    step('3. Calibrate the lens (once per camera)', every('lens'),
      el('p', { textContent: 'Hold the printed checkerboard in front of the camera. Capture 12 or more views: near, far, tilted, and in every corner.' }),
      el('div', { className: 'row' }, button('Print targets', () => run(() => native('print'))),
        ...cams.flatMap((c) => [
          button(`Capture ${c.slot + 1} (${c.views})`, () => run(() => native('lens.capture', { slot: c.slot })), true),
          button(`Finish ${c.slot + 1}`, () => run(() => native('lens.solve', { slot: c.slot }))),
        ]))),
    step('4. Place the floor markers (every setup)', every('placed'),
      el('p', { textContent: 'Lay marker T where the tee will stand and marker F toward center field, arrows pointing at center field. Measure between their centers.' }),
      el('div', { className: 'row' },
        el('label', {}, 'Distance between centers, inches ',
          el('input', { id: 'spacing', type: 'number', value: localStorage.getItem('hitlab.spacing') || '40', min: 20, max: 80, step: 0.25 })),
        button('Find markers', () => run(() => {
          const inches = Number(document.getElementById('spacing').value);
          localStorage.setItem('hitlab.spacing', inches);
          return native('place', { spacing: inches * 0.0254 });
        }), true))),
    step('5. Find the ball', every('tee'),
      el('p', { textContent: 'Swap marker T for the tee, put a ball on it, then click the ball in each picture above.' }),
      clickMode ? '' : el('div', { className: 'row' }, button('Click the ball', () => { clickMode = true; render(); }, true))),
    el('p', { role: 'status', textContent: message }),
    el('div', { className: 'row' },
      button('Start hitting', () => run(async () => {
        await native('arm');
        document.getElementById('setup').close();
      }), true),
      el('label', { className: 'row' }, el('input', {
        type: 'checkbox', checked: localStorage.getItem('hitlab.clips') === '1',
        onchange: (e) => { localStorage.setItem('hitlab.clips', e.target.checked ? '1' : '0'); native('clips', { on: e.target.checked }); },
      }), 'Save camera clips of each swing on this Mac, for tuning (newest 20, up to 2 GB)')),
  );
}

function pick(cam, e) {
  if (!clickMode) return;
  const r = e.target.getBoundingClientRect();
  run(() => native('tee', { slot: cam.slot, u: (e.clientX - r.left) / r.width, v: (e.clientY - r.top) / r.height }));
}

export async function openSetup() {
  message = '';
  clickMode = false;
  if (!isApp) {
    body().replaceChildren(el('p', { className: 'fine', textContent: 'Cameras need the HitLab Mac app. This browser version runs demo swings only.' }));
    return;
  }
  await native('preview', { on: true });
  await refresh();
}

export function onCameraMessage(m) {
  if (m.type === 'preview') {
    const img = document.getElementById(`cam-${m.slot}`);
    if (img) img.src = `data:image/jpeg;base64,${m.jpeg}`;
  }
}
