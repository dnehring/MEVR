// SPDX-License-Identifier: MIT
// "Reach for it": a person in a headset, drawn as a hologram, with everything MEVR puts on your body in its place
// (docs/controls.md). The figure is a formula (body.js), turned into a surface when the page gets near it. No game art.
import * as T from './lib/three-cannon.js'
import { Screen, noise } from './screen.js'

const V = T.Vector3
/** Builds the body on a background thread, or here where that is not possible. */
const build = step => new Promise((done, fail) => {
  const here = () => import('./body.js').then(m => done(m.surface(step)), fail)
  try { const w = new Worker(new URL('./body.js', import.meta.url), { type: 'module' }); w.onmessage = e => { done(e.data); w.terminate() }; w.onerror = () => { w.terminate(); here() }; w.postMessage(step) } catch { here() }
})

// ---- What sits on it. Plain shapes on purpose: they show where to reach, not the game's own guns.
const part = (w, h, d, x, y, z, rx = 0) => { const g = new T.RoundedBoxGeometry(w, h, d, 1, Math.min(w, h, d) * 0.22); if (rx) g.rotateX(rx); g.translate(x, y, z); g.deleteAttribute('uv'); return g }
const GUNS = { // each along z, muzzle at +z, grip down
  pistol: [part(0.03, 0.042, 0.17, 0, 0.02, 0.03), part(0.026, 0.1, 0.042, 0, -0.045, -0.035, 0.25), part(0.02, 0.014, 0.05, 0, -0.012, 0.012)],
  shotgun: [part(0.036, 0.046, 0.36, 0, 0.02, 0.08), part(0.044, 0.044, 0.13, 0, -0.012, 0.14), part(0.028, 0.09, 0.042, 0, -0.045, -0.06, 0.3), part(0.03, 0.055, 0.14, 0, 0.005, -0.16)],
  rifle: [part(0.042, 0.07, 0.36, 0, 0.02, 0.02), part(0.026, 0.026, 0.22, 0, 0.026, 0.29), part(0.028, 0.095, 0.042, 0, -0.05, -0.08, 0.3), part(0.032, 0.075, 0.16, 0, 0.005, -0.23), part(0.026, 0.1, 0.055, 0, -0.055, 0.07, -0.15), part(0.026, 0.026, 0.1, 0, 0.075, 0.02)],
  sniper: [part(0.04, 0.06, 0.4, 0, 0.02, 0), part(0.022, 0.022, 0.44, 0, 0.026, 0.4), part(0.028, 0.09, 0.042, 0, -0.045, -0.11, 0.3), part(0.03, 0.08, 0.2, 0, 0, -0.29), part(0.036, 0.036, 0.2, 0, 0.085, 0.02)],
}
/** Name, where you reach, where the figure turns to show it, and how the thing hangs there. */
export const REACH = {
  pistol: { at: [-0.215, 0.93, 0.02], yaw: 0.75 }, rifle: { at: [-0.17, 1.55, -0.12], yaw: -2.8 }, shotgun: { at: [0.215, 0.94, 0.02], yaw: -0.75 }, sniper: { at: [0.17, 1.56, -0.12], yaw: 2.8 },
  grenade: { at: [0.085, 1.33, 0.14], yaw: -0.25 }, powers: { at: [0.262, 1.34, 0.37], yaw: -0.5 }, omni: { at: [0.27, 1.23, 0.17], yaw: -0.95 }, squad: { at: [-0.3, 0.88, 0.17], yaw: 1.0 }, voice: { at: [0.088, 1.69, 0.0], yaw: -1.05 },
}

export class Figure {
  constructor(canvas, { calm, small }) {
    this.calm = calm; this.small = small; const scene = this.scene = new T.Scene(), camera = this.camera = new T.PerspectiveCamera(30, 1, 0.1, 40)
    this.screen = new Screen(canvas, scene, camera, { small, bloom: [0.5, 0.62, 0.55] }); this.screen.renderer.setClearColor(0); this.screen.renderer.toneMappingExposure = 1
    this.u = { time: { value: 0 }, spot: { value: new V(0, -5, 0) }, spotOn: { value: 0 }, turnOn: { value: 0 } }; this.turn = new T.Group(); scene.add(this.turn); this.yaw = 0.35; this.aim = 0.35; this.spin = 0; this.picked = null; this.pointer = new T.Vector2()
    const body = new T.BufferGeometry(), u = this.u
    const vs = `varying vec3 vP, vN, vE; varying float vSlip; uniform float time; ${noise}
      void main(){ vP = position; vec3 q = position; float band = floor(q.y * 34.), tick = floor(time * 7.); float s = step(.992, hash(vec2(band, tick))) * (hash(vec2(band + 9., tick)) - .5) * .07; vSlip = abs(s) * 30.;
        vec4 w = modelMatrix * vec4(q, 1.); w.x += s; vN = normalize(mat3(modelMatrix) * normal); vE = normalize(cameraPosition - w.xyz); gl_Position = projectionMatrix * viewMatrix * w; }`
    const holo = (tint, k, extra = '') => new T.ShaderMaterial({ transparent: true, depthWrite: false, depthFunc: 3, blending: T.AdditiveBlending, uniforms: { ...u, tint: { value: tint }, on: { value: k } }, vertexShader: vs,
      fragmentShader: `varying vec3 vP, vN, vE; varying float vSlip; uniform float time, spotOn, on, turnOn; uniform vec3 tint, spot; ${noise}
        void main(){ float f = 1. - abs(dot(normalize(vN), normalize(vE))); float lines = .5 + .5 * sin(gl_FragCoord.y * 1.9); float slice = smoothstep(.36, .5, abs(fract(vP.y * 58. - time * .05) - .5));
          float sweep = exp(-sq((fract(vP.y * .42 - time * .11) - .5) * 26.)); float up = .5 + .5 * normalize(vN).y; float n = fbm3(vP * 9. + vec3(0., time * .1, 0.));
          float grow = smoothstep(vP.y * .5 - .05, vP.y * .5 + .06, turnOn * 1.1), edge = exp(-sq((turnOn * 1.1 - vP.y * .5) * 22.));
          float k = (.05 + pw(f, 1.9) * 1.05 + slice * .1 + up * .05) * (.72 + .28 * lines) * (.8 + .35 * n) + sweep * .3 + vSlip * .25; ${extra}
          float r = distance(vP, spot), ring = exp(-r * r * 90.) + exp(-sq((r - .05 - .12 * fract(time * .7)) * 60.)) * (1. - fract(time * .7)); vec3 c = tint * k * on; c += vec3(1.2, .72, .38) * ring * spotOn * (.35 + f); gl_FragColor = vec4(c * grow + tint * edge * .9 * step(.001, turnOn) * step(turnOn, .985), 1.); }` })
    const solid = new T.ShaderMaterial({ colorWrite: false, uniforms: u, vertexShader: vs, fragmentShader: 'void main(){ gl_FragColor = vec4(0.); }' }); solid.polygonOffset = true; solid.polygonOffsetFactor = 1; solid.polygonOffsetUnits = 1
    const amber = new T.Color(1.0, 0.36, 0.07); this.turn.add(new T.Mesh(body, solid), new T.Mesh(body, holo(amber, 0.9)))
    this.turn.visible = false; build(small ? 0.0115 : 0.0085).then(g => { body.setAttribute('position', new T.BufferAttribute(g.position, 3)); body.setAttribute('normal', new T.BufferAttribute(g.normal, 3)); body.setIndex(new T.BufferAttribute(g.index, 1)); this.turn.visible = true; this.triangles = g.index.length / 3 })
    // Guns and gear in their places
    this.gear = {}; const hang = (name, geo, set) => { const g = new T.Group(), m = holo(new T.Color(1.0, 0.62, 0.3), 0.75); g.add(new T.Mesh(geo, m)); set(g); this.turn.add(g); this.gear[name] = { g, m } }
    hang('pistol', T.mergeGeometries(GUNS.pistol), g => { g.position.set(-0.222, 0.93, -0.005); g.rotation.set(1.35, 0, 0.08) }); hang('shotgun', T.mergeGeometries(GUNS.shotgun), g => { g.position.set(0.222, 0.9, -0.01); g.rotation.set(1.42, 0, -0.08) })
    hang('rifle', T.mergeGeometries(GUNS.rifle), g => { g.rotation.order = 'ZYX'; g.position.set(-0.1, 1.33, -0.195); g.rotation.set(1.62, 0, 0.3) }); hang('sniper', T.mergeGeometries(GUNS.sniper), g => { g.rotation.order = 'ZYX'; g.position.set(0.1, 1.3, -0.22); g.rotation.set(1.62, 0, -0.3) })
    const ball = new T.CylinderGeometry(0.024, 0.024, 0.05, 14).toNonIndexed(); ball.deleteAttribute('uv'); hang('grenade', ball, g => g.position.set(0.085, 1.33, 0.142))
    this.flat(); this.stage()
    this.anchors = Object.fromEntries(Object.entries(REACH).map(([k, r]) => [k, new V(...r.at)]))
  }

  /** Flat light: the power wheel over the palm, the omni-tool's panel, the voice rings and the squad's arc. */
  flat() {
    const plane = (w, h, code, set) => { const on = { value: 0 }, m = new T.Mesh(new T.PlaneGeometry(w, h), new T.ShaderMaterial({ transparent: true, depthWrite: false, side: T.DoubleSide, blending: T.AdditiveBlending, uniforms: { time: this.u.time, on }, vertexShader: 'varying vec2 vUv; void main(){ vUv = uv * 2. - 1.; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.); }', fragmentShader: `varying vec2 vUv; uniform float time, on; ${noise} float box(vec2 p, vec2 b){ vec2 d = abs(p) - b; return length(max(d, 0.)) + min(max(d.x, d.y), 0.); } void main(){ vec2 p = vUv; float a = 0.; vec3 c = vec3(1., .42, .1); ${code} gl_FragColor = vec4(c * a * on, 1.); }` })); set(m); this.turn.add(m); return on }
    this.panels = {
      powers: plane(0.44, 0.44, `float r = length(p), th = atan(p.x, p.y) / 6.28318 * 6. + .5, cell = floor(th), q = abs(fract(th) - .5); float s = max(abs(r - .7) - .2, (q - .44) * r * .95); float me = step(abs(mod(cell - floor(time * .55), 6.)), .1);
        a = smoothstep(.035, 0., abs(s)) * 1.1 + step(s, 0.) * (.12 + me * .26); a += smoothstep(.03, 0., abs(r - .32)) * .5 + exp(-r * 9.) * .9; vec2 g = vec2(sin((cell) / 6. * 6.28318), cos((cell) / 6. * 6.28318)) * .7; float d = length(p - g); a += smoothstep(.02, 0., abs(d - .075)) + smoothstep(.035, .02, d) * 1.2; c = mix(c, vec3(.38, .55, 1.25), me * step(s, .03));`, m => { m.position.set(0.262, 1.37, 0.37); m.rotation.set(-0.35, 0, 0) }),
      omni: plane(0.3, 0.2, `float s = box(p * vec2(1.5, 1.), vec2(1.38, .88)); a = smoothstep(.03, 0., abs(s)) + step(s, 0.) * .1; for (int i = 0; i < 6; i++) { vec2 o = vec2(float(i - i / 3 * 3) - 1., float(i / 3) - .5); vec2 q = p * vec2(1.5, 1.) - o * vec2(.88, .84); float b = box(q, vec2(.3, .28)); a += smoothstep(.03, 0., abs(b)) * .8 + step(b, 0.) * (.12 + .5 * step(abs(float(i) - mod(floor(time * 1.1), 6.)), .1)); }`, m => { m.position.set(0.272, 1.32, 0.165); m.rotation.set(-0.5, 0.15, 0) }),
      voice: plane(0.5, 0.5, `float r = length(p); for (int i = 0; i < 3; i++) { float t = fract(time * .5 + float(i) / 3.); a += smoothstep(.035, 0., abs(r - .12 - t * .8)) * (1. - t); }`, m => { m.position.set(0.17, 1.69, 0.0); m.rotation.y = Math.PI / 2 }),
    }
    const n = 34, g = new T.BufferGeometry(), p = new Float32Array(n * 3), a = new V(-0.29, 0.86, 0.2), b = new V(-0.5, 0.01, 0.98); for (let i = 0; i < n; i++) { const t = i / (n - 1); p.set([a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t * t + 0.42 * Math.sin(t * Math.PI) * (1 - t * 0.3), a.z + (b.z - a.z) * t], i * 3) }
    g.setAttribute('position', new T.BufferAttribute(p, 3)); g.setAttribute('t', new T.BufferAttribute(new Float32Array(n).map((_, i) => i / (n - 1)), 1)); this.panels.squad = { value: 0 }; this.px = { value: 1 }
    const dots = new T.Points(g, new T.ShaderMaterial({ transparent: true, depthWrite: false, blending: T.AdditiveBlending, uniforms: { time: this.u.time, on: this.panels.squad, px: this.px }, vertexShader: 'attribute float t; varying float k; uniform float time, on, px; void main(){ float s = max(0., 1. - abs(fract(time * .6) - t) * 5.); k = .35 + s * s * 1.6; vec4 p = viewMatrix * modelMatrix * vec4(position, 1.); gl_PointSize = px * .03 / -p.z; gl_Position = projectionMatrix * p; }', fragmentShader: 'varying float k; uniform float on; void main(){ float d = length(gl_PointCoord - .5); gl_FragColor = vec4(vec3(.4, .72, 1.5) * smoothstep(.5, .1, d) * k * on, 1.); }' })); this.turn.add(dots)
    this.landing = plane(0.5, 0.5, 'float r = length(p); a = smoothstep(.04, 0., abs(r - .82)) + smoothstep(.04, 0., abs(r - .5 - .12 * sin(time * 3.))) * .7 + exp(-r * 8.); c = vec3(.4, .72, 1.5);', m => { m.position.set(-0.5, 0.012, 0.98); m.rotation.x = -Math.PI / 2 }); this.turnFlat = plane
  }

  /** The projector it stands on. */
  stage() {
    const m = new T.Mesh(new T.PlaneGeometry(3.4, 3.4), new T.ShaderMaterial({ transparent: true, depthWrite: false, blending: T.AdditiveBlending, uniforms: this.u, vertexShader: 'varying vec2 vUv; void main(){ vUv = (uv - .5) * 3.4; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.); }',
      fragmentShader: `varying vec2 vUv; uniform float time, turnOn; ${noise} void main(){ float r = length(vUv), th = atan(vUv.y, vUv.x); float a = smoothstep(.012, 0., abs(r - .52)) * 1.2 + smoothstep(.006, 0., abs(r - .6)) * .5 + smoothstep(.02, .0, abs(r - .7)) * step(.5, fract(th * 5.73 + time * .08)) * .35 + smoothstep(.006, 0., abs(r - 1.1)) * .22 * step(.12, fract(th * 1.91 - time * .02)); a += exp(-r * 3.) * .34 + smoothstep(.004, 0., abs(r - .85)) * .2; gl_FragColor = vec4(vec3(1., .38, .09) * a * turnOn, 1.); }` })); m.rotation.x = -Math.PI / 2; m.position.y = -0.005; this.scene.add(m)
    const cone = new T.Mesh(new T.CylinderGeometry(0.62, 0.5, 1.9, 48, 1, true), new T.ShaderMaterial({ transparent: true, depthWrite: false, side: T.DoubleSide, blending: T.AdditiveBlending, uniforms: this.u, vertexShader: 'varying vec2 vUv; varying vec3 vN, vE; void main(){ vUv = uv; vec4 w = modelMatrix * vec4(position, 1.); vN = normal; vE = normalize(cameraPosition - w.xyz); gl_Position = projectionMatrix * viewMatrix * w; }', fragmentShader: `varying vec2 vUv; varying vec3 vN, vE; uniform float time, turnOn; ${noise} void main(){ float f = abs(dot(normalize(vN), normalize(vE))); float n = fbm3(vec3(vUv.x * 26., vUv.y * 1.4 - time * .16, 2.)); gl_FragColor = vec4(vec3(1., .36, .08) * pw(1. - vUv.y, 2.2) * (.02 + .11 * smoothstep(.4, .8, n)) * smoothstep(0., .5, f) * turnOn, 1.); }` })); cone.position.y = 0.95; this.scene.add(cone)
  }

  pick(name) { this.picked = name; if (!name) return; this.u.spot.value.copy(this.anchors[name]); const a = REACH[name].yaw, full = Math.PI * 2; this.aim = a + Math.round((this.yaw - a) / full) * full; this.spin = 0; this.free = false }
  drag(dx) { this.aim += dx * 0.008; this.yaw += dx * 0.008; this.free = true }

  /** Where an anchor is on the canvas, 0 to 1, and whether the body is in the way. */
  place(name, out) { const p = out.copy(this.anchors[name]).applyMatrix4(this.turn.matrixWorld), away = p.z; p.project(this.camera); return { x: p.x * 0.5 + 0.5, y: 0.5 - p.y * 0.5, front: away > -0.06 } }

  update(dt, t) {
    this.u.time.value = this.calm ? 3 : t; const e = 1 - Math.exp(-4.2 * dt); if (this.triangles) this.u.turnOn.value = this.calm ? 1 : Math.min(1, this.u.turnOn.value + dt * 0.62)
    if (!this.picked && !this.free && !this.calm) this.aim += dt * 0.16
    this.yaw += (this.aim - this.yaw) * e; this.turn.rotation.y = this.yaw + this.pointer.x * 0.1; this.turn.updateMatrixWorld()
    this.u.spotOn.value += ((this.picked ? 1 : 0) - this.u.spotOn.value) * e
    for (const [k, { m }] of Object.entries(this.gear)) m.uniforms.on.value += ((k === this.picked ? 2.3 : this.picked ? 0.34 : 0.75) - m.uniforms.on.value) * e
    const shown = this.u.turnOn.value > 0.9 ? 1 : 0; for (const [k, on] of Object.entries(this.panels)) on.value += ((k === this.picked ? 1.15 : k === 'powers' && !this.picked ? 0.5 : 0) * shown - on.value) * e; this.landing.value = this.panels.squad.value
    const c = this.camera, wide = this.picked === 'squad' ? 0.8 : 0; this.zoom = (this.zoom ?? 0) + (wide - (this.zoom ?? 0)) * e; c.position.set(0, 1.22 + this.pointer.y * 0.08, this.far + this.zoom); c.lookAt(0, this.mid - this.zoom * 0.1, 0); c.updateMatrixWorld(); this.screen.draw(dt)
  }
  resize(w, h) { const c = this.camera; c.aspect = w / h; this.far = w / h < 0.62 ? 4.7 : 4.15; this.mid = 0.93; c.updateProjectionMatrix(); this.px.value = h * this.screen.scale * 1.9; this.screen.resize(w, h) }
}
