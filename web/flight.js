// Ball flight for display. Mirrors hl_flight in Sources/BallTracker/geometry.cpp;
// scripts/check-flight.mjs compares the two. Metres in, points as [x, y, z, t]:
// x toward centre field, y toward left field, z up.
const R = 0.0368, MASS = 0.145, RHO = 1.2, CD = 0.38, G = 9.80665;
const K = (RHO * Math.PI * R * R) / (2 * MASS);
export const FT = 3.2808399;
const MPH = 2.2369363;

export function flight(mph, launchDeg, sprayDeg, startHeight = 0.75) {
  const dt = 0.002;
  const speed = mph / MPH;
  const la = (launchDeg * Math.PI) / 180, sp = (sprayDeg * Math.PI) / 180;
  const p = [0, 0, Math.max(startHeight, R)];
  const v = [speed * Math.cos(la) * Math.cos(sp), -speed * Math.cos(la) * Math.sin(sp), speed * Math.sin(la)];
  const rpm = Math.min(3000, Math.max(-1200, 80 * launchDeg)); // assumed, not measured
  const axis = [-Math.sin(sp), -Math.cos(sp), 0];
  let omega = (rpm * 2 * Math.PI) / 60;
  let t = 0, step = 0, carry = -1, hang = 0, rolling = false;
  const points = [[...p, 0]];

  while (t < 15) {
    const s = Math.hypot(...v);
    if (rolling) {
      const flat = Math.hypot(v[0], v[1]);
      if (flat < 0.3) break;
      const slowed = Math.max(0, flat - 2.5 * dt);
      v[0] *= slowed / flat; v[1] *= slowed / flat; v[2] = 0;
    } else {
      const a = v.map((c) => -K * CD * s * c);
      const S = s > 0.1 ? (R * Math.abs(omega)) / s : 0;
      if (S > 0) {
        const lift = K * (S / (0.4 + 2.32 * S)) * Math.sign(omega) * s;
        a[0] += lift * (axis[1] * v[2] - axis[2] * v[1]);
        a[1] += lift * (axis[2] * v[0] - axis[0] * v[2]);
        a[2] += lift * (axis[0] * v[1] - axis[1] * v[0]);
      }
      a[2] -= G;
      for (let i = 0; i < 3; i++) v[i] += a[i] * dt;
    }
    for (let i = 0; i < 3; i++) p[i] += v[i] * dt;
    t += dt;
    if (!rolling && p[2] <= R && v[2] < 0) {
      if (carry < 0) { carry = Math.hypot(p[0], p[1]); hang = t; }
      p[2] = R;
      v[0] *= 0.7; v[1] *= 0.7; v[2] *= -0.35;
      omega = 0;
      if (v[2] < 0.6) { rolling = true; v[2] = 0; }
    }
    if (++step % 10 === 0) points.push([...p, t]);
  }
  points.push([...p, t]);
  if (carry < 0) { carry = Math.hypot(p[0], p[1]); hang = t; }
  return { points, carry: carry * FT, total: Math.hypot(p[0], p[1]) * FT, hang };
}
