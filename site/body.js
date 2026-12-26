// SPDX-License-Identifier: MIT
// The figure's body: a formula, turned into a surface. figure.js runs this on a background thread.
const clamp = (v, a, b) => Math.min(b, Math.max(a, v))

// ---- The body, as rounded shapes melted together. Metres, facing +z, so the figure's own left is +x.
const cap = (a, b, r0, r1 = r0, k = 0.03) => ({ t: 0, a, b, r0, r1, k }), egg = (c, r, k = 0.03) => ({ t: 1, c, r, k }), slab = (c, h, r, k = 0.008) => ({ t: 2, c, h, r, k }), band = (c, h, k = 0.004) => ({ t: 3, c, h, r: 0.006, k })
const both = f => [f(-1), f(1)]
const SHAPES = [
  egg([0, 1.315, 0], [0.168, 0.2, 0.108], 0.05), egg([0, 1.12, 0.005], [0.138, 0.17, 0.095], 0.05), egg([0, 0.965, -0.005], [0.158, 0.115, 0.112], 0.05), cap([0, 1.48, -0.012], [0, 1.6, 0.004], 0.056, 0.05),
  egg([0, 1.695, 0.008], [0.079, 0.114, 0.097], 0.03), egg([0, 1.615, 0.045], [0.05, 0.045, 0.05], 0.03), egg([0, 1.662, 0.104], [0.013, 0.022, 0.016], 0.018), egg([0, 1.622, 0.092], [0.024, 0.009, 0.012], 0.01), egg([0, 1.592, 0.078], [0.022, 0.016, 0.018], 0.02), ...both(s => egg([s * 0.081, 1.682, -0.008], [0.011, 0.03, 0.019], 0.006)),
  ...both(s => cap([s * 0.09, 1.44, 0], [s * 0.2, 1.425, -0.005], 0.062, 0.066, 0.05)),
  ...both(s => cap([s * 0.088, 0.93, 0], [s * 0.112, 0.52, 0.018], 0.084, 0.056, 0.05)), ...both(s => cap([s * 0.112, 0.52, 0.018], [s * 0.128, 0.115, -0.012], 0.056, 0.04, 0.03)),
  ...both(s => egg([s * 0.116, 0.36, -0.018], [0.052, 0.12, 0.055], 0.04)), ...both(s => cap([s * 0.13, 0.06, -0.035], [s * 0.15, 0.045, 0.135], 0.05, 0.04, 0.03)),
  // Left arm: forearm forward, palm up. Right arm: the hand just off the hip.
  cap([0.215, 1.41, -0.005], [0.292, 1.16, 0.015], 0.054, 0.044, 0.03), cap([0.292, 1.16, 0.015], [0.262, 1.185, 0.27], 0.045, 0.031, 0.02), slab([0.258, 1.19, 0.335], [0.04, 0.012, 0.045], 0.01, 0.02),
  ...[0, 1, 2, 3].map(i => cap([0.29 - i * 0.021, 1.193, 0.375], [0.294 - i * 0.023, 1.212 + (i % 3 ? 0.004 : 0), 0.45 + (i === 1 || i === 2 ? 0.012 : 0)], 0.0105, 0.0085, 0.006)), cap([0.292, 1.19, 0.31], [0.328, 1.214, 0.352], 0.0125, 0.0095, 0.012),
  cap([-0.215, 1.41, -0.005], [-0.318, 1.17, -0.035], 0.054, 0.044, 0.03), cap([-0.318, 1.17, -0.035], [-0.31, 0.985, 0.115], 0.045, 0.031, 0.02), slab([-0.306, 0.93, 0.15], [0.014, 0.042, 0.036], 0.01, 0.02),
  ...[0, 1, 2, 3].map(i => cap([-0.306, 0.895 + i * 0.004, 0.182 - i * 0.021], [-0.288, 0.845 + i * 0.006, 0.188 - i * 0.022], 0.0105, 0.009, 0.006)), cap([-0.3, 0.93, 0.18], [-0.282, 0.892, 0.212], 0.0125, 0.0095, 0.012),
  // The suit: chest and back plates, shoulders, forearms, belt, knees, shins
  egg([0, 1.36, 0.036], [0.148, 0.125, 0.092], 0.006), egg([0, 1.34, -0.05], [0.14, 0.15, 0.085], 0.006), ...both(s => egg([s * 0.232, 1.437, -0.004], [0.072, 0.07, 0.082], 0.005)), ...both(s => egg([s * 0.114, 0.535, 0.05], [0.044, 0.06, 0.036], 0.005)),
  ...both(s => cap([s * 0.12, 0.44, 0.036], [s * 0.128, 0.19, 0.014], 0.043, 0.036, 0.005)), cap([0.286, 1.166, 0.075], [0.268, 1.182, 0.225], 0.052, 0.042, 0.005), cap([-0.317, 1.13, -0.002], [-0.312, 1.02, 0.088], 0.052, 0.042, 0.005), 
  band([0, 0.985, -0.004], [0.158, 0.02, 0.117]), slab([0, 0.985, 0.112], [0.026, 0.02, 0.008], 0.007, 0.003), ...both(s => slab([s * 0.105, 0.978, 0.092], [0.02, 0.026, 0.014], 0.007, 0.003)), slab([0, 0.982, -0.118], [0.05, 0.026, 0.014], 0.009, 0.003),
  band([0, 1.487, -0.01], [0.07, 0.012, 0.066]), slab([0, 1.395, 0.118], [0.03, 0.022, 0.006], 0.008, 0.003), slab([0, 1.36, -0.13], [0.05, 0.085, 0.012], 0.012, 0.004), ...both(s => band([s * 0.1, 0.76, 0.006], [0.078, 0.01, 0.078])), ...both(s => band([s * 0.13, 0.135, -0.01], [0.052, 0.012, 0.054])),
  // The headset
  slab([0, 1.705, 0.118], [0.074, 0.036, 0.03], 0.018, 0.004), slab([0, 1.712, 0], [0.076, 0.006, 0.09], 0.012, 0.004), slab([0, 1.722, -0.098], [0.04, 0.02, 0.008], 0.012, 0.006),
].map(s => { // a ball round each, to skip the far ones
  const q = s.t === 0 ? { c: s.a.map((v, i) => (v + s.b[i]) / 2), R: Math.hypot(...s.a.map((v, i) => v - s.b[i])) / 2 + Math.max(s.r0, s.r1) } : { c: s.c, R: s.t === 1 ? Math.max(...s.r) : Math.hypot(...s.h) + s.r }; return { ...s, bc: q.c, bR: q.R } })

/** How far a point is from the skin (below 0 is inside), looking only at the shapes in the list. */
function field(x, y, z, list) {
  let d = 1
  for (const s of list) {
    const far = Math.hypot(x - s.bc[0], y - s.bc[1], z - s.bc[2]) - s.bR; if (far > d + s.k) continue; let e
    if (s.t === 0) { const [ax, ay, az] = s.a, bx = s.b[0] - ax, by = s.b[1] - ay, bz = s.b[2] - az, h = clamp(((x - ax) * bx + (y - ay) * by + (z - az) * bz) / (bx * bx + by * by + bz * bz), 0, 1); e = Math.hypot(x - ax - bx * h, y - ay - by * h, z - az - bz * h) - (s.r0 + (s.r1 - s.r0) * h) }
    else if (s.t === 1) { const [a, b, c] = s.r, px = (x - s.c[0]) / a, py = (y - s.c[1]) / b, pz = (z - s.c[2]) / c, k0 = Math.hypot(px, py, pz), k1 = Math.hypot(px / a, py / b, pz / c); e = k0 < 1e-4 ? -Math.min(a, b, c) : k0 * (k0 - 1) / k1 }
    else if (s.t === 3) { const [a, , c] = s.h, u = x - s.c[0], v = z - s.c[2], k0 = Math.hypot(u / a, v / c), k1 = Math.hypot(u / a / a, v / c / c), qx = k0 < 1e-4 ? -Math.min(a, c) : k0 * (k0 - 1) / k1, qy = Math.abs(y - s.c[1]) - s.h[1]; e = Math.hypot(Math.max(qx, 0), Math.max(qy, 0)) + Math.min(Math.max(qx, qy), 0) - s.r }
    else { const qx = Math.abs(x - s.c[0]) - s.h[0], qy = Math.abs(y - s.c[1]) - s.h[1], qz = Math.abs(z - s.c[2]) - s.h[2]; e = Math.hypot(Math.max(qx, 0), Math.max(qy, 0), Math.max(qz, 0)) + Math.min(Math.max(qx, qy, qz), 0) - s.r }
    const h = Math.max(s.k - Math.abs(d - e), 0) / s.k; d = Math.min(d, e) - h * h * s.k * 0.25
  }
  return d
}
/** Turns the formula into triangles ("surface nets"): one point per grid cell the surface passes through. The grid is
 *  worked through in blocks, and each block only looks at the few shapes near it. */
export function surface(step) {
  const lo = [-0.42, -0.02, -0.24], n = [0.84, 1.87, 0.74].map(v => Math.ceil(v / step) + 1), [X, Y, Z] = n, F = new Float32Array(X * Y * Z).fill(1), B = 8, at = (i, j, k) => i + X * (j + Y * k), half = B * step * 0.87
  const bx = Math.ceil(X / B), by = Math.ceil(Y / B), near = [], none = [], block = (i, j, k) => near[(i / B | 0) + bx * ((j / B | 0) + by * (k / B | 0))] || none
  for (let c = 0; c < Z; c += B) for (let b = 0; b < Y; b += B) for (let a = 0; a < X; a += B) {
    const x = lo[0] + (a + B / 2) * step, y = lo[1] + (b + B / 2) * step, z = lo[2] + (c + B / 2) * step, list = SHAPES.filter(s => Math.hypot(x - s.bc[0], y - s.bc[1], z - s.bc[2]) - s.bR < half + 0.06)
    near[a / B + bx * (b / B + by * (c / B))] = list; if (!list.length || field(x, y, z, list) > half + step) continue
    for (let k = c; k < Math.min(c + B, Z); k++) for (let j = b; j < Math.min(b + B, Y); j++) for (let i = a; i < Math.min(a + B, X); i++) F[at(i, j, k)] = field(lo[0] + i * step, lo[1] + j * step, lo[2] + k * step, list)
  }
  const pos = [], nor = [], idx = [], id = new Int32Array(X * Y * Z).fill(-1), E = [[0, 1], [0, 2], [0, 4], [1, 3], [1, 5], [2, 3], [2, 6], [3, 7], [4, 5], [4, 6], [5, 7], [6, 7]], h = 0.004, v = new Float32Array(8)
  for (let k = 0; k < Z - 1; k++) for (let j = 0; j < Y - 1; j++) for (let i = 0; i < X - 1; i++) {
    let m = 0; for (let c = 0; c < 8; c++) { v[c] = F[at(i + (c & 1), j + (c >> 1 & 1), k + (c >> 2))]; if (v[c] < 0) m |= 1 << c } if (m === 0 || m === 255) continue
    let x = 0, y = 0, z = 0, q = 0; for (const [a, b] of E) if ((v[a] < 0) !== (v[b] < 0)) { const t = v[a] / (v[a] - v[b]); x += (a & 1) + ((b & 1) - (a & 1)) * t; y += (a >> 1 & 1) + ((b >> 1 & 1) - (a >> 1 & 1)) * t; z += (a >> 2) + ((b >> 2) - (a >> 2)) * t; q++ }
    id[at(i, j, k)] = pos.length / 3; x = lo[0] + (i + x / q) * step; y = lo[1] + (j + y / q) * step; z = lo[2] + (k + z / q) * step; pos.push(x, y, z)
    const l = block(i, j, k), a = field(x + h, y, z, l) - field(x - h, y, z, l), b = field(x, y + h, z, l) - field(x, y - h, z, l), c = field(x, y, z + h, l) - field(x, y, z - h, l), r = Math.hypot(a, b, c) || 1; nor.push(a / r, b / r, c / r)
  }
  const quad = (a, b, c, d, f) => { if (a < 0 || b < 0 || c < 0 || d < 0) return; f ? idx.push(a, b, c, a, c, d) : idx.push(a, c, b, a, d, c) }
  for (let k = 1; k < Z - 1; k++) for (let j = 1; j < Y - 1; j++) for (let i = 1; i < X - 1; i++) {
    const s = F[at(i, j, k)] < 0
    if (s !== F[at(i + 1, j, k)] < 0) quad(id[at(i, j - 1, k - 1)], id[at(i, j, k - 1)], id[at(i, j, k)], id[at(i, j - 1, k)], s)
    if (s !== F[at(i, j + 1, k)] < 0) quad(id[at(i - 1, j, k - 1)], id[at(i - 1, j, k)], id[at(i, j, k)], id[at(i, j, k - 1)], s)
    if (s !== F[at(i, j, k + 1)] < 0) quad(id[at(i - 1, j - 1, k)], id[at(i, j - 1, k)], id[at(i, j, k)], id[at(i - 1, j, k)], s)
  }
  return { position: new Float32Array(pos), normal: new Float32Array(nor), index: new Uint32Array(idx) }
}

// Run as a background thread, so the page never waits for it.
if (typeof WorkerGlobalScope !== 'undefined') onmessage = e => { const g = surface(e.data); postMessage(g, Object.values(g).map(a => a.buffer)) }
