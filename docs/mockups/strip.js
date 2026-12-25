// The bottom strip of the window (synth port, sound, level, keyboard), the same on every page.
addEventListener('DOMContentLoaded', () => setTimeout(function go(tries) {
  const root = document.querySelector('x-dc') && document.querySelector('x-dc').lastElementChild; if (!root || root.getBoundingClientRect().width < 500) { if ((tries || 0) < 40) setTimeout(() => go((tries || 0) + 1), 50); return; }
  if (document.getElementById('strip') || new URLSearchParams(location.search).has('nostrip')) return;
  [...root.querySelectorAll('div')].filter(d => d.children.length === 0 && d.textContent.trim() === 'UltraNova Controller').forEach(d => d.style.display = 'none');
  const W = root.getBoundingClientRect().width, s = document.createElement('div'); s.id = 'strip'; const cheeks = [...root.children].filter(c => c.classList.contains('wood-cheek')).map(c => getComputedStyle(c).backgroundImage);
  s.style.cssText = `position:relative;width:${W}px;height:92px;display:flex;background:linear-gradient(#26272B,#15161A);border-top:2px solid #0B0B0C;box-sizing:border-box;font-family:'Exo 2',sans-serif;user-select:none`;
  const cheek = i => `<div style="width:34px;flex:none;background-image:${(cheeks[i] || '').replace(/"/g, "'")};background-size:100% 900%;background-position:bottom"></div>`;
  const box = (l, o) => `<label style="display:flex;align-items:center;height:23px;box-sizing:border-box;border:1px solid #444A5C;border-radius:4px;background:#0B0E16;font-size:12px;color:#AEB5C2;padding:0 6px"><span style="width:44px">${l}</span><select style="flex:1;background:#0B0E16;color:#E8EAF0;border:0;outline:0;font:inherit">${o.map(x => `<option>${x}</option>`).join('')}</select></label>`;
  const at = d => (d + 60) / 63 * 100, ticks = [-60, -48, -36, -24, -12, 0].map(d => `<span style="position:absolute;top:11px;left:${at(d)}%;transform:translateX(-50%);font-size:9px;color:#9FB4E8">${d}</span>`).join('');
  s.innerHTML = cheek(0) + `<div style="width:270px;margin:6px 10px;display:flex;flex-direction:column;gap:4px;flex:none">${box('Synth', ['UltraNova', 'Off: send MIDI through the DAW'])}${box('Sound', ["The UltraNova's USB sound", 'Off'])}<div style="position:relative;height:8px;margin:3px 8px 0;background:#05070D;border-radius:2px"><i id="lv" style="position:absolute;inset:0 auto 0 0;width:0;background:linear-gradient(90deg,#6CC9F5 0 76.2%,#A43DFF 76.2% 95.2%,#FF1383 95.2%);background-size:254px 100%"></i>${ticks}</div></div><div id="kb" style="position:relative;flex:1;margin:8px 12px"></div>` + cheek(1);
  root.after(s); const kb = s.querySelector('#kb'), lv = s.querySelector('#lv'), black = n => [1, 3, 6, 8, 10].includes(n % 12); let white = 0, level = 0, down = false;
  for (let n = 36; n <= 96; n++) { const b = black(n), k = document.createElement('div'); k.style.cssText = b ? `position:absolute;z-index:2;left:${(white - .3) / 36 * 100}%;width:${.6 / 36 * 100}%;top:0;height:50px;background:#2B2D33;border:2px solid #08080A;border-top:0;box-sizing:border-box;border-radius:0 0 3px 3px` : `position:absolute;left:${white / 36 * 100}%;width:calc(${100 / 36}% - 1.5px);top:0;bottom:0;background:linear-gradient(#F1F2F4,#C6CAD1);border-radius:3px;display:flex;align-items:flex-end;justify-content:center;font-size:10px;color:#3A3B40`;
    if (!b) { white++; if (n % 12 === 0) k.textContent = 'C' + (n / 12 - 2); } const base = k.style.background, on = v => { k.style.background = v ? '#6CC9F5' : base; if (v) level = 1; }; k.onpointerdown = e => { down = true; k.releasePointerCapture(e.pointerId); on(1); }; k.onpointerenter = () => down && on(1); k.onpointerleave = k.onpointerup = () => on(0); kb.append(k); }
  addEventListener('pointerup', () => { down = false; }); setInterval(() => { if (document.hidden) return; level = down ? .88 : level * .93; lv.style.width = level * 100 + '%'; }, 40);
}, 60));

// Attack, decay, sustain and release as knobs under an envelope graph. E holds a, d, s, r (0 to 127); draw redraws the graph.
window.envKnobs = (env, E, draw) => {
  if (new URLSearchParams(location.search).has('nostrip')) return () => {};
  const src = [...document.querySelectorAll('[data-knob]')].filter(k => k.offsetWidth >= 38 && k.offsetWidth <= 50).pop(), host = env.parentElement; if (!src) return () => {};
  if (getComputedStyle(host).position === 'static') host.style.position = 'relative';
  const row = document.createElement('div'); row.style.cssText = `position:absolute;display:flex;left:${env.offsetLeft || env.getBoundingClientRect().left - host.getBoundingClientRect().left}px;top:${env.getBoundingClientRect().bottom - host.getBoundingClientRect().top + 5}px;width:${env.getBoundingClientRect().width}px`; host.appendChild(row);
  const ks = [['a', 'Attack'], ['d', 'Decay'], ['s', 'Sustain'], ['r', 'Release']].map(([k, name]) => {
    const c = document.createElement('div'); c.style.cssText = 'flex:1;text-align:center;font-size:10px;line-height:11px;color:#C5CAD6;cursor:ns-resize;touch-action:none;user-select:none'; c.dataset.own = '1'; c.title = name + ': drag up or down, wheel';
    const n = src.cloneNode(true); n.removeAttribute('data-knob'); n.style.pointerEvents = 'none'; n.style.zoom = 36 / src.offsetWidth; n.style.margin = '0 auto'; const p = n.querySelector('div[style*="rotate("]'), arc = n.querySelector('path');
    const v = document.createElement('div'); v.style.color = '#7EE3E8'; c.append(n, name, v); row.appendChild(c);
    const set = x => { E[k] = Math.max(0, Math.min(127, Math.round(x))); draw(); };
    c.addEventListener('pointerdown', e => { e.preventDefault(); e.stopPropagation(); c.setPointerCapture(e.pointerId); const y = e.clientY, s = E[k], mv = ev => set(s + (y - ev.clientY) * .6), up = () => { c.removeEventListener('pointermove', mv); c.removeEventListener('pointerup', up); }; c.addEventListener('pointermove', mv); c.addEventListener('pointerup', up); });
    c.addEventListener('wheel', e => { e.preventDefault(); set(E[k] + (e.deltaY < 0 ? 2 : -2)); }, { passive: false });
    return () => { v.textContent = E[k]; const deg = -135 + E[k] / 127 * 270; if (p) p.style.transform = `rotate(${deg}deg)`; if (arc) { const z = arc.ownerSVGElement.viewBox.baseVal.width / 2, r = z - 4, at = d => `${(z + r * Math.sin(d * Math.PI / 180)).toFixed(1)},${(z - r * Math.cos(d * Math.PI / 180)).toFixed(1)}`; arc.setAttribute('d', E[k] ? `M${at(-135)} A${r},${r} 0 ${deg > 45 ? 1 : 0} 1 ${at(deg)}` : ''); } };
  });
  return () => ks.forEach(f => f());
};
