// SPDX-License-Identifier: MIT
// What both 3D pictures share: the renderer with its glow, a size that follows the machine's speed, and noise.
import * as T from './lib/three-cannon.js'

export const noise = /* glsl */`
  float sq(float x){ return x * x; } float pw(float a, float b){ return pow(max(a, 1e-5), b); }
  float hash(vec2 p){ vec3 q = fract(vec3(p.xyx) * .1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
  float hash3(vec3 p){ p = fract(p * .1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }
  float vn(vec3 p){ vec3 i = floor(p), f = fract(p); f = f * f * (3. - 2. * f);
    return mix(mix(mix(hash3(i), hash3(i + vec3(1,0,0)), f.x), mix(hash3(i + vec3(0,1,0)), hash3(i + vec3(1,1,0)), f.x), f.y), mix(mix(hash3(i + vec3(0,0,1)), hash3(i + vec3(1,0,1)), f.x), mix(hash3(i + vec3(0,1,1)), hash3(i + 1.), f.x), f.y), f.z); }
  float fbm3(vec3 p){ return vn(p) * .54 + vn(p * 2.13 + 7.1) * .29 + vn(p * 4.31 + 3.7) * .17; }`

export class Screen {
  constructor(canvas, scene, camera, { small, bloom, alpha = false }) {
    const r = this.renderer = new T.WebGLRenderer({ canvas, antialias: false, alpha, stencil: false, powerPreference: 'high-performance' })
    r.toneMapping = T.ACESFilmicToneMapping; r.toneMappingExposure = 1.12; r.shadowMap.enabled = true; r.shadowMap.type = T.PCFShadowMap
    this.max = Math.min(devicePixelRatio, small ? 1.6 : 1.75); this.scale = Math.min(this.max, 1.4)
    this.composer = new T.EffectComposer(r, new T.WebGLRenderTarget(4, 4, { type: T.HalfFloatType, samples: small ? 2 : 4 }))
    this.composer.addPass(new T.RenderPass(scene, camera)); this.composer.addPass(new T.UnrealBloomPass(new T.Vector2(4, 4), ...bloom)); this.composer.addPass(new T.OutputPass())
    this.slow = 0; this.fast = 0; this.skip = 30; this.w = this.h = 0
  }
  resize(w, h) { this.w = w; this.h = h; this.composer.setPixelRatio(this.scale); this.renderer.setPixelRatio(this.scale); this.renderer.setSize(w, h, false); this.composer.setSize(w, h) }
  /** hold skips the drawing while a check runs the clock forward. */
  draw(dt) { if (!this.hold) this.composer.render(dt) }
  /** Draws fewer or more pixels to stay smooth on whatever this runs on. */
  adapt(raw) {
    if (raw > 0.25 || this.skip-- > 0) return false
    if (raw > 1 / 42) { this.slow++; this.fast = 0 } else { this.fast++; this.slow = Math.max(0, this.slow - 0.5) }
    if (this.slow > 24 && this.scale > 0.65) { this.scale = Math.max(0.65, this.scale * 0.82); if (this.raised) this.max = this.scale } else if (this.fast > 400 && this.scale < this.max) { this.scale = Math.min(this.max, this.scale + 0.2); this.raised = true } else return false
    this.slow = this.fast = 0; this.skip = 30; return true
  }
}
