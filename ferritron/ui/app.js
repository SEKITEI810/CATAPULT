// CATAPULT editor — minimal: thin ring, centre readout, hairlines,
// macro mini-knobs and text cyclers along the bottom.
// Talks to the plugin only through window.ferritron.
"use strict";

const canvas = document.getElementById("panel");
const ctx = canvas.getContext("2d");

// HiDPI: draw at device resolution, lay out in logical pixels.
const DPR = window.devicePixelRatio || 1;
canvas.width = 560 * DPR;
canvas.height = 560 * DPR;
ctx.scale(DPR, DPR);

// ---- state (mirrors the plugin parameters) ----
const P = ferritron.params;
const state = {
  intensity: P.intensity.value,
  preset: Math.round(P.preset.value),
  output: P.output.value,
  mix: P.mix.value,
  space: P.space.value,
  riser: P.riser.value,
  filter: P.filter.value,
  lowkeep: P.lowkeep.value,
  levelmatch: Math.round(P.levelmatch.value),
  curve: Math.round(P.curve.value),
  delaysync: Math.round(P.delaysync.value),
  direction: Math.round(P.direction.value),
  freeze: Math.round(P.freeze.value),
  bypass: (ferritron.builtins["ferritron.bypass"]?.value ?? 0) > 0.5,
};
const PRESET_NAMES = P.preset.choices;
const PRESET_TIERS = ["Soft", "Soft", "Medium", "Medium", "Hard", "Hard", "Extreme"];
const CURVE_NAMES = ["Natural", "Linear", "Late"];
const SYNC_NAMES = ["D.8th", "8th", "1/4", "D.1/4", "16th", "8th T"];

// ---- geometry (same layout as the native GUI) ----
const KNOB = { x: 248, y: 212, r: 98, arc: 116 };
const METER = { x: 496, w: 4, top: 118, bot: 306 };
const PREV = { x: 98, y: 354, w: 44, h: 36 };
const NEXT = { x: 354, y: 354, w: 44, h: 36 };
const BYPASS = { x: 428, y: 54, w: 86, h: 24 };
const DOTX = 248, DOTY = 412, DOTGAP = 18;
const MINI = {
  y: 462, r: 12,
  xs: [76, 156, 236, 316, 396, 476],
  keys: ["mix", "space", "riser", "filter", "lowkeep", "output"],
  labels: ["MIX", "SPACE", "RISER", "FILTER", "LOW", "OUTPUT"],
  defs: [100, 100, 100, 100, 0, 0],
};
const CYC = { y: 514, w: 70, h: 34, xs: [58, 132, 206, 280, 354, 428, 502] };

const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const knobAngle = (pct) => (-135 + 270 * (pct / 110)) * Math.PI / 180;
const arcA = (deg) => (deg - 90) * Math.PI / 180;
const FONT = `"Inter Medium", "Segoe UI", system-ui, sans-serif`;
const FONT_LIGHT = `"Inter Light", "Segoe UI", system-ui, sans-serif`;

function miniRange(i) {
  return MINI.keys[i] === "output" ? [-24, 12] : [0, 100];
}

function text(x, y, s, size, align, color, tracking = 0, light = false) {
  ctx.fillStyle = color;
  ctx.font = `${size}px ${light ? FONT_LIGHT : FONT}`;
  ctx.textAlign = align;
  ctx.textBaseline = "middle";
  try { ctx.letterSpacing = `${tracking}px`; } catch (e) { /* older engines */ }
  ctx.fillText(s, x, y);
  try { ctx.letterSpacing = "0px"; } catch (e) { /* ignore */ }
  return ctx.measureText(s).width + tracking * Math.max(0, s.length - 1);
}

function drawKnob() {
  const inten = state.intensity;
  ctx.lineCap = "round";
  ctx.lineWidth = 2.5;
  ctx.strokeStyle = "#292b33";
  ctx.beginPath(); ctx.arc(KNOB.x, KNOB.y, KNOB.arc, arcA(-135), arcA(135)); ctx.stroke();
  ctx.strokeStyle = "#592b2b";
  ctx.beginPath(); ctx.arc(KNOB.x, KNOB.y, KNOB.arc, arcA(110.45), arcA(135)); ctx.stroke();
  if (inten > 0.05) {
    ctx.strokeStyle = "#3fd9c5";
    ctx.beginPath(); ctx.arc(KNOB.x, KNOB.y, KNOB.arc, arcA(-135), arcA(-135 + 270 * Math.min(inten, 100) / 110)); ctx.stroke();
    if (inten > 100) {
      ctx.strokeStyle = "#f2524d";
      ctx.beginPath(); ctx.arc(KNOB.x, KNOB.y, KNOB.arc, arcA(110.45), arcA(-135 + 270 * inten / 110)); ctx.stroke();
    }
  }
  const a0 = knobAngle(0), a1 = knobAngle(110);
  text(KNOB.x + Math.sin(a0) * (KNOB.arc + 18), KNOB.y - Math.cos(a0) * (KNOB.arc + 18), "0", 11, "center", "#737885");
  text(KNOB.x + Math.sin(a1) * (KNOB.arc + 18), KNOB.y - Math.cos(a1) * (KNOB.arc + 18), "110", 11, "center", "#737885");
  // flat disc + pointer
  ctx.fillStyle = "#16171c";
  ctx.beginPath(); ctx.arc(KNOB.x, KNOB.y, KNOB.r, 0, 2 * Math.PI); ctx.fill();
  ctx.strokeStyle = "#33363f";
  ctx.lineWidth = 1;
  ctx.beginPath(); ctx.arc(KNOB.x, KNOB.y, KNOB.r, 0, 2 * Math.PI); ctx.stroke();
  const a = knobAngle(inten);
  ctx.strokeStyle = "#eef0f5";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(KNOB.x + Math.sin(a) * 56, KNOB.y - Math.cos(a) * 56);
  ctx.lineTo(KNOB.x + Math.sin(a) * (KNOB.r - 14), KNOB.y - Math.cos(a) * (KNOB.r - 14));
  ctx.stroke();
  ctx.fillStyle = "#eef0f5";
  ctx.beginPath();
  ctx.arc(KNOB.x + Math.sin(a) * (KNOB.r - 8), KNOB.y - Math.cos(a) * (KNOB.r - 8), 2.5, 0, 2 * Math.PI);
  ctx.fill();
  // centre readout
  const w = text(KNOB.x - 8, KNOB.y - 4, inten.toFixed(1), 46, "center", "#f2f4fa", 0.5, true);
  text(KNOB.x - 8 + w / 2 + 7, KNOB.y - 4, "%", 15, "left", "#737885", 0, true);
  text(KNOB.x, KNOB.y + 26, "INTENSITY", 9.5, "center", "#737885", 3);
}

function drawMeter() {
  const h = METER.bot - METER.top;
  const fill = clamp(state.intensity / 110, 0, 1) * h;
  text(METER.x + 2, METER.top - 14, "110", 10, "center", "#737885");
  text(METER.x + 2, METER.bot + 14, "0", 10, "center", "#737885");
  ctx.fillStyle = "#292b33";
  ctx.fillRect(METER.x, METER.top, METER.w, h);
  if (!state.bypass && fill > 0.5) {
    const redH = clamp((state.intensity - 100) / 110, 0, 1) * h;
    ctx.fillStyle = "#3fd9c5";
    ctx.fillRect(METER.x, METER.bot - (fill - redH), METER.w, fill - redH);
    if (redH > 0.5) {
      ctx.fillStyle = "#f2524d";
      ctx.fillRect(METER.x, METER.bot - fill, METER.w, redH);
    }
  }
  const y100 = METER.bot - (100 / 110) * h;
  ctx.strokeStyle = "rgba(115,120,133,0.7)";
  ctx.lineWidth = 1;
  ctx.beginPath(); ctx.moveTo(METER.x - 5, y100); ctx.lineTo(METER.x - 1, y100); ctx.stroke();
  text(METER.x + 2, METER.bot + 34, "TENSION", 8.5, "center", "#737885", 2);
}

function drawMinis() {
  ctx.lineCap = "round";
  for (let i = 0; i < 6; i++) {
    const [lo, hi] = miniRange(i);
    const v = state[MINI.keys[i]];
    const frac = (v - lo) / (hi - lo);
    const angDeg = -135 + 270 * frac;
    const cx = MINI.xs[i];
    ctx.lineWidth = 2;
    ctx.strokeStyle = "#292b33";
    ctx.beginPath(); ctx.arc(cx, MINI.y, MINI.r + 5, arcA(-135), arcA(135)); ctx.stroke();
    ctx.strokeStyle = MINI.keys[i] === "output" ? "#73bfff" : "#3fd9c5";
    ctx.beginPath(); ctx.arc(cx, MINI.y, MINI.r + 5, arcA(-135), arcA(angDeg)); ctx.stroke();
    ctx.fillStyle = "#16171c";
    ctx.beginPath(); ctx.arc(cx, MINI.y, MINI.r, 0, 2 * Math.PI); ctx.fill();
    ctx.strokeStyle = "#33363f";
    ctx.lineWidth = 1;
    ctx.beginPath(); ctx.arc(cx, MINI.y, MINI.r, 0, 2 * Math.PI); ctx.stroke();
    const a = angDeg * Math.PI / 180;
    ctx.fillStyle = "#eef0f5";
    ctx.beginPath();
    ctx.arc(cx + Math.sin(a) * 7.5, MINI.y - Math.cos(a) * 7.5, 1.6, 0, 2 * Math.PI);
    ctx.fill();
    text(cx, MINI.y + 28, MINI.labels[i], 8.5, "center", "#737885", 1.8);
    const val = MINI.keys[i] === "output" ? (v >= 0 ? "+" : "") + v.toFixed(1) : Math.round(v).toString();
    text(cx, MINI.y + 42, val, 10.5, "center", "#d9dde8", 0, true);
  }
}

function drawCyclers() {
  const labels = ["DROP", "RANDOM", "CURVE", "SYNC", "DIR", "MATCH", "FREEZE"];
  const values = ["", "", CURVE_NAMES[state.curve % 3], SYNC_NAMES[state.delaysync % 6],
                  state.direction ? "Fall" : "Rise", state.levelmatch ? "On" : "Off",
                  state.freeze ? "On" : "Off"];
  for (let i = 0; i < 7; i++) {
    const cx = CYC.xs[i];
    text(cx, CYC.y + 10, labels[i], 8.5, "center", "#737885", 1.8);
    if (i >= 2) {
      const active = (i === 6 && state.freeze) || (i === 4 && state.direction);
      text(cx, CYC.y + 26, values[i], 11, "center", active ? "#f27359" : "#e0e4f0");
    }
  }
}

function drawBottom() {
  text(PREV.x + PREV.w / 2, PREV.y + PREV.h / 2, "<", 20, "center", "#9aa0b3", 0, true);
  text(NEXT.x + NEXT.w / 2, NEXT.y + NEXT.h / 2, ">", 20, "center", "#9aa0b3", 0, true);
  text(KNOB.x, 372, PRESET_NAMES[state.preset], 19, "center", "#f2f4fa");
  text(KNOB.x, 392, `${PRESET_TIERS[state.preset]}  ${state.preset + 1} / ${PRESET_NAMES.length}`, 10, "center", "#737885", 2);
  for (let i = 0; i < PRESET_NAMES.length; i++) {
    ctx.fillStyle = i === state.preset ? "#3fd9c5" : "#383b44";
    ctx.beginPath();
    ctx.arc(DOTX + (i - 3) * DOTGAP, DOTY, i === state.preset ? 3 : 2.2, 0, 2 * Math.PI);
    ctx.fill();
  }
  ctx.fillStyle = "#292b33";
  ctx.fillRect(48, 430, 464, 1);
  drawMinis();
  drawCyclers();
}

function draw() {
  ctx.fillStyle = "#101114";
  ctx.fillRect(0, 0, 560, 560);
  text(48, 44, "CATAPULT", 12, "left", "#eef0f5", 3);
  text(512, 44, "CP-110", 11, "right", "#737885", 2.4);
  const by = BYPASS.y + BYPASS.h / 2;
  if (state.bypass) {
    ctx.fillStyle = "#f2524d";
    ctx.beginPath(); ctx.arc(452, by, 2.5, 0, 2 * Math.PI); ctx.fill();
    text(512, by, "BYPASS", 10, "right", "#f2f4fa", 2.2);
  } else {
    text(512, by, "BYPASS", 10, "right", "#737885", 2.2);
  }
  drawKnob();
  drawMeter();
  drawBottom();
}

// ---- interaction ----
const inRect = (x, y, r) => x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
const inCircle = (x, y, c, r) => (x - c.x) ** 2 + (y - c.y) ** 2 <= r * r;

let rngState = 0x2545F491;
function rnd() {
  rngState ^= rngState << 13; rngState ^= rngState >>> 17; rngState ^= rngState << 5;
  return rngState >>> 0;
}
function randomize() {
  ferritron.edit("preset", rnd() % PRESET_NAMES.length);
  ferritron.edit("mix", 75 + (rnd() % 26));
  ferritron.edit("space", 30 + (rnd() % 71));
  ferritron.edit("riser", 20 + (rnd() % 81));
  ferritron.edit("filter", 40 + (rnd() % 61));
  ferritron.edit("lowkeep", rnd() % 51);
  ferritron.edit("curve", rnd() % 3);
  ferritron.edit("delaysync", rnd() % 6);
  ferritron.edit("direction", rnd() % 5 === 0 ? 1 : 0);
  ferritron.edit("freeze", 0);
}

let drag = null; // { key, startY, startVal, range, min, max, px }
function pos(e) {
  const rect = canvas.getBoundingClientRect();
  return { x: e.clientX - rect.left, y: e.clientY - rect.top };
}

canvas.addEventListener("pointerdown", (e) => {
  const { x, y } = pos(e);
  canvas.setPointerCapture(e.pointerId);
  if (inCircle(x, y, KNOB, KNOB.arc + 8)) {
    drag = { key: "intensity", startY: y, startVal: state.intensity, range: 110, min: 0, max: 110, px: 160 };
    ferritron.begin("intensity");
    return;
  }
  for (let i = 0; i < 6; i++) {
    if (inCircle(x, y, { x: MINI.xs[i], y: MINI.y }, MINI.r + 12)) {
      const [lo, hi] = miniRange(i);
      drag = { key: MINI.keys[i], startY: y, startVal: state[MINI.keys[i]], range: hi - lo, min: lo, max: hi, px: 120 };
      ferritron.begin(MINI.keys[i]);
      return;
    }
  }
  if (inRect(x, y, PREV)) {
    ferritron.edit("preset", Math.max(0, state.preset - 1));
  } else if (inRect(x, y, NEXT)) {
    ferritron.edit("preset", Math.min(PRESET_NAMES.length - 1, state.preset + 1));
  } else if (inRect(x, y, BYPASS)) {
    ferritron.edit("ferritron.bypass", state.bypass ? 0 : 1);
  } else {
    for (let i = 0; i < PRESET_NAMES.length; i++) {
      if (inCircle(x, y, { x: DOTX + (i - 3) * DOTGAP, y: DOTY }, 9)) {
        ferritron.edit("preset", i);
        return;
      }
    }
    for (let i = 0; i < 7; i++) {
      if (inRect(x, y, { x: CYC.xs[i] - CYC.w / 2, y: CYC.y, w: CYC.w, h: CYC.h })) {
        if (i === 0) ferritron.edit("intensity", 0);
        else if (i === 1) randomize();
        else if (i === 2) ferritron.edit("curve", (state.curve + 1) % 3);
        else if (i === 3) ferritron.edit("delaysync", (state.delaysync + 1) % 6);
        else if (i === 4) ferritron.edit("direction", state.direction ? 0 : 1);
        else if (i === 5) ferritron.edit("levelmatch", state.levelmatch ? 0 : 1);
        else if (i === 6) ferritron.edit("freeze", state.freeze ? 0 : 1);
        return;
      }
    }
  }
});
canvas.addEventListener("pointermove", (e) => {
  if (!drag) return;
  const { y } = pos(e);
  const range = drag.range * (e.shiftKey ? 0.1 : 1);
  const v = clamp(drag.startVal + (drag.startY - y) / drag.px * range, drag.min, drag.max);
  ferritron.set(drag.key, v);
});
canvas.addEventListener("pointerup", () => {
  if (drag) ferritron.end(drag.key);
  drag = null;
});
canvas.addEventListener("wheel", (e) => {
  const { x, y } = pos(e);
  const dir = e.deltaY < 0 ? 1 : -1;
  if (inCircle(x, y, KNOB, KNOB.arc + 8)) {
    ferritron.edit("intensity", clamp(state.intensity + dir * (e.shiftKey ? 0.2 : 2), 0, 110));
    e.preventDefault();
    return;
  }
  for (let i = 0; i < 6; i++) {
    if (inCircle(x, y, { x: MINI.xs[i], y: MINI.y }, MINI.r + 12)) {
      const [lo, hi] = miniRange(i);
      const step = (hi - lo) / 50 * (e.shiftKey ? 0.2 : 1) * dir;
      ferritron.edit(MINI.keys[i], clamp(state[MINI.keys[i]] + step, lo, hi));
      e.preventDefault();
      return;
    }
  }
}, { passive: false });
canvas.addEventListener("dblclick", (e) => {
  const { x, y } = pos(e);
  if (inCircle(x, y, KNOB, KNOB.arc + 8)) {
    ferritron.edit("intensity", 0);
    return;
  }
  for (let i = 0; i < 6; i++) {
    if (inCircle(x, y, { x: MINI.xs[i], y: MINI.y }, MINI.r + 12)) {
      ferritron.edit(MINI.keys[i], MINI.defs[i]);
      return;
    }
  }
});

ferritron.onChange((key, param) => {
  if (key === "ferritron.bypass") state.bypass = param.value > 0.5;
  else if (key in state) state[key] = (key === "intensity" || MINI.keys.includes(key)) ? param.value : Math.round(param.value);
  draw();
});

draw();
