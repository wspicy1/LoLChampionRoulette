// sound.js — synthesized UI sounds (Web Audio). No audio files needed.

let ctx = null;
let master = null;
let enabled = true;
let volume = 0.6;

function ac() {
  if (!ctx) {
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!AC) return null;
    ctx = new AC();
    master = ctx.createGain();
    master.gain.value = volume * 0.5;
    master.connect(ctx.destination);
  }
  if (ctx.state === 'suspended') ctx.resume();
  return ctx;
}

export function configureSound(on, vol) {
  enabled = !!on;
  volume = Math.max(0, Math.min(1, Number(vol) || 0));
  if (master) master.gain.value = volume * 0.5;
}

function tone({ freq = 440, to = null, type = 'sine', at = 0, dur = 0.2, gain = 0.3, attack = 0.005, filter = null }) {
  const c = ac(); if (!c) return;
  const t = c.currentTime + at;
  const osc = c.createOscillator();
  const g = c.createGain();
  osc.type = type;
  osc.frequency.setValueAtTime(freq, t);
  if (to) osc.frequency.exponentialRampToValueAtTime(to, t + dur);
  g.gain.setValueAtTime(0.0001, t);
  g.gain.exponentialRampToValueAtTime(gain, t + attack);
  g.gain.exponentialRampToValueAtTime(0.0001, t + dur);
  let node = osc;
  if (filter) {
    const f = c.createBiquadFilter();
    f.type = filter.type || 'lowpass';
    f.frequency.value = filter.freq || 2000;
    osc.connect(f); node = f;
  }
  node.connect(g); g.connect(master);
  osc.start(t); osc.stop(t + dur + 0.05);
}

function noise({ at = 0, dur = 0.3, gain = 0.15, freq = 3000 }) {
  const c = ac(); if (!c) return;
  const t = c.currentTime + at;
  const buf = c.createBuffer(1, Math.floor(c.sampleRate * dur), c.sampleRate);
  const d = buf.getChannelData(0);
  for (let i = 0; i < d.length; i++) d[i] = (Math.random() * 2 - 1) * (1 - i / d.length);
  const src = c.createBufferSource(); src.buffer = buf;
  const f = c.createBiquadFilter(); f.type = 'bandpass'; f.frequency.value = freq; f.Q.value = 0.8;
  const g = c.createGain(); g.gain.setValueAtTime(gain, t); g.gain.exponentialRampToValueAtTime(0.0001, t + dur);
  src.connect(f); f.connect(g); g.connect(master); src.start(t);
}

const sounds = {
  click() { tone({ freq: 1400, to: 900, type: 'triangle', dur: 0.06, gain: 0.12 }); },
  tick() { tone({ freq: 2200, to: 1500, type: 'square', dur: 0.035, gain: 0.06, filter: { freq: 3500 } }); },
  spin() { noise({ dur: 0.5, gain: 0.08, freq: 1800 }); tone({ freq: 180, to: 520, type: 'sawtooth', dur: 0.45, gain: 0.07, filter: { freq: 1200 } }); },
  reveal() {
    noise({ dur: 0.9, gain: 0.12, freq: 5000 });
    [523.25, 659.25, 783.99, 1046.5].forEach((f, i) => tone({ freq: f, type: 'triangle', at: i * 0.07, dur: 1.1, gain: 0.16 }));
    tone({ freq: 130.8, type: 'sine', dur: 1.2, gain: 0.25 });
  },
  reroll() { tone({ freq: 660, to: 990, type: 'triangle', dur: 0.14, gain: 0.12 }); tone({ freq: 990, to: 1320, type: 'sine', at: 0.06, dur: 0.16, gain: 0.08 }); },
  win() {
    [392, 523.25, 659.25, 783.99].forEach((f, i) => tone({ freq: f, type: 'triangle', at: i * 0.11, dur: 0.6, gain: 0.18 }));
    tone({ freq: 1046.5, type: 'sine', at: 0.44, dur: 1.4, gain: 0.16 });
    noise({ at: 0.4, dur: 1.2, gain: 0.06, freq: 6000 });
  },
  loss() {
    tone({ freq: 220, to: 110, type: 'sawtooth', dur: 1.1, gain: 0.14, filter: { freq: 700 } });
    tone({ freq: 207.6, to: 98, type: 'sine', at: 0.05, dur: 1.3, gain: 0.2 });
    noise({ dur: 0.8, gain: 0.08, freq: 400 });
  },
  token() { [1318.5, 1760, 2093, 2637].forEach((f, i) => tone({ freq: f, type: 'sine', at: 0.5 + i * 0.09, dur: 0.9, gain: 0.1 })); },
  resurrect() {
    tone({ freq: 220, to: 880, type: 'triangle', dur: 1.0, gain: 0.14 });
    [880, 1108.7, 1318.5, 1760].forEach((f, i) => tone({ freq: f, type: 'sine', at: 0.5 + i * 0.08, dur: 1.0, gain: 0.1 }));
    noise({ at: 0.3, dur: 1.0, gain: 0.07, freq: 7000 });
  },
  error() { tone({ freq: 240, type: 'square', dur: 0.12, gain: 0.07, filter: { freq: 900 } }); tone({ freq: 180, type: 'square', at: 0.12, dur: 0.16, gain: 0.07, filter: { freq: 900 } }); },
};

export function play(name) {
  if (!enabled || volume <= 0) return;
  try { sounds[name]?.(); } catch { /* audio is optional */ }
}
