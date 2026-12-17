// Small DOM helpers shared by the views.

export const $ = id => document.getElementById(id);

const PROPS = new Set(['value', 'checked', 'disabled', 'selected', 'hidden']);

export function h(tag, attrs = {}, ...children) {
  const el = document.createElement(tag);
  for (const [key, value] of Object.entries(attrs)) {
    if (value === undefined || value === null || value === false) continue;
    if (key.startsWith('on')) el.addEventListener(key.slice(2), value);
    else if (key === 'class') el.className = value;
    else if (key === 'style' && typeof value === 'object') Object.assign(el.style, value);
    else if (PROPS.has(key)) el[key] = value;
    else el.setAttribute(key, value === true ? '' : value);
  }
  return fill(el, ...children);
}

// Replaces the content of el. Like h(), it flattens arrays and skips null, undefined and false
// (plain replaceChildren() would show them as "null" or "[object HTMLDivElement]").
export function fill(el, ...children) {
  el.replaceChildren();
  for (const child of children.flat(Infinity)) {
    if (child === null || child === undefined || child === false) continue;
    el.append(child instanceof Node ? child : String(child));
  }
  return el;
}

let toastTimer = null;
export function toast(message, isError = false) {
  const el = $('toast');
  el.textContent = message;
  el.classList.toggle('error', isError);
  el.classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.remove('show'), isError ? 6000 : 3000);
}

export const toHex = value => '#' + value.toString(16).padStart(6, '0');
export const fromHex = text => parseInt(text.slice(1), 16);

// ---------------- Touch-friendly sliders (F-APP-24) ----------------
// Native range inputs jump to the finger as soon as it touches them, even when the
// gesture turns into a scroll. On touch screens the CSS makes them ignore pointer
// events; here a slider only follows a clearly horizontal drag or reacts to a tap.
// A vertical movement is left to the browser for scrolling.

const DRAG_THRESHOLD_PX = 10;
const THUMB_PX = 28;  // matches the thumb size in app.css
const coarsePointer = matchMedia('(pointer: coarse)');

function rangeAt(x, y) {
  for (const input of document.querySelectorAll('input[type=range]')) {
    if (input.disabled) continue;
    const r = input.getBoundingClientRect();
    if (r.width > 0 && x >= r.left && x <= r.right && y >= r.top - 6 && y <= r.bottom + 6) return input;
  }
  return null;
}

function setFromX(input, x) {
  const r = input.getBoundingClientRect();
  const min = Number(input.min || 0);
  const max = Number(input.max || 100);
  const step = Number(input.step) || 1;
  const ratio = Math.min(1, Math.max(0, (x - r.left - THUMB_PX / 2) / (r.width - THUMB_PX)));
  const value = Math.min(max, Math.max(min, min + Math.round((ratio * (max - min)) / step) * step));
  if (Number(input.value) === value) return;
  input.value = value;
  input.dispatchEvent(new Event('input', { bubbles: true }));
}

export function initTouchSliders() {
  let drag = null;  // { input, x, y, id, active }
  document.addEventListener('pointerdown', e => {
    drag = null;
    if (e.pointerType === 'mouse' || !coarsePointer.matches) return;
    const input = rangeAt(e.clientX, e.clientY);
    if (input) drag = { input, x: e.clientX, y: e.clientY, id: e.pointerId, active: false };
  });
  document.addEventListener('pointermove', e => {
    if (!drag || e.pointerId !== drag.id) return;
    if (!drag.active) {
      const dx = Math.abs(e.clientX - drag.x);
      const dy = Math.abs(e.clientY - drag.y);
      if (dy > DRAG_THRESHOLD_PX && dy >= dx) {
        drag = null;  // a scroll, leave the slider alone
        return;
      }
      if (dx < DRAG_THRESHOLD_PX) return;
      drag.active = true;
      // Focused sliders are not overwritten by incoming helmet updates while dragging.
      drag.input.focus({ preventScroll: true });
    }
    setFromX(drag.input, e.clientX);
  });
  document.addEventListener('pointerup', e => {
    if (!drag || e.pointerId !== drag.id) return;
    const { input, active } = drag;
    drag = null;
    if (!active) setFromX(input, e.clientX);  // a plain tap: jump there on release
    input.dispatchEvent(new Event('change', { bubbles: true }));
  });
  document.addEventListener('pointercancel', () => { drag = null; });  // the browser took over (scroll)
}
