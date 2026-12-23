// The 3D ballpark. Scene units are feet: +x toward right field, +y up, -z toward centre.
import * as THREE from './vendor/three.module.js';

export const FIELDS = {
  '8U': { label: '8U', base: 60, mound: 40, line: 150, center: 150, wall: 4 },
  '10U': { label: '10U', base: 60, mound: 46, line: 200, center: 200, wall: 5 },
  '12U': { label: '12U', base: 70, mound: 50, line: 225, center: 225, wall: 6 },
  '14U': { label: '14U', base: 80, mound: 54, line: 250, center: 275, wall: 6 },
  HS: { label: 'High school', base: 90, mound: 60.5, line: 300, center: 330, wall: 8 },
  MLB: { label: 'Big league size', base: 90, mound: 60.5, line: 330, center: 400, wall: 10 },
};

/// Fence distance at a spray angle in degrees (0 = straightaway centre).
export function fenceAt(field, sprayDeg) {
  const k = Math.min(1, Math.abs(sprayDeg) / 45);
  return field.center + (field.line - field.center) * k * k * (3 - 2 * k);
}

const polar = (dist, deg) => {
  const a = (deg * Math.PI) / 180;
  return [Math.sin(a) * dist, -Math.cos(a) * dist];
};

function random(seed) {
  return () => ((seed = (seed * 16807) % 2147483647) - 1) / 2147483646;
}

function paintGround(field) {
  const size = 4096, span = field.center + 150, behind = 70;
  const canvas = document.createElement('canvas');
  canvas.width = canvas.height = size;
  const g = canvas.getContext('2d');
  const px = size / span;
  g.setTransform(px, 0, 0, px, size / 2, size - behind * px); // draw in feet, home at origin

  g.fillStyle = '#3f7134';
  g.fillRect(-span, -span, span * 2, span * 2);

  const fan = (scale, extra = 0) => {
    g.beginPath();
    g.moveTo(0, 0);
    for (let d = -45; d <= 45; d += 1) g.lineTo(...polar(fenceAt(field, d) * scale + extra, d));
    g.closePath();
  };
  // Mowed outfield: alternating bands that fan out from the plate.
  g.save();
  g.beginPath();
  g.moveTo(-70, 40); g.lineTo(70, 40);
  for (let d = 52; d >= -52; d -= 1) g.lineTo(...polar(fenceAt(field, d), d));
  g.closePath();
  g.clip();
  g.fillStyle = '#4c8a3c';
  g.fillRect(-span, -span, span * 2, span * 2);
  g.fillStyle = '#5a9a47';
  const band = Math.max(14, field.center / 16);
  for (let i = -30; i < 30; i += 2) g.fillRect(i * band, -span, band, span * 2);
  g.fillStyle = 'rgba(255,255,255,.045)';
  for (let i = -30; i < 30; i += 2) g.fillRect(-span, i * band, span * 2, band);
  g.restore();

  // Warning track.
  g.strokeStyle = '#a9713f';
  g.lineWidth = 12;
  g.beginPath();
  for (let d = -45; d <= 45; d += 1) g.lineTo(...polar(fenceAt(field, d) - 6, d));
  g.stroke();

  // Infield dirt, then the grass diamond inside it.
  const b = field.base, diag = b * Math.SQRT2, dirt = '#b57b48';
  g.save();
  fan(1);
  g.clip();
  g.fillStyle = dirt;
  g.beginPath();
  g.arc(0, -field.mound, b * 1.055, 0, Math.PI * 2);
  g.fill();
  g.restore();
  g.fillStyle = dirt;
  g.beginPath(); g.arc(0, 0, 13, 0, Math.PI * 2); g.fill();
  g.save();
  g.translate(0, -diag / 2);
  g.rotate(Math.PI / 4);
  const inner = b - 6;
  g.fillStyle = '#549443';
  g.beginPath(); g.roundRect(-inner / 2, -inner / 2, inner, inner, 9); g.fill();
  g.restore();
  g.fillStyle = dirt;
  g.beginPath(); g.arc(0, 0, 13, 0, Math.PI * 2); g.fill();
  g.beginPath(); g.arc(0, -field.mound, 9, 0, Math.PI * 2); g.fill();
  for (const [x, z] of [polar(b, 45), polar(b, -45), [0, -diag]]) {
    g.beginPath(); g.arc(x, z, 9, 0, Math.PI * 2); g.fill();
  }

  // Dirt speckle keeps the close-up from looking flat.
  const rnd = random(11);
  for (let i = 0; i < 5000; i++) {
    const r = Math.sqrt(rnd()) * 13, a = rnd() * 7;
    g.fillStyle = rnd() > 0.5 ? 'rgba(80,45,20,.16)' : 'rgba(255,225,190,.13)';
    g.fillRect(Math.cos(a) * r, Math.sin(a) * r, 0.18, 0.18);
  }

  // Chalk.
  g.strokeStyle = g.fillStyle = '#f7f4ea';
  g.lineWidth = 0.45;
  for (const d of [-45, 45]) {
    g.beginPath(); g.moveTo(...polar(2, d)); g.lineTo(...polar(field.line, d)); g.stroke();
  }
  g.lineWidth = 0.3;
  for (const s of [-1, 1]) g.strokeRect(s > 0 ? 1.2 : -5.2, -3.5, 4, 6.5);
  g.beginPath();
  g.moveTo(0, 0.7); g.lineTo(0.7, 0); g.lineTo(0.7, -0.7); g.lineTo(-0.7, -0.7); g.lineTo(-0.7, 0);
  g.fill();
  g.fillRect(-1, -field.mound - 0.25, 2, 0.5);

  const texture = new THREE.CanvasTexture(canvas);
  texture.colorSpace = THREE.SRGBColorSpace;
  texture.anisotropy = 16;
  const ground = new THREE.Mesh(new THREE.PlaneGeometry(span, span), new THREE.MeshLambertMaterial({ map: texture }));
  ground.rotation.x = -Math.PI / 2;
  ground.position.z = behind - span / 2;
  return ground;
}

function label(text, height) {
  const canvas = document.createElement('canvas');
  canvas.width = 256; canvas.height = 128;
  const g = canvas.getContext('2d');
  g.font = '700 118px "DIN Condensed", "Avenir Next Condensed", sans-serif';
  g.textAlign = 'center'; g.textBaseline = 'middle';
  g.fillStyle = '#f2e6bf';
  g.fillText(text, 128, 70);
  const map = new THREE.CanvasTexture(canvas);
  map.colorSpace = THREE.SRGBColorSpace;
  return new THREE.Mesh(new THREE.PlaneGeometry(height * 2, height),
    new THREE.MeshBasicMaterial({ map, transparent: true }));
}

function strip(field, radius, y0, y1, material, from = -45, to = 45) {
  const pos = [], idx = [];
  const n = 90;
  for (let i = 0; i <= n; i++) {
    const d = from + ((to - from) * i) / n;
    const [xa, za] = polar(radius(d, 0), d), [xb, zb] = polar(radius(d, 1), d);
    pos.push(xa, y0, za, xb, y1, zb);
    if (i < n) idx.push(i * 2, i * 2 + 2, i * 2 + 1, i * 2 + 1, i * 2 + 2, i * 2 + 3);
  }
  const geo = new THREE.BufferGeometry();
  geo.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3));
  geo.setIndex(idx);
  geo.computeVertexNormals();
  return new THREE.Mesh(geo, material);
}

function crowdStands(field, group) {
  const rnd = random(5);
  const concrete = new THREE.MeshLambertMaterial({ color: '#6f7a78', side: THREE.DoubleSide });
  const deck = (start, rise, run, base) => {
    group.add(strip(field, (d, top) => fenceAt(field, d) + start + top * run, base, base + rise, concrete, -58, 58));
    const seats = [];
    for (let row = 0; row < rise / 2.6; row++) {
      const back = start + (row * 2.6 * run) / rise;
      for (let d = -57; d < 57; d += (2.3 / (field.center + back)) * 57.3) {
        if (rnd() < 0.18) continue;
        seats.push([d, back, base + row * 2.6]);
      }
    }
    const mesh = new THREE.InstancedMesh(new THREE.BoxGeometry(1.5, 2.2, 1.2),
      new THREE.MeshLambertMaterial(), seats.length);
    const m = new THREE.Matrix4(), c = new THREE.Color();
    const palette = ['#1f4e3d', '#1f4e3d', '#e9e2cf', '#b8382e', '#27496d', '#d9b44a', '#8b9591', '#3a3f45'];
    seats.forEach(([d, back, y], i) => {
      const [x, z] = polar(fenceAt(field, d) + back, d);
      m.makeRotationY((-d * Math.PI) / 180).setPosition(x, y + 1.6, z);
      mesh.setMatrixAt(i, m);
      mesh.setColorAt(i, c.set(palette[(rnd() * palette.length) | 0]));
    });
    group.add(mesh);
  };
  deck(10, 34, 62, 9);
  deck(66, 40, 58, 56);
  // Light towers.
  const steel = new THREE.MeshLambertMaterial({ color: '#59635f' });
  const lamp = new THREE.MeshBasicMaterial({ color: '#fffbe6' });
  for (const d of [-40, -15, 15, 40]) {
    const [x, z] = polar(fenceAt(field, d) + 132, d);
    const pole = new THREE.Mesh(new THREE.BoxGeometry(3, 170, 3), steel);
    pole.position.set(x, 85, z);
    const bank = new THREE.Mesh(new THREE.BoxGeometry(34, 16, 2), lamp);
    bank.position.set(x, 172, z);
    bank.lookAt(0, 60, 0);
    group.add(pole, bank);
  }
}

function parkTrees(field, group) {
  const rnd = random(21), n = 230;
  const crown = new THREE.InstancedMesh(new THREE.IcosahedronGeometry(1, 1),
    new THREE.MeshLambertMaterial({ flatShading: true }), n);
  const trunk = new THREE.InstancedMesh(new THREE.CylinderGeometry(0.8, 1.1, 14, 6),
    new THREE.MeshLambertMaterial({ color: '#5b4632' }), n);
  const m = new THREE.Matrix4(), c = new THREE.Color();
  for (let i = 0; i < n; i++) {
    const d = -72 + rnd() * 144;
    const [x, z] = polar(fenceAt(field, d) + 28 + rnd() * 90, d);
    const s = 11 + rnd() * 11;
    m.makeScale(s, s * (1 + rnd() * 0.4), s).setPosition(x, s + 8, z);
    crown.setMatrixAt(i, m);
    crown.setColorAt(i, c.setHSL(0.27 + rnd() * 0.07, 0.36, 0.2 + rnd() * 0.11));
    trunk.setMatrixAt(i, m.makeTranslation(x, 7, z));
  }
  group.add(trunk, crown);
}

export function buildField(field) {
  const group = new THREE.Group();
  const far = new THREE.Mesh(new THREE.CircleGeometry(2400, 48), new THREE.MeshLambertMaterial({ color: '#3f7134' }));
  far.rotation.x = -Math.PI / 2;
  far.position.y = -0.6;
  group.add(far, paintGround(field));

  const wall = new THREE.MeshLambertMaterial({ color: '#174534', side: THREE.DoubleSide });
  const cap = new THREE.MeshBasicMaterial({ color: '#f0c43c', side: THREE.DoubleSide });
  const at = (d) => fenceAt(field, d);
  group.add(strip(field, at, 0, field.wall, wall), strip(field, at, field.wall, field.wall + 0.6, cap));

  const pole = new THREE.MeshBasicMaterial({ color: '#f0c43c' });
  for (const d of [-45, 45]) {
    const [x, z] = polar(field.line, d);
    const mesh = new THREE.Mesh(new THREE.CylinderGeometry(0.35, 0.35, field.wall * 5, 8), pole);
    mesh.position.set(x, field.wall * 2.5, z);
    group.add(mesh);
  }
  for (const d of [-40, 0, 40]) {
    const text = label(String(Math.round(fenceAt(field, d === 0 ? 0 : 45))), field.wall * 0.85);
    const [x, z] = polar(fenceAt(field, d) - 0.7, d);
    text.position.set(x, field.wall * 0.5, z);
    text.lookAt(0, field.wall * 0.5, 0);
    group.add(text);
  }

  const mound = new THREE.Mesh(new THREE.SphereGeometry(16, 32, 12), new THREE.MeshLambertMaterial({ color: '#b57b48' }));
  mound.position.set(0, -15.15, -field.mound);
  mound.scale.set(0.95, 1, 0.95);
  group.add(mound);
  const white = new THREE.MeshLambertMaterial({ color: '#fdfaf0' });
  for (const [x, z] of [polar(field.base, 45), polar(field.base, -45), [0, -field.base * Math.SQRT2]]) {
    const bag = new THREE.Mesh(new THREE.BoxGeometry(1.5, 0.35, 1.5), white);
    bag.position.set(x, 0.18, z);
    bag.rotation.y = Math.PI / 4;
    group.add(bag);
  }
  if (field.center >= 320) crowdStands(field, group);
  else parkTrees(field, group);
  return group;
}

export function dispose(group) {
  group.traverse((o) => {
    o.geometry?.dispose();
    if (o.material) { o.material.map?.dispose(); o.material.dispose(); }
    if (o.isInstancedMesh) o.dispose();
  });
}

export class Ballpark {
  constructor(canvas) {
    this.renderer = new THREE.WebGLRenderer({ canvas, antialias: true });
    this.renderer.setPixelRatio(Math.min(devicePixelRatio, 2));
    this.scene = new THREE.Scene();
    this.scene.fog = new THREE.Fog('#c9dfe8', 500, 2000);
    this.scene.add(new THREE.HemisphereLight('#dff0ff', '#6d7d52', 2.1));
    const sun = new THREE.DirectionalLight('#fff0cf', 2.2);
    sun.position.set(-300, 500, 250);
    this.scene.add(sun, this.sky());
    this.camera = new THREE.PerspectiveCamera(52, 1, 0.5, 5000);
    this.look = new THREE.Vector3();
    this.home();

    this.ball = new THREE.Mesh(new THREE.SphereGeometry(1, 24, 16), new THREE.MeshBasicMaterial({ color: '#ffffff' }));
    this.shadow = new THREE.Mesh(new THREE.CircleGeometry(1, 24),
      new THREE.MeshBasicMaterial({ color: '#000', transparent: true, opacity: 0.35, depthWrite: false }));
    this.shadow.rotation.x = -Math.PI / 2;
    this.ball.visible = this.shadow.visible = false;
    this.scene.add(this.ball, this.shadow);
    this.clock = new THREE.Clock();
    new ResizeObserver(() => this.resize()).observe(canvas.parentElement);
    this.resize();
    this.renderer.setAnimationLoop(() => this.frame());
  }

  sky() {
    return new THREE.Mesh(new THREE.SphereGeometry(2600, 32, 16), new THREE.ShaderMaterial({
      side: THREE.BackSide, depthWrite: false, fog: false,
      vertexShader: 'varying vec3 p; void main(){ p = position; gl_Position = projectionMatrix * modelViewMatrix * vec4(position,1.); }',
      fragmentShader: `varying vec3 p; void main(){ float h = clamp(normalize(p).y * 1.9, 0., 1.);
        vec3 c = mix(vec3(.80,.89,.92), vec3(.22,.47,.72), pow(h, .65));
        gl_FragColor = vec4(c, 1.); }`,
    }));
  }

  home() {
    this.cameraGoal = new THREE.Vector3(0, 8.5, 24);
    this.lookGoal = new THREE.Vector3(0, -12, -130);
    this.camera.position.copy(this.cameraGoal);
    this.look.copy(this.lookGoal);
  }

  resize() {
    const { clientWidth: w, clientHeight: h } = this.renderer.domElement.parentElement;
    if (!w || !h) return;
    this.renderer.setSize(w, h, false);
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
  }

  setField(field) {
    if (this.group) { this.scene.remove(this.group); dispose(this.group); }
    this.field = field;
    this.group = buildField(field);
    this.scene.add(this.group);
    this.clear();
  }

  clear() {
    if (this.trail) { this.scene.remove(this.trail); this.trail.geometry.dispose(); this.trail.material.dispose(); }
    this.trail = this.play = null;
    this.ball.visible = this.shadow.visible = false;
    this.home();
  }

  /// path: [[x, y, z, seconds]] in scene feet. Resolves when the ball comes to rest.
  fly(path) {
    this.clear();
    this.trail = this.ribbon(path);
    this.scene.add(this.trail);
    this.ball.visible = this.shadow.visible = true;
    return new Promise((resolve) => { this.play = { path, t: 0, resolve }; });
  }

  ribbon(path) {
    const points = path.map((p) => new THREE.Vector3(p[0], p[1], p[2]));
    const line = new THREE.CatmullRomCurve3(points);
    const geo = new THREE.TubeGeometry(line, path.length * 2, 0.45, 6, false);
    const material = new THREE.MeshBasicMaterial({ color: '#ffe27a', transparent: true, opacity: 0.85 });
    // Fade the part of the trail that passes close to the viewer.
    material.onBeforeCompile = (shader) => {
      shader.fragmentShader = shader.fragmentShader.replace('#include <opaque_fragment>',
        'diffuseColor.a *= smoothstep(18., 95., 1. / gl_FragCoord.w);\n#include <opaque_fragment>');
    };
    const mesh = new THREE.Mesh(geo, material);
    geo.setDrawRange(0, 0);
    return mesh;
  }

  frame() {
    const dt = Math.min(0.05, this.clock.getDelta());
    const play = this.play;
    if (play) {
      play.t += dt;
      const { path } = play;
      let i = 1;
      while (i < path.length - 1 && path[i][3] < play.t) i++;
      const a = path[i - 1], b = path[i];
      const k = Math.min(1, Math.max(0, (play.t - a[3]) / Math.max(1e-6, b[3] - a[3])));
      const x = a[0] + (b[0] - a[0]) * k, y = a[1] + (b[1] - a[1]) * k, z = a[2] + (b[2] - a[2]) * k;
      const size = Math.max(0.35, this.camera.position.distanceTo(this.ball.position) * 0.0055);
      this.ball.position.set(x, Math.max(y, size * 0.6), z);
      this.ball.scale.setScalar(size);
      this.shadow.position.set(x, 0.12, z);
      this.shadow.scale.setScalar(size * 1.2);
      const total = this.trail.geometry.index.count;
      this.trail.geometry.setDrawRange(0, Math.floor((total * (i - 1 + k)) / (path.length - 1) / 6) * 6);
      const far = Math.hypot(x, z);
      this.lookGoal.set(x * 0.85, y * 0.75 - 6, Math.min(-60, z));
      this.cameraGoal.set(x * 0.3 + Math.min(16, far * 0.12), 9 + far * 0.07, 24 - far * 0.42);
      if (play.t >= path[path.length - 1][3]) { this.play = null; play.resolve(); }
    }
    const ease = 1 - Math.exp(-dt * 2.6);
    this.camera.position.lerp(this.cameraGoal, ease);
    this.look.lerp(this.lookGoal, ease * 1.2 > 1 ? 1 : ease * 1.2);
    this.camera.lookAt(this.look);
    this.renderer.render(this.scene, this.camera);
  }
}
