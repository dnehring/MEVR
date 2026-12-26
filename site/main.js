// SPDX-License-Identifier: MIT
// Brings the page to life where the browser can. Without this file, or with ?plain, every word is still there.
const $ = s => document.querySelector(s), root = document.documentElement, asked = new URLSearchParams(location.search)
const calm = asked.has('calm') || matchMedia('(prefers-reduced-motion: reduce)').matches
const small = Math.min(innerWidth, innerHeight) < 600

const moved = () => root.classList.toggle('moved', scrollY > 30); addEventListener('scroll', moved, { passive: true }); moved()

// The newest version, so this line is right even if the page was not touched at a release.
fetch('https://api.github.com/repos/dnehring/MEVR/releases/latest').then(r => (r.ok ? r.json() : null)).then(r => {
  const v = /^v(\d+\.\d+\.\d+)$/.exec(r?.tag_name || ''); if (v) { $('#version').textContent = `Version ${v[1]}`; $('#version').href = `https://github.com/dnehring/MEVR/releases/tag/v${v[1]}` }
}).catch(() => {})

const able = () => { try { const c = document.createElement('canvas').getContext('webgl2'); c?.getExtension('WEBGL_lose_context')?.loseContext(); return !!c } catch { return false } }

/** Draws a picture only while it is on screen. */
function run(view, canvas) {
  let raf = 0, last = 0, t = 0, seen = false
  const fit = () => { const b = canvas.getBoundingClientRect(); if (b.width && b.height) view.resize(b.width, b.height) }
  const tick = now => { raf = requestAnimationFrame(tick); const gap = (now - last) / 1000, dt = Math.min(gap, 0.05); last = now; t += dt; view.update(dt, t); view.after?.(); if (view.screen.adapt(gap)) fit() }
  const set = () => { cancelAnimationFrame(raf); if (seen && !document.hidden) { last = performance.now(); raf = requestAnimationFrame(tick) } }
  new ResizeObserver(fit).observe(canvas); new IntersectionObserver(e => { seen = e.at(-1).isIntersecting; set() }).observe(canvas); document.addEventListener('visibilitychange', set); fit()
  view.step = s => { for (let i = 0; i < s * 50; i++) { t += 0.02; view.screen.hold = i < s * 50 - 1; view.update(0.02, t) } view.after?.() }
  return view
}

async function bay() {
  await document.fonts.load("700 40px Saira").catch(() => {})
  const { Bay } = await import('./bay.js'), canvas = $('#bay'), top = $('#top'), view = run(new Bay(canvas, { calm, small }), canvas); canvas.classList.add('on'); $('#gestures').hidden = false
  const buttons = [...document.querySelectorAll('[data-act]')], act = (k, d) => { view.used = true; view.act(k, d); for (const b of buttons) b.classList.toggle('now', b.dataset.act === k); clearTimeout(act.t); act.t = setTimeout(() => buttons.forEach(b => b.classList.remove('now')), 700) }
  for (const b of buttons) b.addEventListener('click', () => act(b.dataset.act))
  top.addEventListener('pointermove', e => { if (e.pointerType !== 'touch') { const b = canvas.getBoundingClientRect(); view.pointer.set((e.clientX - b.left) / b.width * 2 - 1, 1 - (e.clientY - b.top) / b.height * 2) } }, { passive: true })
  // A swipe is a gesture: up lifts, down slams, right throws, left pulls. On a touch screen up and down scroll the page.
  let from = null; top.addEventListener('pointerdown', e => { if (e.target.closest('a, button') || e.button) return; from = [e.clientX, e.clientY]; top.classList.add('swiping') })
  const end = e => { top.classList.remove('swiping'); if (!from) return; const x = e.clientX - from[0], y = e.clientY - from[1]; from = null; if (Math.hypot(x, y) < 40) return; Math.abs(x) > Math.abs(y) ? act(x > 0 ? 'throw' : 'pull', Math.sign(x)) : act(y < 0 ? 'lift' : 'slam') }
  addEventListener('pointerup', end); addEventListener('pointercancel', () => { from = null; top.classList.remove('swiping') })
  return view
}

async function figure() {
  const { Figure, REACH } = await import('./figure.js'), canvas = $('#figure'), box = $('.figure'), pins = $('#pins'), items = [...document.querySelectorAll('#places li')], say = $('#say')
  const view = run(new Figure(canvas, { calm, small }), canvas), { Vector3 } = await import('./lib/three-cannon.js'), v = new Vector3()
  const dots = Object.fromEntries(items.map(li => { const k = li.querySelector('button').dataset.k, b = document.createElement('button'); b.type = 'button'; b.tabIndex = -1; b.title = li.querySelector('button').textContent; b.addEventListener('click', () => pick(k)); pins.append(b); return [k, b] }))
  const pick = k => { view.pick(k); for (const li of items) { const b = li.querySelector('button'), on = b.dataset.k === k; li.classList.toggle('on', on); b.setAttribute('aria-expanded', on); if (on) say.textContent = li.querySelector('p').textContent } for (const [n, d] of Object.entries(dots)) d.classList.toggle('on', n === k) }
  for (const li of items) { const b = li.querySelector('button'); b.setAttribute('aria-expanded', 'false'); b.addEventListener('click', () => pick(b.dataset.k)) }
  view.after = () => { const w = canvas.clientWidth, h = canvas.clientHeight, up = view.u.turnOn.value > 0.95; for (const [k, d] of Object.entries(dots)) { const p = view.place(k, v); d.style.transform = `translate(${(p.x * w).toFixed(1)}px, ${(p.y * h).toFixed(1)}px)`; d.style.opacity = up ? (p.front || k === view.picked ? 1 : 0.18) : 0 } }
  let x = null; box.addEventListener('pointerdown', e => { if (!e.target.closest('button')) { x = e.clientX; box.classList.add('dragging'); box.setPointerCapture(e.pointerId) } })
  box.addEventListener('pointermove', e => { if (x !== null) { view.drag(e.clientX - x); x = e.clientX } else if (e.pointerType !== 'touch') { const b = canvas.getBoundingClientRect(); view.pointer.set((e.clientX - b.left) / b.width * 2 - 1, 1 - (e.clientY - b.top) / b.height * 2) } })
  for (const n of ['pointerup', 'pointercancel']) box.addEventListener(n, () => { x = null; box.classList.remove('dragging') })
  pick('powers'); return view
}

if (!asked.has('plain') && able()) {
  root.classList.add('play'); const hand = {}; if (/^(localhost|127\.0\.0\.1)$/.test(location.hostname)) window.mevr = hand
  const fail = e => { console.warn('The 3D picture could not start:', e); root.classList.remove('play'); root.classList.add('still'); $('#gestures').hidden = true }
  bay().then(v => (hand.bay = v), fail)
  const near = new IntersectionObserver(e => { if (e.at(-1).isIntersecting) { near.disconnect(); figure().then(v => (hand.figure = v), fail) } }, { rootMargin: '900px' }); near.observe($('#reach'))
} else root.classList.add('still')
