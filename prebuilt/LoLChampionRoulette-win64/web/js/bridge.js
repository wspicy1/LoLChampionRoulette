// bridge.js — promise-based channel to the C++ core over WebView2 web messages.
// The page never decides game rules; it sends requests and renders whatever the core answers.

export class BridgeError extends Error {
  constructor(code, message) { super(message); this.code = code; }
}

class Bridge {
  constructor() {
    this.nextId = 1;
    this.pending = new Map();
    this.listeners = new Map();
    this.host = window.chrome && window.chrome.webview;
    if (this.host) this.host.addEventListener('message', (e) => this.onMessage(e.data));
  }

  get available() { return !!this.host; }

  call(cmd, args = {}, timeoutMs = 20000) {
    if (!this.host) return Promise.reject(new BridgeError('NO_HOST', 'This page must run inside the LoL Champion Roulette app.'));
    const id = this.nextId++;
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(id);
        reject(new BridgeError('TIMEOUT', 'The app did not respond in time.'));
      }, timeoutMs);
      this.pending.set(id, { resolve, reject, timer });
      this.host.postMessage(JSON.stringify({ id, cmd, args }));
    });
  }

  on(name, fn) {
    if (!this.listeners.has(name)) this.listeners.set(name, new Set());
    this.listeners.get(name).add(fn);
  }

  onMessage(msg) {
    if (typeof msg === 'string') { try { msg = JSON.parse(msg); } catch { return; } }
    if (!msg || typeof msg !== 'object') return;
    if (msg.type === 'response') {
      const p = this.pending.get(msg.id);
      if (!p) return;
      this.pending.delete(msg.id);
      clearTimeout(p.timer);
      if (msg.ok) p.resolve(msg.data || {});
      else p.reject(new BridgeError(msg.error?.code || 'ERROR', msg.error?.message || 'Something went wrong.'));
    } else if (msg.type === 'event') {
      for (const fn of this.listeners.get(msg.name) || []) {
        try { fn(msg.data || {}); } catch (err) { console.error(err); }
      }
    }
  }
}

export const bridge = new Bridge();
