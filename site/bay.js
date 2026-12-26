// SPDX-License-Identifier: MIT
// The top of the page: a cargo bay at life size where you lift, throw, pull and slam the crates, as MEVR does by hand
// gesture. Everything in it is made here in code. No game art.
import * as T from './lib/three-cannon.js'
import { Screen, noise } from './screen.js'

const V = T.Vector3, rnd = (a = 1, b = 0) => b + Math.random() * (a - b), clamp = T.MathUtils.clamp
const VIOLET = new T.Color(0.42, 0.24, 1.0), AMBER = new T.Color(1.0, 0.42, 0.1)

// ---- Crates: a frame of rounded beams round inset, ribbed panels, with corner castings, latches and a status light.
const KINDS = [
  { size: [1.5, 0.66, 0.74], count: 5, ribs: 5, label: 0 },
  { size: [0.82, 0.82, 0.82], count: 6, ribs: 2, label: 1 },
  { size: [0.62, 0.4, 0.46], count: 6, ribs: 0, label: 2 },
]
function crateGeometry({ size: [w, h, d], ribs, label }) {
  const parts = [], add = (sx, sy, sz, x, y, z, tone, r = 0.008, light = 0, seg = 1) => {
    const g = new T.RoundedBoxGeometry(sx, sy, sz, seg, Math.min(r, sx / 2.1, sy / 2.1, sz / 2.1)); g.translate(x, y, z)
    const n = g.attributes.position.count, c = new Float32Array(n * 3); for (let i = 0; i < n; i++) { c[i * 3] = tone; c[i * 3 + 1] = light; c[i * 3 + 2] = 0 }
    g.setAttribute('part', new T.BufferAttribute(c, 3)); g.deleteAttribute('uv'); parts.push(g)
  }
  const b = 0.06, X = w / 2 - b / 2, Y = h / 2 - b / 2, Z = d / 2 - b / 2, in_ = 0.024
  add(w - in_ * 2, h - in_ * 2, d - in_ * 2, 0, 0, 0, 0.55, 0.01)
  for (const s of [-1, 1]) for (const t of [-1, 1]) {
    add(w - 0.02, b, b, 0, s * Y, t * Z, 1, 0.012, 0, 2); add(b, h - 0.02, b, s * X, 0, t * Z, 1, 0.012, 0, 2); add(b, b, d - 0.02, s * X, t * Y, 0, 1, 0.012, 0, 2)
    for (const u of [-1, 1]) { add(b * 1.55, b * 1.55, b * 1.55, s * (w / 2 - b * 0.7), t * (h / 2 - b * 0.7), u * (d / 2 - b * 0.7), 0.3, 0.014, 0, 2) }
  }
  for (const t of [-1, 1]) {
    for (let i = 0; i < ribs; i++) { const x = ribs === 1 ? 0 : (i / (ribs - 1) - 0.5) * (w - 0.42); if (label === 0 && t === 1 && Math.abs(x) < 0.2) continue; add(0.036, h - 0.18, 0.02, x, 0, t * (d / 2 - 0.014), 0.8) }
    add(0.02, 0.05, Math.min(0.26, d * 0.42), t * (w / 2 - 0.012), 0.06, 0, 0.25, 0.006); add(0.028, 0.02, Math.min(0.2, d * 0.34), t * (w / 2 + 0.002), 0.06, 0, 1, 0.006)
    add(0.09, 0.055, 0.02, t * w * 0.3, h / 2 - 0.085, d / 2 + 0.002, 0.25, 0.006); add(0.05, 0.03, 0.02, t * w * 0.3, h / 2 - 0.085, d / 2 + 0.01, 1, 0.006)
  }
  add(w - 0.24, 0.012, d - 0.24, 0, h / 2 - 0.02, 0, 0.8); add(0.075, 0.016, 0.012, w * 0.5 - 0.15, -h / 2 + 0.1, d / 2 + 0.002, 0, 0.004, 1)
  return T.mergeGeometries(parts)
}
function labels() {
  const c = document.createElement('canvas'); c.width = 1024; c.height = 512; const g = c.getContext('2d'); g.fillStyle = g.strokeStyle = '#fff'
  const font = (px, w = 700) => { g.font = `${w} ${px}px Saira, sans-serif` }
  const hex = (x, y, r) => { g.lineWidth = r * 0.17; g.lineJoin = g.lineCap = 'round'; g.beginPath(); for (let i = 0; i < 6; i++) g.lineTo(x + r * Math.sin(i * Math.PI / 3), y - r * Math.cos(i * Math.PI / 3)); g.closePath(); g.stroke(); g.beginPath(); g.moveTo(x - r * 0.42, y + r * 0.14); g.lineTo(x, y - r * 0.4); g.lineTo(x + r * 0.42, y + r * 0.14); g.stroke(); g.beginPath(); g.moveTo(x - r * 0.24, y + r * 0.46); g.lineTo(x + r * 0.24, y + r * 0.46); g.stroke() }
  hex(90, 128, 66); font(120); g.fillText('MEVR', 184, 150); font(34, 500); g.fillText('CARGO  0314', 188, 200)
  font(210); g.fillText('07', 560, 208); g.fillRect(560, 26, 260, 12); font(32, 500); g.fillText('LIFT WITH CARE', 846 - 280, 62 + 178 + 8)
  hex(150, 384, 88); font(44, 600); g.fillText('FRAGILE', 270, 400)
  for (let i = 0; i < 9; i++) { g.beginPath(); const x = 540 + i * 50; g.moveTo(x, 440); g.lineTo(x + 24, 440); g.lineTo(x + 54, 330); g.lineTo(x + 30, 330); g.fill() }
  // Worn away in places
  g.globalCompositeOperation = 'destination-out'; for (let i = 0; i < 900; i++) { g.globalAlpha = rnd(0.7); g.fillRect(rnd(1024), rnd(512), rnd(9, 1), rnd(3, 1)) }
  const t = new T.CanvasTexture(c); t.anisotropy = 8; return t
}
const CELLS = [[0, 0.5, 0.5, 0.5], [0.5, 0.5, 0.36, 0.5], [0, 0, 0.5, 0.5]]

const wear = /* glsl */`
  ${noise}
  varying vec3 vO; varying vec3 vPart; varying float vSeed; varying float vGlow; varying vec3 vHalf;
  float edgeOf(vec3 p, vec3 h){ vec3 d = h - abs(p); float a = min(d.x, min(d.y, d.z)); float c = max(d.x, max(d.y, d.z)); float m = d.x + d.y + d.z - a - c; return a + m; }`

function crateMaterial(time) {
  const m = new T.MeshStandardMaterial({ color: 0xffffff, metalness: 0.55, roughness: 0.55, envMapIntensity: 1 })
  m.onBeforeCompile = s => {
    s.uniforms.time = time
    s.vertexShader = s.vertexShader.replace('#include <common>', `#include <common>
      attribute vec3 part; attribute vec2 state; attribute vec3 halfSize; varying vec3 vO; varying vec3 vPart; varying float vSeed; varying float vGlow; varying vec3 vHalf;`)
      .replace('#include <begin_vertex>', `#include <begin_vertex>\n vO = position; vPart = part; vSeed = state.x; vGlow = state.y; vHalf = halfSize;`)
    s.fragmentShader = s.fragmentShader.replace('#include <common>', `#include <common>\n uniform float time; ${wear}`)
      .replace('#include <color_fragment>', `#include <color_fragment>
        vec3 q = vO * 1.0 + vSeed * 7.3; float g1 = fbm3(q * 5.), g2 = fbm3(q * 23.), e = edgeOf(vO, vHalf);
        vec3 paint = mix(vec3(.115, .125, .14), vec3(.235, .1, .034), step(.66, fract(vSeed * 3.77))); paint = mix(paint, vec3(.05, .075, .105), step(.36, fract(vSeed * 5.13)) * step(fract(vSeed * 3.77), .66));
        vec3 frame = vec3(.052, .056, .064); vec3 col = mix(paint * (.75 + .5 * vPart.x), frame, step(.9, vPart.x)); col = mix(col, vec3(.03), step(vPart.x, .28));
        float worn = smoothstep(.055, .004, e + (g2 - .5) * .075 + (g1 - .5) * .05); worn = max(worn, smoothstep(.71, .76, g2) * .55);
        float dirt = smoothstep(.42, .75, g1) * .55 + smoothstep(.12, -.02, vO.y + vHalf.y) * .35;
        col = mix(col, vec3(.42, .43, .45), worn * .8); col *= 1. - dirt * .55; diffuseColor.rgb = col;`)
      .replace('#include <roughnessmap_fragment>', `float roughnessFactor = clamp(.5 + (g2 - .5) * .5 + dirt * .3 - worn * .16, .2, .95);`)
      .replace('#include <metalnessmap_fragment>', `float metalnessFactor = mix(.25, 1., max(worn, step(.9, vPart.x) * .5));`)
      .replace('#include <emissivemap_fragment>', `#include <emissivemap_fragment>
        totalEmissiveRadiance += vPart.y * mix(vec3(3.2, 1.1, .2), vec3(1.6, 1., 5.), smoothstep(0., .4, vGlow));
        float fr = pw(1. - abs(dot(normalize(vViewPosition), normal)), 2.2), flow = pw(1. - abs(2. * fbm3(vO * 3.1 + vec3(0., -time * .5, time * .28) + vSeed * 9.) - 1.), 14.);
        totalEmissiveRadiance += vec3(.34, .2, 1.) * vGlow * (fr * 1.5 + flow * (.35 + fr) * 1.5 + .05);`)
  }
  return m
}
/** The skin of light round a crate that is being held. */
function auraMaterial(time) {
  return new T.ShaderMaterial({
    transparent: true, depthWrite: false, blending: T.AdditiveBlending, side: T.FrontSide, uniforms: { time },
    vertexShader: `attribute vec2 state; attribute vec3 halfSize; varying vec3 vP, vN, vE; varying float vGlow, vSeed; uniform float time; ${noise}
      void main(){ vP = position; vGlow = state.y; vSeed = state.x; vec3 n = normal; float w = fbm3(position * 3.2 + vec3(0., -time * 1.6, 0.) + vSeed * 5.);
        vec4 p = modelMatrix * instanceMatrix * vec4(position + n * (.035 + w * .12 * vGlow), 1.); vN = normalize(mat3(modelMatrix) * mat3(instanceMatrix) * n); vE = normalize(cameraPosition - p.xyz); gl_Position = projectionMatrix * viewMatrix * p; }`,
    fragmentShader: `varying vec3 vP, vN, vE; varying float vGlow, vSeed; uniform float time; ${noise}
      void main(){ if (vGlow < .01) discard; float f = 1. - abs(dot(normalize(vN), normalize(vE))); float n = fbm3(vP * vec3(6., 2.6, 6.) + vec3(time * .3, -time * 1.7, 0.) + vSeed * 11.), wisp = pw(1. - abs(2. * n - 1.), 9.);
        float a = (pw(f, 2.1) * (.35 + .5 * n) + wisp * (.1 + .4 * f)) * vGlow; gl_FragColor = vec4(mix(vec3(.2, .09, .95), vec3(.7, .58, 1.6), wisp) * a, 1.); }`,
  })
}

// ---- The bay round them
function floorTextures() {
  const N = 1024, c = document.createElement('canvas'); c.width = c.height = N; const g = c.getContext('2d')
  g.fillStyle = 'rgb(118,118,118)'; g.fillRect(0, 0, N, N)
  for (let i = 0; i < 260; i++) { const r = rnd(150, 20), x = rnd(N), y = rnd(N), v = rnd(1) < 0.5 ? 70 : 190; for (const ox of [-N, 0, N]) for (const oy of [-N, 0, N]) { const k = g.createRadialGradient(x + ox, y + oy, 0, x + ox, y + oy, r); k.addColorStop(0, `rgba(${v},${v},${v},.11)`); k.addColorStop(1, `rgba(${v},${v},${v},0)`); g.fillStyle = k; g.fillRect(x + ox - r, y + oy - r, r * 2, r * 2) } }
  g.lineCap = 'round'; for (let i = 0; i < 340; i++) { const x = rnd(N), y = rnd(N), a = rnd(6.3), l = rnd(130, 8); g.strokeStyle = `rgba(${rnd(1) < 0.7 ? '215,215,215' : '40,40,40'},${rnd(0.2, 0.03)})`; g.lineWidth = rnd(1.8, 0.5); g.beginPath(); g.moveTo(x, y); g.quadraticCurveTo(x + Math.cos(a) * l * 0.5 + rnd(9), y + Math.sin(a) * l * 0.5, x + Math.cos(a) * l, y + Math.sin(a) * l); g.stroke() }
  g.fillStyle = 'rgb(235,235,235)'; for (const p of [0, N / 2]) { g.fillRect(0, p - 2, N, 5); g.fillRect(p - 2, 0, 5, N) }
  const rough = new T.CanvasTexture(c)
  const h = document.createElement('canvas'); h.width = h.height = N; const q = h.getContext('2d'); q.fillStyle = '#999'; q.fillRect(0, 0, N, N)
  q.fillStyle = '#000'; for (const p of [0, N / 2]) { q.fillRect(0, p - 3, N, 7); q.fillRect(p - 3, 0, 7, N) }
  q.fillStyle = '#d8d8d8'; for (const x of [28, N / 2 - 28, N / 2 + 28, N - 28]) for (const y of [28, N / 2 - 28, N / 2 + 28, N - 28]) { q.beginPath(); q.arc(x, y, 7, 0, 7); q.fill() }
  const bump = new T.CanvasTexture(h)
  for (const t of [rough, bump]) { t.wrapS = t.wrapT = T.RepeatWrapping; t.repeat.set(9, 9); t.anisotropy = 8 }
  return { rough, bump }
}
function boxes(list, material, seg = 1) {
  const g = T.mergeGeometries(list.map(([w, h, d, x, y, z, rz = 0]) => { const b = new T.RoundedBoxGeometry(w, h, d, seg, Math.min(0.03, w / 3, h / 3, d / 3)); if (rz) b.rotateZ(rz); b.translate(x, y, z); return b }))
  const m = new T.Mesh(g, material); m.receiveShadow = true; return m
}

export class Bay {
  constructor(canvas, { calm, small }) {
    this.calm = calm; this.small = small; this.time = { value: 0 }
    const scene = this.scene = new T.Scene(), camera = this.camera = new T.PerspectiveCamera(42, 1, 0.05, 400)
    this.screen = new Screen(canvas, scene, camera, { small, bloom: [0.34, 0.6, 1] }); const { renderer } = this.screen
    scene.fog = new T.FogExp2(0x0b0a12, 0.034); renderer.setClearColor(0x050509)
    this.lights(renderer); this.room(); this.crates(); this.effects()
    this.look = { x: 0, y: 0 }; this.shake = 0; this.idle = 0; this.used = false; this.last = null; this.turn = 0
    this.pointer = new T.Vector2(); for (let i = 0; i < 150; i++) this.world.step(1 / 60)
  }

  lights(renderer) {
    // What the metal reflects: a dark hall with cool strips overhead, a warm glow through the open door and a little violet.
    const e = new T.Scene(), put = (w, h, x, y, z, r, g, b) => { const m = new T.Mesh(new T.PlaneGeometry(w, h), new T.MeshBasicMaterial({ color: new T.Color(r, g, b), side: T.DoubleSide })); m.position.set(x, y, z); m.lookAt(0, 0, 0); e.add(m) }
    e.add(new T.Mesh(new T.SphereGeometry(30, 16, 12), new T.MeshBasicMaterial({ color: new T.Color(0.018, 0.018, 0.026), side: T.BackSide })))
    for (const z of [-7, -1, 5]) for (const x of [-4, 4]) put(0.5, 6, x, 9, z, 5, 5.6, 6.6)
    put(16, 5, 0, 4, -18, 1.5, 0.62, 0.22); put(3, 9, 14, 4, 0, 0.35, 0.3, 0.9); put(3, 9, -14, 4, 4, 0.5, 0.6, 0.8)
    const p = new T.PMREMGenerator(renderer); this.scene.environment = p.fromScene(e, 0.02).texture; this.scene.environmentIntensity = 0.62; p.dispose()
    const key = new T.SpotLight(0xdfe9ff, 150, 22, 0.62, 0.7, 1.7); key.position.set(-1.6, 6.6, 3.2); key.target.position.set(2.2, 0, -1.6); key.castShadow = true
    key.shadow.mapSize.setScalar(this.small ? 1024 : 2048); key.shadow.bias = -0.0002; key.shadow.normalBias = 0.02; key.shadow.radius = 5; key.shadow.camera.near = 2; key.shadow.camera.far = 16
    const sun = new T.DirectionalLight(0xff8a42, 1.15); sun.position.set(6, 3.1, -14); sun.target.position.set(1, 0, 0)
    this.held = new T.PointLight(0x7a55ff, 0, 9, 1.6); this.held.position.set(2, 1.6, -1)
    this.hand = new T.PointLight(0x7a55ff, 1.2, 4, 1.8); this.scene.add(key, key.target, sun, sun.target, this.held, this.hand)
  }

  room() {
    const { rough, bump } = floorTextures(), S = this.scene
    const floor = new T.Mesh(new T.PlaneGeometry(36, 36), new T.MeshStandardMaterial({ color: 0x101115, metalness: 0.6, roughness: 0.98, roughnessMap: rough, bumpMap: bump, bumpScale: 1.4 }))
    floor.rotation.x = -Math.PI / 2; floor.receiveShadow = true; S.add(floor)
    const steel = new T.MeshStandardMaterial({ color: 0x17181d, metalness: 0.75, roughness: 0.52 }), dark = new T.MeshStandardMaterial({ color: 0x0c0d10, metalness: 0.5, roughness: 0.75 })
    const glow = c => new T.MeshBasicMaterial({ color: c, fog: false }), frame = [], panel = [], strip = [], amber = []
    const back = -9.2, L = -7.5, R = 10.5, top = 5.6
    // The door: posts, a header and the shutter rolled up above it
    frame.push([0.7, top, 0.9, -4.4, top / 2, back], [0.7, top, 0.9, 8.4, top / 2, back], [14, 0.8, 1, 2, top - 0.3, back], [14, 0.16, 0.6, 2, 0.08, back + 0.1])
    for (let i = 0; i < 5; i++) panel.push([12.2, 0.26, 0.14, 2, top - 0.86 - i * 0.29, back - 0.1 + (i % 2) * 0.03])
    panel.push([6, top + 1, 0.4, -7.6, top / 2, back], [5, top + 1, 0.4, 11.2, top / 2, back])
    // Side walls and ceiling: ribs, panels between them, pipes and light strips
    for (let i = 0; i < 6; i++) {
      const z = back + 1.6 + i * 2.5
      for (const [x, s] of [[L, 1], [R, -1]]) {
        frame.push([0.5, top + 0.6, 0.42, x, top / 2, z]); frame.push([1.5, 0.3, 0.42, x + s * 0.62, top - 0.18, z, s * 0.62])
        panel.push([0.12, 1.5, 1.9, x - s * 0.12, 0.9, z + 1.25], [0.12, 1.5, 1.9, x - s * 0.12, 2.55, z + 1.25], [0.12, 1.2, 1.9, x - s * 0.12, 4.05, z + 1.25], [0.22, 0.1, 2.1, x + s * 0.06, 1.7, z + 1.25], [0.3, 0.34, 0.5, x + s * 0.1, 2.5, z + 0.9])
        amber.push([0.04, 0.05, 0.34, x + s * 0.27, 1.15, z])
      }
      frame.push([R - L, 0.42, 0.36, (L + R) / 2, top + 0.16, z])
      for (const x of [-2.2, 1.8, 5.8]) { panel.push([0.5, 0.12, 1.7, x, top - 0.02, z + 1.25]); strip.push([0.16, 0.04, 1.5, x, top - 0.09, z + 1.25]) }
    }
    for (const [x, y] of [[L + 0.3, 3.4], [L + 0.34, 3.62], [R - 0.3, 3.5], [R - 0.36, 3.24]]) { const p = new T.Mesh(new T.CylinderGeometry(0.07, 0.07, 18, 12), steel); p.rotation.x = Math.PI / 2; p.position.set(x, y, back + 8); S.add(p) }
    S.add(boxes(frame, steel), boxes(panel, dark), boxes(strip, glow(new T.Color(1.5, 1.75, 2.1))), boxes(amber, glow(new T.Color(2.6, 0.95, 0.2))))
    // Painted lane on the floor
    const c = document.createElement('canvas'); c.width = 1024; c.height = 64; const g = c.getContext('2d'); g.fillStyle = '#d98a2b'; for (let i = -1; i < 17; i++) { g.beginPath(); g.moveTo(i * 64, 64); g.lineTo(i * 64 + 32, 64); g.lineTo(i * 64 + 64, 0); g.lineTo(i * 64 + 32, 0); g.fill() }
    g.globalCompositeOperation = 'destination-out'; for (let i = 0; i < 2200; i++) { g.globalAlpha = rnd(1); g.fillRect(rnd(1024), rnd(64), rnd(14, 1), rnd(3, 1)) }
    const lane = new T.CanvasTexture(c); lane.colorSpace = T.SRGBColorSpace; lane.anisotropy = 8
    const paint = new T.Mesh(new T.PlaneGeometry(12, 0.42), new T.MeshStandardMaterial({ map: lane, transparent: true, roughness: 0.7, metalness: 0.1, polygonOffset: true, polygonOffsetFactor: -2 })); paint.rotation.x = -Math.PI / 2; paint.position.set(2, 0.004, back + 1.25); paint.receiveShadow = true; S.add(paint)
    // Outside: stars and the edge of a world with its sun just under it
    const sky = new T.Mesh(new T.PlaneGeometry(90, 44), new T.ShaderMaterial({ fog: false, depthWrite: false, uniforms: { time: this.time }, vertexShader: 'varying vec2 vUv; void main(){ vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.); }',
      fragmentShader: `varying vec2 vUv; uniform float time; ${noise}
        void main(){ vec2 p = (vUv - .5) * vec2(90., 44.); vec2 g = floor(p * 5.), f = fract(p * 5.) - .5; float h = hash(g), s = step(.972, h) * smoothstep(.16, 0., length(f - (vec2(hash(g + 3.), hash(g + 7.)) - .5) * .6)) * (.35 + 1.5 * pw(hash(g + 11.), 6.));
          vec3 c = vec3(.012, .011, .022) + fbm3(vec3(p * .07, 3.)) * vec3(.035, .016, .05) + s * vec3(.85, .9, 1.);
          vec2 m = p - vec2(9., -62.); float r = length(m), R = 56.5, d = r - R; float side = smoothstep(-.42, .5, m.x / r + .12);
          float air = exp(-max(d, 0.) * .62) * step(0., d) + smoothstep(-3.6, 0., d) * step(d, 0.) * .85; vec3 warm = mix(vec3(.5, .13, .34), vec3(1.9, .74, .24), side);
          vec3 land = vec3(.012, .012, .02) + fbm3(vec3(m * .24, 9.)) * vec3(.05, .026, .03) * (.3 + side); c = mix(c, land, step(d, 0.)); c += air * warm * (.16 + 1.25 * pw(side, 2.4)); c += vec3(3.4, 2.1, 1.1) * exp(-abs(d) * 3.2) * pw(side, 5.) * .8;
          gl_FragColor = vec4(c, 1.); }` })); sky.position.set(4, 9, -46); S.add(sky)
  }

  crates() {
    const world = this.world = new T.World({ gravity: new T.Vec3(0, -9.82, 0), allowSleep: true }); world.broadphase = new T.SAPBroadphase(world); world.solver.iterations = 14
    const stuff = new T.Stuff('crate'); world.addContactMaterial(new T.ContactMaterial(stuff, stuff, { friction: 0.45, restitution: 0.12 }))
    const wall = (x, y, z, ax, ay, az, a) => { const b = new T.Body({ mass: 0, material: stuff, shape: new T.Plane() }); b.position.set(x, y, z); b.quaternion.setFromAxisAngle(new T.Vec3(ax, ay, az), a); world.addBody(b) }
    wall(0, 0, 0, 1, 0, 0, -Math.PI / 2); wall(0, 0, -7.4, 0, 1, 0, 0); wall(0, 0, 1.35, 0, 1, 0, Math.PI); wall(-0.75, 0, 0, 0, 1, 0, Math.PI / 2); wall(6.6, 0, 0, 0, 1, 0, -Math.PI / 2)
    const at = [[[0.9, 0.34, -2.1, 0.2], [3.1, 0.34, -1.5, -0.35], [2.9, 0.34, -3.4, 0.1], [3.0, 1.02, -3.4, 0.16], [4.9, 0.34, -2.7, 1.3]], [[1.6, 0.42, -3.7, 0.1], [1.65, 1.25, -3.65, 0.4], [4.5, 0.42, -4.4, 0.7], [0.3, 0.42, -4.6, 0.2], [3.9, 0.42, -0.35, 0.5], [5.4, 0.42, -4.2, 0.2]], [[3.2, 0.88, -1.5, 0.3], [1.0, 0.88, -2.1, -0.2], [1.95, 0.21, -1.0, 0.8], [2.6, 0.21, -0.35, -0.5], [4.95, 0.88, -2.7, 0.4], [0.2, 0.21, -1.0, 0.4]]]
    this.items = []; const mat = crateMaterial(this.time), aura = auraMaterial(this.time), ink = new T.MeshStandardMaterial({ alphaMap: labels(), color: 0xc9c4ba, transparent: true, roughness: 0.75, metalness: 0, polygonOffset: true, polygonOffsetFactor: -2 }); let seed = 0
    this.kinds = KINDS.map((k, i) => {
      const [w, h, d] = k.size, g = crateGeometry(k), n = k.count, state = new T.InstancedBufferAttribute(new Float32Array(n * 2), 2).setUsage(T.DynamicDrawUsage), half = new T.InstancedBufferAttribute(new Float32Array(n * 3).map((_, j) => k.size[j % 3] / 2), 3)
      const shell = new T.RoundedBoxGeometry(w, h, d, 4, 0.08); for (const x of [g, shell]) { x.setAttribute('state', state); x.setAttribute('halfSize', half) }
      const [u, v, uw, vh] = CELLS[k.label], s = Math.min(w * 0.42, 0.44), sign = new T.PlaneGeometry(s, s * 0.5 * (0.5 / uw)); sign.translate(k.label === 0 ? 0 : 0, k.label === 1 ? 0.02 : 0, d / 2 + (k.label === 2 ? -0.02 : -0.01)); const uv = sign.attributes.uv; for (let j = 0; j < 4; j++) uv.setXY(j, u + uv.getX(j) * uw, v + uv.getY(j) * vh)
      const mesh = new T.InstancedMesh(g, mat, n), skin = new T.InstancedMesh(shell, aura, n), mark = new T.InstancedMesh(sign, ink, n); mesh.castShadow = mesh.receiveShadow = true; mark.receiveShadow = true
      for (const m of [mesh, skin, mark]) { m.frustumCulled = false; m.instanceMatrix.setUsage(T.DynamicDrawUsage); this.scene.add(m) }
      for (let j = 0; j < n; j++) {
        const [x, y, z, a] = at[i][j], body = new T.Body({ mass: w * h * d * 60, material: stuff, shape: new T.Box(new T.Vec3(w / 2, h / 2, d / 2)), allowSleep: true, sleepSpeedLimit: 0.12, sleepTimeLimit: 0.6 }); body.position.set(x, y, z); body.quaternion.setFromAxisAngle(new T.Vec3(0, 1, 0), a); world.addBody(body)
        state.setX(j, (++seed * 0.618) % 1); this.items.push({ body, i: j, kind: i, glow: 0, want: 0, r: Math.hypot(w, h, d) / 2, phase: rnd(6.28), act: null, t: 0, landed: true })
      }
      return { mesh, skin, mark, state }
    })
  }

  effects() {
    // Strands of biotic light from your hand to whatever you hold
    const n = this.strandCount = this.small ? 18 : 30, seg = 40, g = new T.InstancedBufferGeometry(), p = new T.PlaneGeometry(1, 2, seg, 1); g.index = p.index; g.setAttribute('position', p.attributes.position)
    this.to = new T.InstancedBufferAttribute(new Float32Array(n * 4), 4).setUsage(T.DynamicDrawUsage); g.setAttribute('to', this.to); g.setAttribute('seed', new T.InstancedBufferAttribute(new Float32Array(n).map(() => rnd()), 1)); g.instanceCount = n
    this.from = { value: new V(0.4, 0.7, 3.6) }
    const strands = new T.Mesh(g, new T.ShaderMaterial({ transparent: true, depthWrite: false, blending: T.AdditiveBlending, side: T.DoubleSide, uniforms: { time: this.time, from: this.from },
      vertexShader: `attribute vec4 to; attribute float seed; uniform vec3 from; uniform float time; varying float u, v, a, sd; ${noise}
        vec3 path(float s){ vec3 b = to.xyz, m = mix(from, b, .5) + vec3((fract(seed * 7.1) - .5) * 2.4, .5 + fract(seed * 3.3) * 1.3, 0.); vec3 q = mix(mix(from, m, s), mix(m, b, s), s);
          float w = sin(s * 3.14159); return q + w * .16 * vec3(sin(s * 9. + time * 3.1 + seed * 40.), sin(s * 7. - time * 3.7 + seed * 23.), cos(s * 8. + time * 2.6 + seed * 31.)); }
        void main(){ u = position.x + .5; v = position.y; a = to.w; sd = seed; vec3 c = path(u), t = normalize(path(min(u + .02, 1.02)) - path(u - .02)); vec3 side = normalize(cross(t, cameraPosition - c));
          c += side * v * (.012 + .03 * fract(seed * 5.7)) * (.35 + sin(u * 3.14159)); gl_Position = projectionMatrix * viewMatrix * vec4(c, 1.); }`,
      fragmentShader: `varying float u, v, a, sd; uniform float time; ${noise}
        void main(){ float core = exp(-v * v * 7.), n = fbm3(vec3(u * 7. - time * 2.8, sd * 30., time * .4)); float k = core * smoothstep(.34, .66, n) * a * smoothstep(0., .18, u) * smoothstep(1.02, .9, u); gl_FragColor = vec4(mix(vec3(.26, .13, 1.), vec3(.9, .8, 1.7), core * core * smoothstep(.55, .75, n)) * k * .95, 1.); }` })); strands.frustumCulled = false; this.scene.add(strands)
    // The slam: a ring running out over the floor and dust thrown up behind it
    this.rings = Array.from({ length: 6 }, () => { const u = { age: { value: 9 }, time: this.time }; const m = new T.Mesh(new T.PlaneGeometry(7, 7), new T.ShaderMaterial({ transparent: true, depthWrite: false, blending: T.AdditiveBlending, uniforms: u, vertexShader: 'varying vec2 vUv; void main(){ vUv = uv * 2. - 1.; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.); }',
      fragmentShader: `varying vec2 vUv; uniform float age, time; ${noise} void main(){ float r = length(vUv), e = 1. - exp(-age * 3.4), n = fbm3(vec3(vUv * 7., age * 2.)); float k = exp(-sq((r - e * .92 + (n - .5) * .1) * 15.)) * exp(-age * 3.6) + exp(-r * 9.) * exp(-age * 9.) * 2.; gl_FragColor = vec4(vec3(.42, .28, 1.3) * k * 1.7 * smoothstep(1., .85, r), 1.); }` })); m.rotation.x = -Math.PI / 2; m.position.y = 0.012; m.visible = false; this.scene.add(m); return { m, u } })
    const D = this.dustCount = this.small ? 260 : 620, dg = new T.BufferGeometry(); this.dust = { pos: new Float32Array(D * 3), vel: new Float32Array(D * 3), life: new Float32Array(D * 2), next: 0 }
    dg.setAttribute('position', new T.BufferAttribute(this.dust.pos, 3).setUsage(T.DynamicDrawUsage)); dg.setAttribute('life', new T.BufferAttribute(this.dust.life, 2).setUsage(T.DynamicDrawUsage)); this.px = { value: 1 }
    this.dustMesh = new T.Points(dg, new T.ShaderMaterial({ transparent: true, depthWrite: false, blending: T.AdditiveBlending, uniforms: { px: this.px }, vertexShader: 'attribute vec2 life; varying vec2 vL; uniform float px; void main(){ vL = life; vec4 p = viewMatrix * vec4(position, 1.); gl_PointSize = px * (vL.y > .5 ? .03 : .16) * max(vL.x, 0.) / -p.z; gl_Position = projectionMatrix * p; }',
      fragmentShader: 'varying vec2 vL; void main(){ float d = length(gl_PointCoord - .5); if (vL.x <= 0. || d > .5) discard; float a = smoothstep(.5, 0., d); gl_FragColor = vec4((vL.y > .5 ? vec3(.7, .5, 1.9) * a * a * 1.7 : vec3(.1, .09, .11) * a) * min(vL.x * 1.6, 1.), 1.); }' })); this.dustMesh.frustumCulled = false; this.scene.add(this.dustMesh)
    // Motes in the light
    const M = this.small ? 90 : 220, mg = new T.BufferGeometry(), mp = new Float32Array(M * 3); for (let i = 0; i < M; i++) mp.set([rnd(9, -5), rnd(4.4, 0.2), rnd(3, -8)], i * 3); mg.setAttribute('position', new T.BufferAttribute(mp, 3))
    const motes = new T.Points(mg, new T.ShaderMaterial({ transparent: true, depthWrite: false, blending: T.AdditiveBlending, uniforms: { px: this.px, time: this.time }, vertexShader: 'uniform float px, time; varying float a; void main(){ vec3 q = position; q += .25 * vec3(sin(time * .21 + q.y * 5.), sin(time * .17 + q.x * 4.), cos(time * .19 + q.x * 3.)); a = .5 + .5 * sin(time * .7 + q.x * 20.); vec4 p = viewMatrix * vec4(q, 1.); gl_PointSize = px * .011 / -p.z; gl_Position = projectionMatrix * p; }', fragmentShader: 'varying float a; void main(){ float d = length(gl_PointCoord - .5); gl_FragColor = vec4(vec3(.42, .4, .5) * smoothstep(.5, 0., d) * a * .5, 1.); }' })); motes.frustumCulled = false; this.scene.add(motes)
  }

  puff(x, y, z, n, spread, up, spark = 0) {
    const d = this.dust; for (let i = 0; i < n; i++) { const k = d.next = (d.next + 1) % this.dustCount, a = rnd(6.283), s = rnd(1, 0.25) * spread; d.pos.set([x + Math.cos(a) * 0.3, y + rnd(0.1), z + Math.sin(a) * 0.3], k * 3); d.vel.set([Math.cos(a) * s, rnd(1, 0.1) * up, Math.sin(a) * s], k * 3); d.life[k * 2] = rnd(1, 0.5); d.life[k * 2 + 1] = spark }
  }

  /** One of the four gestures. dir is -1 or 1 for a swipe to the side. */
  act(kind, dir = 0) {
    const focus = this.small || this.tall ? new V(1.9, 0, -2.2) : new V(2.4, 0, -2.3), held = this.items.filter(o => o.act === 'lift')
    const near = this.items.slice().sort((a, b) => a.body.position.distanceTo(focus) - b.body.position.distanceTo(focus))
    const pick = held.length && kind !== 'lift' ? held : near.slice(0, kind === 'pull' ? 7 : 8)
    if (kind === 'pull') pick.sort((a, b) => a.body.position.x - b.body.position.x)
    pick.forEach((o, i) => {
      o.body.wakeUp(); o.act = kind; o.t = 0; o.want = 1; o.landed = false; o.delay = kind === 'slam' ? 0 : i * 0.035; const p = o.body.position
      if (kind === 'lift') o.goal = new V(p.x + (p.x - focus.x) * 0.12, 1.15 + (i % 4) * 0.36 + rnd(0.2), p.z * 0.9 - 0.1)
      if (kind === 'pull') o.goal = new V(0.55 + i * 0.62, 0.95 + ((i * 3) % 4) * 0.34, -0.15 - (i % 2) * 0.55)
      if (kind === 'throw') o.push = new V((dir || 0.25) * rnd(3.2, 1.4), rnd(4.2, 2.5), -rnd(9.5, 6.5))
      if (kind === 'slam') o.goal = new V(p.x, Math.max(p.y, 1.7 + rnd(0.6)), p.z)
      o.spin = new V(rnd(1.4, -1.4), rnd(1.4, -1.4), rnd(1.4, -1.4))
    }); this.last = kind; this.idle = 0
  }

  drive(o, dt) {
    if (!o.act) { o.want = 0; return } o.t += dt; const b = o.body, t = o.t - o.delay; if (t < 0) return
    const go = (k, max) => { const v = b.velocity, e = 1 - Math.exp(-9 * dt), f = (g, p) => clamp((g - p) * k, -max, max); v.x += (f(o.goal.x, b.position.x) - v.x) * e; v.y += (f(o.goal.y, b.position.y) - v.y) * e + 9.82 * dt; v.z += (f(o.goal.z, b.position.z) - v.z) * e; const w = b.angularVelocity, s = 1 - Math.exp(-2.5 * dt); w.x += (o.spin.x * 0.6 - w.x) * s; w.y += (o.spin.y * 0.6 - w.y) * s; w.z += (o.spin.z * 0.6 - w.z) * s }
    if (o.act === 'lift') { o.goal.y += Math.sin(this.time.value * 1.6 + o.phase) * 0.0016; go(3.2, 3.4); if (t > 5.5) o.act = null }
    else if (o.act === 'pull') { go(3.4, 6); if (t > 2.1) o.act = null }
    else if (o.act === 'throw') { if (t < 0.16) { o.goal ??= new V(b.position.x, b.position.y + 0.45, b.position.z + 0.25); go(5, 3) } else { b.velocity.set(o.push.x, o.push.y, o.push.z); b.angularVelocity.set(o.spin.x * 4, o.spin.y * 3, o.spin.z * 4); this.puff(b.position.x, b.position.y, b.position.z, 8, 1.6, 1.2, 1); o.act = null; o.goal = null } }
    else if (o.act === 'slam') { if (t < 0.42) go(7, 7); else { b.velocity.set(0, -17, 0); b.angularVelocity.scale(0.3, b.angularVelocity); o.act = null; o.falling = true } }
  }

  update(dt, t) {
    this.time.value = t; const K = this.kinds
    // Until you try it yourself, it shows you
    if (!this.calm) { this.idle += dt; if (!this.used && this.idle > (this.last ? 6.2 : 1.6)) this.act(['lift', 'slam', 'pull', 'throw'][this.turn++ % 4], 0) }
    for (const o of this.items) this.drive(o, dt)
    this.world.step(1 / 60, dt, 3)
    let heldN = 0; const mid = new V(), m = new T.Matrix4(), q = new T.Quaternion(), p = new V(), one = new V(1, 1, 1); let s = 0
    for (const o of this.items) {
      const b = o.body; if (o.falling && (b.velocity.y > -6 || b.position.y < o.r * 0.6)) { o.falling = false; const free = this.rings.reduce((a, r) => (r.u.age.value > a.u.age.value ? r : a)); free.u.age.value = 0; free.m.position.set(b.position.x, 0.012, b.position.z); this.puff(b.position.x, 0.05, b.position.z, 26, 3.4, 1.1); this.puff(b.position.x, 0.08, b.position.z, 9, 3.2, 2.6, 1); this.shake = Math.min(1, this.shake + 0.35); o.act = null; for (const x of this.items) if (x !== o && !x.falling && x.act === null && x.body.position.distanceTo(b.position) < 1.6) { x.body.wakeUp(); x.body.velocity.y += rnd(1.6, 0.6) } }
      o.glow += ((o.act || o.falling ? 1 : 0) - o.glow) * (1 - Math.exp(-(o.act ? 9 : 2.6) * dt)); const k = K[o.kind]
      m.compose(p.set(b.interpolatedPosition.x, b.interpolatedPosition.y, b.interpolatedPosition.z), q.set(b.interpolatedQuaternion.x, b.interpolatedQuaternion.y, b.interpolatedQuaternion.z, b.interpolatedQuaternion.w), one)
      k.mesh.setMatrixAt(o.i, m); k.skin.setMatrixAt(o.i, m); k.mark.setMatrixAt(o.i, m); k.state.setY(o.i, o.glow)
      if (o.glow > 0.02) { heldN += o.glow; mid.addScaledVector(p, o.glow); const each = this.small ? 2 : 3; for (let j = 0; j < each && s < this.strandCount; j++) this.to.setXYZW(s++, p.x, p.y, p.z, o.act ? o.glow : o.glow * o.glow * 0.5); if (!this.calm && rnd() < dt * 5 * o.glow) this.puff(p.x, p.y, p.z, 1, 0.5, 0.7, 1) }
    }
    while (s < this.strandCount) this.to.setW(s++, 0); this.to.needsUpdate = true
    for (const k of K) { k.mesh.instanceMatrix.needsUpdate = k.skin.instanceMatrix.needsUpdate = k.mark.instanceMatrix.needsUpdate = k.state.needsUpdate = true }
    if (heldN > 0.02) this.held.position.lerp(mid.divideScalar(heldN).add(p.set(0, 0.2, 0.5)), 0.2); this.held.intensity = Math.min(heldN, 6) * 5.2
    for (const r of this.rings) { r.u.age.value += dt; r.m.visible = r.u.age.value < 1.6 }
    const d = this.dust; for (let i = 0; i < this.dustCount; i++) { if (d.life[i * 2] <= 0) continue; const spark = d.life[i * 2 + 1], drag = Math.exp(-(spark ? 1.4 : 3) * dt); d.life[i * 2] -= dt * (spark ? 0.9 : 0.55); for (let a = 0; a < 3; a++) { d.vel[i * 3 + a] *= drag; d.pos[i * 3 + a] += d.vel[i * 3 + a] * dt } }
    this.dustMesh.geometry.attributes.position.needsUpdate = this.dustMesh.geometry.attributes.life.needsUpdate = true
    // Your head: the view leans with the pointer, as it would in a headset
    const e = 1 - Math.exp(-3.5 * dt); this.look.x += (this.pointer.x - this.look.x) * e; this.look.y += (this.pointer.y - this.look.y) * e; this.shake *= Math.exp(-6 * dt); const sh = this.calm ? 0 : this.shake * 0.035, lean = this.calm ? 0 : 1
    const c = this.camera; c.position.set(this.base.x + this.look.x * 0.3 * lean + rnd(sh, -sh), this.base.y + this.look.y * 0.12 * lean + rnd(sh, -sh), this.base.z); c.lookAt(this.aim.x + this.look.x * 0.12, this.aim.y, this.aim.z)
    p.set(this.look.x, this.look.y, 0.5).unproject(c).sub(c.position).normalize().multiplyScalar(5.4).add(c.position); p.y = Math.max(p.y, 0.35); this.hand.position.copy(p)
    this.screen.draw(dt)
  }

  resize(w, h) {
    this.tall = w / h < 0.9; const c = this.camera; c.aspect = w / h; c.fov = this.tall ? 50 : 42
    this.base = this.tall ? new V(2.0, 1.9, 6.9) : new V(0.35, 1.62, 4.5); this.aim = this.tall ? new V(2.0, 1.0, -2.4) : new V(0.55, 1.12, -2.4)
    if (this.tall) c.setViewOffset(w, h, 0, h * (w / h < 0.6 ? 0.25 : 0.2), w, h); else c.clearViewOffset(); this.px.value = h * this.screen.scale * 1.3; this.from.value.set(this.tall ? 1.5 : 0.7, 0.62, this.tall ? 3.4 : 3.3); c.updateProjectionMatrix(); this.screen.resize(w, h)
  }
}
