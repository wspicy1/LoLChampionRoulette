// app.js — LoL Champion Roulette UI. Renders state owned by the C++ core and forwards user intent to it.
import { bridge } from './bridge.js';
import { applyStatic, has, localeTag, setLanguage, t } from './i18n.js';
import { configureSound, play } from './sound.js';

// ------------------------------------------------------------------ constants
const IMG = 'https://img.lolroulette/';
const LANES = ['TOP', 'JUNGLE', 'MID', 'ADC', 'SUPPORT'];
const TIERS = ['IRON', 'BRONZE', 'SILVER', 'GOLD', 'PLATINUM', 'EMERALD', 'DIAMOND', 'MASTER', 'GRANDMASTER', 'CHALLENGER'];
const APEX = new Set(['MASTER', 'GRANDMASTER', 'CHALLENGER']);
const RANK_COLOR = {
  IRON: '#6e6a6a', BRONZE: '#b0703c', SILVER: '#b9c4cc', GOLD: '#d9a63a', PLATINUM: '#2ec4b0',
  EMERALD: '#1fb866', DIAMOND: '#74bdf5', MASTER: '#a65ee0', GRANDMASTER: '#b82a33', CHALLENGER: '#f6c945',
};
const REEL_ITEM = 132; // 120px tile + 12px gap

// ------------------------------------------------------------------ state
const S = {
  state: null,
  catalog: null,
  champs: new Map(),
  lang: null,
  ui: {
    tab: 'history', buildTarget: 'main', played: null, selectedBl: null,
    rolling: false, reveal: null, stageKey: '', fullscreen: false, booted: false, continueWithoutData: false,
  },
};

// ------------------------------------------------------------------ helpers
const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];
const esc = (v) => String(v ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const anim = () => S.state?.settings?.animations !== false;
const version = () => S.state?.data?.version || S.catalog?.version || '';
const initials = (name) => (name || '?').replace(/[^\p{L} ]/gu, '').split(' ').filter(Boolean).map((w) => w[0]).join('').slice(0, 2).toLocaleUpperCase() || '?';
const lane = (code) => t(`lane.${code}`);
const tier = (code) => t(`tier.${code}`);
const tag = (code) => (has(`tag.${code}`) ? t(`tag.${code}`) : code);
const blOn = () => S.state?.settings?.blacklistEnabled !== false;
function hue(str) { let h = 0; for (const c of String(str)) h = (h * 31 + c.charCodeAt(0)) % 360; return `hsl(${h} 45% 40%)`; }

const url = {
  square: (image) => `${IMG}cdn/${version()}/img/champion/${encodeURIComponent(image)}`,
  splash: (id) => `${IMG}cdn/img/champion/splash/${encodeURIComponent(id)}_0.jpg`,
  item: (id) => `${IMG}cdn/${version()}/img/item/${encodeURIComponent(id)}.png`,
};

function avatar(pick, extra = '') {
  const image = pick.image || `${pick.championId}.png`;
  return `<span class="avatar ${extra}" style="--hue:${hue(pick.championId)}"><img src="${esc(url.square(image))}" alt="" data-fb="${esc(initials(pick.name))}" loading="lazy"></span>`;
}
function itemIcon(item) {
  return `<span class="item-icon" title="${esc(item.name)}"><img src="${esc(url.item(item.id))}" alt="" data-fb="${esc(initials(item.name))}"></span>`;
}
function pct(c) {
  const v = Number(c) || 0;
  const digits = v === 0 || v >= 0.1 ? 0 : 1;
  if (v > 0 && v < 0.001) return `<${new Intl.NumberFormat(localeTag(), { style: 'percent', maximumFractionDigits: 1 }).format(0.001)}`;
  return new Intl.NumberFormat(localeTag(), { style: 'percent', minimumFractionDigits: digits, maximumFractionDigits: digits }).format(v);
}
function laneChip(code) { return `<span class="lane-chip"><svg><use href="#i-${code}"/></svg>${esc(lane(code))}</span>`; }
function fmtDate(iso) {
  if (!iso) return '';
  const d = new Date(iso);
  if (Number.isNaN(d.getTime())) return '';
  const today = new Date();
  const time = d.toLocaleTimeString(localeTag(), { hour: '2-digit', minute: '2-digit' });
  if (d.toDateString() === today.toDateString()) return t('date.today', { t: time });
  const date = d.toLocaleDateString(localeTag(), { day: 'numeric', month: 'short', year: d.getFullYear() === today.getFullYear() ? undefined : 'numeric' });
  return `${date}, ${time}`;
}

// Missing artwork (offline, new champion, ...) degrades to a styled placeholder.
document.addEventListener('error', (e) => {
  const img = e.target;
  if (!(img instanceof HTMLImageElement)) return;
  if (img.classList.contains('art')) { img.closest('.champ-card')?.classList.add('missing-art'); return; }
  const fb = document.createElement('span');
  fb.className = 'fb';
  fb.textContent = img.dataset.fb || '?';
  img.replaceWith(fb);
}, true);

// ------------------------------------------------------------------ toasts & modal
function toast(message, type = 'info', ms = 3400) {
  const el = document.createElement('div');
  el.className = `toast ${type}`;
  el.textContent = message;
  $('#toasts').append(el);
  setTimeout(() => { el.classList.add('out'); setTimeout(() => el.remove(), 320); }, ms);
}
// Errors from the core carry a stable code; show the translated text when we have one.
function errorText(err) {
  if (err?.code && has(`err.${err.code}`)) return t(`err.${err.code}`);
  return err?.message || String(err);
}
function fail(err) {
  console.error(err);
  play('error');
  toast(errorText(err), 'error', 5000);
}

let modalResolve = null;
function openModal({ title, html = '', media = '', ok = t('confirm.ok'), cancel = t('confirm.cancel'), variant = '' }) {
  const m = $('#modal');
  $('.modal', m).className = `modal ${variant}`;
  $('#modal-title').textContent = title;
  $('#modal-body').innerHTML = html;
  $('#modal-media').innerHTML = media;
  const okBtn = $('#modal-ok');
  okBtn.textContent = ok;
  okBtn.className = `btn ${variant === 'danger' ? 'btn-danger' : variant === 'teal' ? 'btn-teal' : 'btn-gold'}`;
  $('#modal-cancel').hidden = !cancel;
  $('#modal-cancel').textContent = cancel || '';
  m.hidden = false;
  setTimeout(() => okBtn.focus(), 30);
  return new Promise((resolve) => { modalResolve = resolve; });
}
function closeModal(result) {
  if ($('#modal').hidden) return;
  $('#modal').hidden = true;
  const r = modalResolve; modalResolve = null;
  r?.(result);
}
$('#modal-ok').addEventListener('click', () => closeModal(true));
$('#modal-cancel').addEventListener('click', () => closeModal(false));
$('#modal').addEventListener('mousedown', (e) => { if (e.target.id === 'modal') closeModal(false); });

// ------------------------------------------------------------------ core calls
async function call(cmd, args) {
  const data = await bridge.call(cmd, args);
  if (data.state) setState(data.state);
  return data;
}

function applyLanguage(code) {
  if (S.lang === code) return;
  S.lang = code;
  setLanguage(code);
  applyStatic();
  document.title = `LoL ${t('brand.name')}`;
  const laneOptions = LANES.map((l) => `<option value="${l}">${esc(lane(l))}</option>`).join('');
  $('#set-main').innerHTML = laneOptions;
  $('#set-autofill-lane').innerHTML = laneOptions;
  S.ui.stageKey = '';
}

function setState(state) {
  const prev = S.state;
  S.state = state;
  applyLanguage(state.settings.language || 'en');
  document.body.classList.toggle('no-anim', !state.settings.animations);
  configureSound(state.settings.sound, state.settings.volume);
  if (state.saveError && state.saveError !== prev?.saveError) toast(t('toast.saveError', { e: state.saveError }), 'error', 8000);
  const pending = state.pendingMatchId;
  if (!pending || pending !== prev?.pendingMatchId) { S.ui.played = null; S.ui.buildTarget = 'main'; }
  if (S.ui.selectedBl && !state.blacklist.some((b) => b.championId === S.ui.selectedBl)) S.ui.selectedBl = null;
}

async function ensureCatalog() {
  const d = S.state?.data;
  if (!d || d.phase !== 'ready') return;
  if (S.catalog && S.catalog.version === d.version && S.catalog.locale === d.locale && S.catalog.champions.length === d.championCount) return;
  S.catalog = await bridge.call('getCatalog');
  S.champs = new Map(S.catalog.champions.map((c) => [c.id, c]));
  S.ui.stageKey = '';
}

// ------------------------------------------------------------------ rendering
function render() {
  if (!S.state) return;
  renderTopbar();
  renderStageHead();
  renderStage();
  renderSpin();
  renderItems();
  renderResult();
  renderSide();
  syncSettings();
}

function renderTopbar() {
  const { rank, data } = S.state;
  const w = $('#rank-widget');
  const color = RANK_COLOR[rank.tier] || '#777';
  w.style.setProperty('--c', color);
  $('#rank-pop').style.setProperty('--c', color);
  w.classList.toggle('challenger', rank.tier === 'CHALLENGER');
  $('#rank-tier').textContent = APEX.has(rank.tier) ? tier(rank.tier) : `${tier(rank.tier)} ${rank.division}`;
  $('#rank-lp').textContent = `${rank.lp} LP`;

  const pill = $('#data-pill');
  pill.className = 'data-pill';
  if (data.phase === 'loading') { pill.classList.add('loading'); pill.textContent = t('data.loading'); }
  else if (data.phase === 'error') { pill.classList.add('error'); pill.textContent = t('data.none'); }
  else if (data.offline || data.source === 'cache') { pill.classList.add('offline'); pill.textContent = t('data.offline', { v: data.version }); }
  else { pill.classList.add('online'); pill.textContent = t('data.online', { v: data.version, n: data.championCount }); }
  pill.title = (data.warnings || []).join('\n') || t('data.source');
  renderLivePill();
}

const LIVE_PHASE = {
  Lobby: 'live.lobby', Matchmaking: 'live.queue', ReadyCheck: 'live.queue', ChampSelect: 'live.champSelect',
  GameStart: 'live.inGame', InProgress: 'live.inGame', Reconnect: 'live.inGame',
  WaitingForStats: 'live.ended', PreEndOfGame: 'live.ended', EndOfGame: 'live.ended',
};
function livePhaseText() {
  const live = S.state.live || {};
  if (!live.connected) return t('live.offline');
  return t(LIVE_PHASE[live.phase] || 'live.connected');
}
function renderLivePill() {
  const s = S.state.settings;
  const live = S.state.live || {};
  const pill = $('#live-pill');
  pill.hidden = !(s.liveTracking || s.liveRankSync);
  pill.className = `live-pill ${!live.connected ? 'off' : ['GameStart', 'InProgress', 'Reconnect'].includes(live.phase) ? 'ingame' : 'on'}`;
  pill.textContent = livePhaseText();
  pill.title = t('live.title');
}

function renderStageHead() {
  const { settings, laneAvailability } = S.state;
  const head = $('#stage-head');
  if (settings.autofillEnabled) {
    head.innerHTML = `<div class="autofill-banner"><span>${esc(t('af.title'))}</span>${laneChip(settings.mainLane)}<span class="arrow">+</span>${laneChip(settings.autofillLane)}</div>
      <button class="link-btn" id="af-config" type="button">${esc(t('af.change'))}</button>
      <span class="hint">${esc(t('af.hint'))}</span>`;
    $('#af-config').onclick = () => openSettings();
    return;
  }
  const choice = settings.laneChoice;
  const btn = (code) => {
    const count = code === 'RANDOM' ? '' : `<span class="count">${laneAvailability[code] ?? 0}</span>`;
    return `<button class="lane-btn ${choice === code ? 'active' : ''}" data-lane="${code}" type="button" title="${esc(lane(code))}"><svg><use href="#i-${code}"/></svg>${esc(lane(code))}${count}</button>`;
  };
  head.innerHTML = `<div class="lanes" role="radiogroup">${['RANDOM', ...LANES].map(btn).join('')}</div>
    <span class="hint">${esc(choice === 'RANDOM' ? t('lanes.any') : t('lanes.count', { n: laneAvailability[choice] ?? 0, lane: lane(choice) }))}</span>`;
  $$('.lane-btn', head).forEach((b) => b.addEventListener('click', () => {
    if (b.dataset.lane === S.state.settings.laneChoice) return;
    play('click');
    call('updateSettings', { patch: { laneChoice: b.dataset.lane } }).then(render, fail);
  }));
}

function currentMatch() { return S.state.lastMatch; }
function isPending(m) { return m && m.result === 'pending'; }
function rerollsLeft(m) { return Math.max(0, (m.maxRerolls ?? 3) - (m.rerolls ?? 0)); }

function cardHtml(pick, role, m) {
  const pending = isPending(m);
  const playedRole = pending ? S.ui.played : m.played || 'main';
  const isPlayed = m.autofill ? playedRole === role : true;
  let ribbon;
  if (pending) ribbon = `<span class="status-ribbon pending">${esc(t('card.awaiting'))}</span>`;
  else if (m.autofill && !isPlayed) ribbon = `<span class="status-ribbon pending">${esc(t('card.notPlayed'))}</span>`;
  else ribbon = m.result === 'win' ? `<span class="status-ribbon win">${esc(t('card.victory'))}</span>` : `<span class="status-ribbon loss">${esc(t('card.defeat'))}</span>`;
  const label = m.autofill
    ? (role === 'autofill' ? `<span class="card-label teal">${esc(t('card.autofill'))}</span>` : `<span class="card-label">${esc(t('card.main'))}</span>`)
    : `<span class="card-label">${esc(t('card.yours'))}</span>`;
  const tags = (pick.tags || []).map((x) => `<span class="tag-chip">${esc(tag(x))}</span>`).join('');
  let actions = '';
  if (pending) {
    const left = rerollsLeft(m);
    const played = m.autofill
      ? `<button class="played-toggle ${S.ui.played === role ? 'on' : ''}" data-played="${role}" type="button"><span class="dot"></span>${esc(t('card.iPlayed', { name: pick.name }))}</button>` : '';
    const reroll = `<button class="btn btn-ghost btn-sm reroll-champ" data-which="${role}" type="button" ${left ? '' : 'disabled'}
        title="${esc(t('card.rerollTitle', { n: left, max: m.maxRerolls ?? 3 }))}"><svg><use href="#i-reroll"/></svg>${esc(left ? t('card.reroll', { n: left }) : t('card.rerollNone'))}</button>`;
    const otherLane = m.autofill ? (role === 'autofill' ? m.main.lane : m.off.lane) : null;
    const lanePick = `<div class="lane-reroll" role="group" aria-label="${esc(t('card.laneReroll'))}"><span>${esc(t('card.laneReroll'))}</span>${LANES.map((l) => {
      const taken = l === otherLane;
      const title = taken ? t('card.laneTaken', { lane: lane(l) }) : l === pick.lane ? t('card.laneSame', { lane: lane(l) }) : t('card.laneRerollTitle', { lane: lane(l) });
      return `<button class="lr-btn ${l === pick.lane ? 'current' : ''}" data-which="${role}" data-lane="${l}" type="button" title="${esc(title)}" aria-label="${esc(title)}" ${!left || taken ? 'disabled' : ''}><svg><use href="#i-${l}"/></svg></button>`;
    }).join('')}</div>`;
    actions = `<div class="card-actions">${played}${reroll}</div>${lanePick}`;
  }
  const cls = ['champ-card'];
  if (S.ui.reveal && (S.ui.reveal === 'all' || S.ui.reveal === role)) cls.push('reveal');
  if (m.autofill && pending && S.ui.played && !isPlayed) cls.push('dim');
  if (m.autofill && isPlayed && (pending ? S.ui.played : true)) cls.push('is-played');
  if (!pending && isPlayed && m.result === 'loss') cls.push('result-loss');
  const chance = pick.chance > 0
    ? `<span class="odds-chip" title="${esc(t('card.chanceTitle'))}${S.state.settings.smartRng ? ' (Smart RNG)' : ''}"><svg><use href="#i-dice"/></svg>${esc(t('card.rollChance', { p: pct(pick.chance) }))}</span>` : '';
  return `<article class="${cls.join(' ')}" data-initial="${esc(initials(pick.name).charAt(0))}" style="--hue:${hue(pick.championId)}">
    <img class="art" src="${esc(url.splash(pick.championId))}" alt="">
    <div class="shade"></div>
    <div class="card-top">${label}<span class="spacer"></span>${ribbon}</div>
    <div class="card-info">
      <div class="champ-title">${esc(pick.title)}</div>
      <h2 class="champ-name">${esc(pick.name)}</h2>
      <div class="card-meta">${laneChip(pick.lane)}${chance}${tags}</div>
      ${actions}
    </div>
  </article>`;
}

function renderStage() {
  if (S.ui.rolling) return;
  const stage = $('#stage');
  const m = currentMatch();
  const keyOf = (reveal) => JSON.stringify([m?.id, m?.result, m?.played, m?.rerolls, m?.main?.championId, m?.off?.championId, m?.main?.name,
    S.ui.played, reveal, version(), S.lang, blOn()]);
  const key = keyOf(S.ui.reveal);
  if (key === S.ui.stageKey) return;
  S.ui.stageKey = key;

  if (!m) {
    stage.className = 'stage';
    const noData = S.state.data.phase !== 'ready';
    stage.innerHTML = `<div class="stage-empty"><div><div class="emblem"><img src="img/logo.png" alt=""></div>
      <h2>${esc(t(noData ? 'stage.waitTitle' : 'stage.emptyTitle'))}</h2>
      <p>${esc(t(noData ? 'stage.waitText' : blOn() ? 'stage.emptyText' : 'stage.emptyTextNoBl'))}</p></div></div>`;
    return;
  }
  stage.className = m.autofill ? 'stage dual' : 'stage';
  stage.innerHTML = m.autofill ? cardHtml(m.main, 'main', m) + cardHtml(m.off, 'autofill', m) : cardHtml(m.main, 'main', m);
  S.ui.reveal = null;
  S.ui.stageKey = keyOf(null);

  $$('.played-toggle', stage).forEach((b) => b.addEventListener('click', () => {
    play('click');
    S.ui.played = b.dataset.played;
    S.ui.buildTarget = b.dataset.played;
    render();
  }));
  $$('.reroll-champ', stage).forEach((b) => b.addEventListener('click', () => rerollChampion(b.dataset.which)));
  $$('.lr-btn', stage).forEach((b) => b.addEventListener('click', () => rerollChampion(b.dataset.which, b.dataset.lane)));
}

function renderSpin() {
  const btn = $('#spin-btn');
  const m = currentMatch();
  const ready = S.state.data.phase === 'ready';
  const pending = isPending(m);
  const s = S.state.settings;
  btn.disabled = S.ui.rolling || pending || !ready;
  btn.classList.toggle('rolling', S.ui.rolling);
  $('#spin-sub').innerHTML = S.ui.rolling ? esc(t('spin.rolling'))
    : pending ? `<svg style="display:inline;width:12px;height:12px;vertical-align:-1px"><use href="#i-lock"/></svg> ${esc(t('spin.locked'))}`
    : !ready ? esc(t('spin.noData'))
    : s.autofillEnabled ? esc(t('spin.af', { a: lane(s.mainLane), b: lane(s.autofillLane) }))
    : esc(t('spin.lane', { lane: lane(s.laneChoice) }));
}

function renderItems() {
  const panel = $('#items-panel');
  const { settings } = S.state;
  const m = currentMatch();
  const pending = isPending(m);
  const target = m?.autofill ? S.ui.buildTarget : 'main';
  const pick = m ? (target === 'autofill' ? m.off : m.main) : null;

  let seg = '';
  if (m?.autofill && settings.randomItems) {
    seg = `<div class="seg" role="tablist">
      <button class="${target === 'main' ? 'active' : ''}" data-target="main" type="button">${esc(m.main.name)}</button>
      <button class="${target === 'autofill' ? 'active' : ''}" data-target="autofill" type="button">${esc(m.off.name)}</button></div>`;
  }
  let body;
  if (!settings.randomItems) body = `<div class="items-empty">${esc(t('items.off'))}</div>`;
  else if (!m) body = `<div class="items-empty">${esc(t('items.none'))}</div>`;
  else if (!pick.items.length) body = `<div class="items-empty">${esc(t('items.noneMatch'))}${pending ? `<br>${esc(t('items.useReroll'))}` : ''}</div>`;
  else {
    const slots = pick.items.map((it, i) => `<div class="item-slot" data-slot="${i}">
        ${itemIcon(it)}
        <div><div class="item-name">${esc(it.name)}</div><div class="item-cat ${esc(it.category)}">${esc(it.category === 'legendary' ? t('cat.gold', { n: it.gold || '' }) : t(`cat.${it.category}`))}</div></div>
        <button class="item-reroll" data-slot="${i}" type="button" title="${esc(t('items.rerollOne'))}" aria-label="${esc(t('items.rerollOne'))}" ${pending ? '' : 'disabled'}><svg><use href="#i-reroll"/></svg></button>
      </div>`);
    for (let i = pick.items.length; i < 6; i++) slots.push(`<div class="item-slot empty-slot">${esc(t('items.empty'))}</div>`);
    body = `<div class="item-grid">${slots.join('')}</div>`;
  }
  panel.innerHTML = `<div class="panel-head"><span class="panel-title">${esc(t('items.title'))}${m && !pending && settings.randomItems ? `<small>${esc(t('items.last'))}</small>` : ''}</span><span class="spacer"></span>
      <input type="checkbox" class="switch" id="items-toggle" ${settings.randomItems ? 'checked' : ''} aria-label="${esc(t('items.toggle'))}"></div>
    ${seg}${body}
    <div class="items-foot"><button class="btn btn-ghost" id="reroll-build" type="button" ${pending && settings.randomItems ? '' : 'disabled'}><svg><use href="#i-reroll"/></svg>${esc(t('items.rerollAll'))}</button></div>`;

  $('#items-toggle').addEventListener('change', (e) => {
    play('click');
    call('updateSettings', { patch: { randomItems: e.target.checked } }).then(render, (err) => { fail(err); render(); });
  });
  $$('.seg button', panel).forEach((b) => b.addEventListener('click', () => { S.ui.buildTarget = b.dataset.target; play('click'); renderItems(); }));
  $$('.item-reroll', panel).forEach((b) => b.addEventListener('click', async () => {
    const slot = Number(b.dataset.slot);
    try {
      await call('rerollItem', { which: target, slot });
      play('reroll');
      renderItems();
      $(`.item-slot[data-slot="${slot}"]`, panel)?.classList.add('flash');
    } catch (err) { fail(err); }
  }));
  $('#reroll-build').addEventListener('click', async () => {
    try {
      await call('rerollBuild', { which: target });
      play('reroll');
      renderItems();
      $$('.item-slot', panel).forEach((s, i) => setTimeout(() => s.classList.add('flash'), i * 45));
    } catch (err) { fail(err); }
  });
}

function renderResult() {
  const panel = $('#result-panel');
  const { progress } = S.state;
  const m = currentMatch();
  const pending = isPending(m);
  const needsPlayed = pending && m.autofill && !S.ui.played;

  let question = '';
  if (pending && m.autofill) {
    question = `<div class="played-q">${esc(t('res.which'))}</div>
      <div class="seg" style="margin:0"><button class="${S.ui.played === 'main' ? 'active' : ''}" data-played="main" type="button">${esc(m.main.name)} · ${esc(lane(m.main.lane))}</button>
      <button class="${S.ui.played === 'autofill' ? 'active' : ''}" data-played="autofill" type="button">${esc(m.off.name)} · ${esc(lane(m.off.lane))}</button></div>`;
  }
  let note;
  if (!m) note = esc(t('res.first'));
  else if (pending) {
    const p = m.autofill ? (S.ui.played === 'autofill' ? m.off : S.ui.played === 'main' ? m.main : null) : m.main;
    note = p ? t('res.playing', { name: esc(p.name), lane: esc(lane(p.lane)) }) : esc(t('res.choose'));
  } else {
    const p = m.played === 'autofill' ? m.off : m.main;
    note = t('res.last', { result: esc(t(m.result === 'win' ? 'card.victory' : 'card.defeat')), name: esc(p.name) });
  }
  const pips = Array.from({ length: progress.winsPerToken }, (_, i) => `<span class="pip ${i < progress.streakProgress ? 'on' : ''}"></span>`).join('');
  panel.innerHTML = `<div class="panel-head"><span class="panel-title">${esc(t('res.title'))}</span></div>
    <div class="result-body">
      ${question}
      <div class="result-btns">
        <button class="res-btn win" id="btn-won" type="button" ${pending && !needsPlayed ? '' : 'disabled'}>${esc(t('res.won'))}</button>
        <button class="res-btn loss" id="btn-lost" type="button" ${pending && !needsPlayed ? '' : 'disabled'}>${esc(t('res.lost'))}</button>
      </div>
      <div class="result-note">${note}</div>
      <div class="progress-row">
        <div>
          <div class="streak-label">${esc(t('res.streak'))} <b>${progress.winStreak}</b></div>
          <div class="pips" title="${esc(t('res.pipsTitle', { n: progress.winsPerToken }))}">${pips}<span class="frac">${progress.streakProgress}/${progress.winsPerToken}</span></div>
          <div class="streak-meta">${esc(t('res.meta', { best: progress.bestStreak, w: progress.totalWins, l: progress.totalLosses }))}</div>
        </div>
        <div class="tokens" id="tokens"><svg><use href="#i-token"/></svg><div><div class="num">${progress.tokens}</div><div class="lbl">${t('res.tokens')}</div></div></div>
      </div>
    </div>`;
  $$('.seg button', panel).forEach((b) => b.addEventListener('click', () => { play('click'); S.ui.played = b.dataset.played; S.ui.buildTarget = b.dataset.played; render(); }));
  $('#btn-won').addEventListener('click', () => report('win'));
  $('#btn-lost').addEventListener('click', () => report('loss'));
}

function renderSide() {
  const { history, blacklist, progress } = S.state;
  $('#bl-count').textContent = blacklist.length;
  $('#bl-count').classList.toggle('muted', !blOn());
  $$('.tab').forEach((x) => { x.classList.toggle('active', x.dataset.tab === S.ui.tab); x.setAttribute('aria-selected', x.dataset.tab === S.ui.tab); });
  const body = $('#side-body');

  if (S.ui.tab === 'history') {
    const total = progress.totalWins + progress.totalLosses;
    const stats = `<div class="hist-stats"><div class="stat w"><b>${progress.totalWins}</b><span>${esc(t('hist.wins'))}</span></div><div class="stat l"><b>${progress.totalLosses}</b><span>${esc(t('hist.losses'))}</span></div>
      <div class="stat"><b>${pct(total ? progress.totalWins / total : 0)}</b><span>${esc(t('hist.rate'))}</span></div></div>`;
    if (!history.length) {
      body.innerHTML = `${stats}<div class="empty"><svg><use href="#i-history"/></svg><b>${esc(t('hist.emptyTitle'))}</b>${esc(t('hist.emptyText'))}</div>`;
      return;
    }
    body.innerHTML = stats + `<div class="hist-list">${history.map((m) => {
      const played = m.result === 'pending' ? m.main : (m.played === 'autofill' ? m.off : m.main);
      const other = m.autofill ? (played === m.main ? m.off : m.main) : null;
      const res = t(m.result === 'pending' ? 'hist.pending' : m.result === 'win' ? 'hist.win' : 'hist.loss');
      const sub = other ? `<span class="sub"><img src="${esc(url.square(other.image || other.championId + '.png'))}" alt="" data-fb=""></span>` : '';
      const meta = `<svg><use href="#i-${played.lane}"/></svg>${esc(lane(played.lane))}${m.autofill ? ` · ${esc(t('hist.autofill'))}` : ''}`;
      return `<button class="hist-row ${m.result}" data-id="${esc(m.id)}" type="button">
        <span style="position:relative">${avatar(played)}${sub}</span>
        <span style="min-width:0"><div class="hist-name">${esc(m.autofill && m.result === 'pending' ? `${m.main.name} / ${m.off.name}` : played.name)}</div><div class="hist-meta">${meta}</div></span>
        <span class="hist-res"><span class="res-chip">${esc(res)}</span><span class="when">${esc(fmtDate(m.createdAt))}</span></span>
      </button>`;
    }).join('')}</div>`;
    $$('.hist-row', body).forEach((r) => r.addEventListener('click', () => showHistoryDetail(r.dataset.id)));
    return;
  }

  if (S.ui.tab === 'odds') { renderOdds(body); return; }

  // blacklist
  const off = blOn() ? '' : `<div class="bl-off"><b>${esc(t('bl.offTitle'))}</b>${esc(t('bl.offText'))}</div>`;
  const head = `${off}<div class="bl-head"><svg><use href="#i-token"/></svg><div class="t"><b>${esc(t(progress.tokens === 1 ? 'bl.tokens1' : 'bl.tokensN', { n: progress.tokens }))}</b>${esc(t('bl.help'))}</div></div>`;
  if (!blacklist.length) {
    body.innerHTML = `${head}<div class="empty"><svg><use href="#i-skull"/></svg><b>${esc(t('bl.emptyTitle'))}</b>${esc(t('bl.emptyText'))}</div>`;
    return;
  }
  const sel = blacklist.find((b) => b.championId === S.ui.selectedBl);
  body.innerHTML = `${head}<div class="bl-grid ${blOn() ? '' : 'inactive'}">${blacklist.map((b) => `
      <button class="bl-card ${S.ui.selectedBl === b.championId ? 'selected' : ''}" data-id="${esc(b.championId)}" type="button" title="${esc(t('bl.cardTitle', { name: b.name, date: fmtDate(b.addedAt) }))}">
        <img src="${esc(`${IMG}cdn/img/champion/loading/${encodeURIComponent(b.championId)}_0.jpg`)}" alt="" data-fb="${esc(initials(b.name))}" loading="lazy">
        <svg class="skull"><use href="#i-skull"/></svg><span class="nm">${esc(b.name)}</span>
      </button>`).join('')}</div>
    <div class="bl-foot"><button class="btn btn-teal" id="btn-resurrect" type="button" ${sel && progress.tokens > 0 ? '' : 'disabled'}><svg><use href="#i-token"/></svg>${
      esc(!sel ? t('bl.select') : progress.tokens > 0 ? t('bl.resurrect', { name: sel.name }) : t('bl.noTokens'))}</button></div>`;
  $$('.bl-card', body).forEach((c) => c.addEventListener('click', () => {
    play('click');
    S.ui.selectedBl = S.ui.selectedBl === c.dataset.id ? null : c.dataset.id;
    renderSide();
  }));
  $('#btn-resurrect').addEventListener('click', resurrect);
}

// ------------------------------------------------------------------ odds tab
function oddsLanes() {
  const s = S.state.settings;
  return s.autofillEnabled ? [s.mainLane, s.autofillLane] : ['RANDOM', ...LANES];
}
function renderOdds(body) {
  const s = S.state.settings;
  const lanes = oddsLanes();
  if (!S.ui.oddsLane || !lanes.includes(S.ui.oddsLane)) S.ui.oddsLane = s.autofillEnabled ? s.mainLane : s.laneChoice;
  const laneCode = S.ui.oddsLane;
  const head = s.smartRng
    ? `<div class="odds-head"><b><svg><use href="#i-dice"/></svg>${esc(t('odds.smart', { s: t(`strength.${s.rngStrength}`) }))}</b>${esc(t('odds.smartText'))}</div>`
    : `<div class="odds-head"><b class="off"><svg><use href="#i-dice"/></svg>${esc(t('odds.pure'))}</b>${esc(t('odds.pureText'))}</div>`;
  const seg = `<div class="odds-lanes">${lanes.map((l) => `<button class="${l === laneCode ? 'active' : ''}" data-lane="${l}" type="button" title="${esc(lane(l))}"><svg><use href="#i-${l}"/></svg></button>`).join('')}</div>`;
  const viewKey = `${laneCode}|${S.lang}`;
  if (!body.querySelector('.odds-list') || body.dataset.oddsKey !== viewKey) {
    body.innerHTML = `${head}${seg}<div class="lane-odds-slot"></div><div class="odds-list"><div class="empty">${esc(t('odds.calc'))}</div></div>`;
  } else {
    body.querySelector('.odds-head').outerHTML = head;
  }
  body.dataset.oddsKey = viewKey;
  $$('.odds-lanes button', body).forEach((b) => b.addEventListener('click', () => { play('click'); S.ui.oddsLane = b.dataset.lane; renderSide(); }));
  if (S.state.data.phase !== 'ready') { $('.odds-list', body).innerHTML = `<div class="empty">${esc(t('odds.noData'))}</div>`; return; }
  const ticket = (S.ui.oddsTicket = (S.ui.oddsTicket || 0) + 1);
  bridge.call('getOdds', { lane: laneCode }).then((d) => {
    if (ticket !== S.ui.oddsTicket || S.ui.tab !== 'odds') return;
    const max = Math.max(...d.champions.map((c) => c.chance), 1e-9);
    const note = (c) => c.lastSeen < 0 ? t('odds.never') : c.lastSeen === 0 ? t('odds.last') : t(c.lastSeen === 1 ? 'odds.ago1' : 'odds.agoN', { n: c.lastSeen });
    const cls = (c) => c.chance === 0 ? 'zero cool' : !d.smart ? '' : c.weight > 1.0001 ? 'boost' : c.weight < 0.9999 ? 'cool' : '';
    $('.lane-odds-slot', body).innerHTML = d.lanes.length
      ? `<div class="lane-odds" title="${esc(t('odds.laneTitle'))}">${d.lanes.map((l) => `<span><svg><use href="#i-${l.lane}"/></svg>${pct(l.chance)}</span>`).join('')}</div>` : '';
    $('.odds-list', body).innerHTML = d.champions.length ? d.champions.map((c, i) => `
      <div class="odds-row ${cls(c)}" title="${esc(c.name)}: ${pct(c.chance)}">
        <span class="rk">${i + 1}</span>${avatar({ championId: c.id, name: c.name, image: c.image })}
        <span style="min-width:0"><div class="nm">${esc(c.name)}</div><div class="bar"><i style="width:${(c.chance / max) * 100}%"></i></div><div class="note">${esc(note(c))}</div></span>
        <span class="pc">${pct(c.chance)}</span>
      </div>`).join('') : `<div class="empty"><b>${esc(t('odds.noneTitle'))}</b>${esc(t('odds.noneText'))}</div>`;
  }, fail);
}

// ------------------------------------------------------------------ actions
async function spin() {
  const btn = $('#spin-btn');
  if (btn.disabled || S.ui.rolling) return;
  S.ui.rolling = true;
  renderSpin();
  play('spin');
  try {
    const data = await bridge.call('spin', { lane: S.state.settings.laneChoice });
    if (anim()) await runReels(data.match);
    setState(data.state);
    S.ui.reveal = 'all';
    S.ui.stageKey = '';
    play('reveal');
  } catch (err) {
    fail(err);
  } finally {
    S.ui.rolling = false;
    render();
  }
}

function reelPool(laneCode, finalId) {
  const blocked = blOn() ? new Set(S.state.blacklist.map((b) => b.championId)) : new Set();
  let pool = (S.catalog?.champions || []).filter((c) => c.lanes.includes(laneCode) && !blocked.has(c.id) && c.id !== finalId);
  if (pool.length < 8) pool = (S.catalog?.champions || []).filter((c) => c.id !== finalId);
  return pool;
}

async function runReels(match) {
  const stage = $('#stage');
  const picks = match.autofill ? [match.main, match.off] : [match.main];
  stage.className = 'stage';
  stage.innerHTML = `<div class="reel-wrap">${picks.map((p, i) => `
    ${picks.length > 1 ? `<div class="reel-label">${esc(t(i === 0 ? 'card.main' : 'card.autofill'))} · ${esc(lane(p.lane))}</div>` : `<div class="reel-label">${esc(lane(p.lane))}</div>`}
    <div class="reel" data-i="${i}"><div class="reel-strip"></div><div class="reel-marker"></div></div>`).join('')}</div>`;
  S.ui.stageKey = '';
  const runs = picks.map((p, i) => spinReel($(`.reel[data-i="${i}"]`, stage), p, 2300 + i * 600));
  await Promise.all(runs);
  await sleep(380);
}

function spinReel(reel, pick, duration) {
  const strip = $('.reel-strip', reel);
  const pool = reelPool(pick.lane, pick.championId);
  const total = 38, winAt = 33;
  const tiles = [];
  for (let i = 0; i < total; i++) {
    const c = i === winAt ? { id: pick.championId, name: pick.name, image: pick.image } : pool[Math.floor(Math.random() * pool.length)] || { id: '?', name: '?', image: '' };
    tiles.push(`<div class="reel-item ${i === winAt ? 'target' : ''}"><img src="${esc(url.square(c.image || c.id + '.png'))}" alt="" data-fb="${esc(initials(c.name))}"></div>`);
  }
  strip.innerHTML = tiles.join('');
  const center = reel.clientWidth / 2 - 60;
  const start = center - 2 * REEL_ITEM;
  const end = center - winAt * REEL_ITEM + (Math.random() * 40 - 20);
  const a = strip.animate([{ transform: `translateX(${start}px)` }, { transform: `translateX(${end}px)` }],
    { duration, easing: 'cubic-bezier(.06,.55,.1,1)', fill: 'forwards' });
  let last = null;
  let raf = 0;
  const tick = () => {
    const m = new DOMMatrixReadOnly(getComputedStyle(strip).transform);
    const idx = Math.round((center - m.m41) / REEL_ITEM);
    if (idx !== last) { if (last !== null) play('tick'); last = idx; }
    raf = requestAnimationFrame(tick);
  };
  raf = requestAnimationFrame(tick);
  return a.finished.then(() => {
    cancelAnimationFrame(raf);
    strip.animate([{ transform: `translateX(${end}px)` }, { transform: `translateX(${center - winAt * REEL_ITEM}px)` }], { duration: 260, easing: 'ease-out', fill: 'forwards' });
    $('.reel-item.target', strip)?.classList.add('win');
  });
}

async function rerollChampion(which, laneCode) {
  try {
    await call('rerollChampion', laneCode ? { which, lane: laneCode } : { which });
    play('reroll');
    S.ui.reveal = which;
    if (S.ui.played === which) S.ui.played = null;
    S.ui.stageKey = '';
    render();
  } catch (err) { fail(err); }
}

async function report(result) {
  const m = currentMatch();
  if (!isPending(m)) return;
  const played = m.autofill ? S.ui.played : 'main';
  if (!played) { toast(t('res.chooseFirst'), 'error'); return; }
  const pick = played === 'autofill' ? m.off : m.main;
  const { progress } = S.state;
  const nextStreak = progress.winStreak + 1;
  const tokenNext = nextStreak % progress.winsPerToken === 0;
  const p = { name: esc(pick.name), lane: esc(lane(pick.lane)), streak: nextStreak };
  const html = result === 'win'
    ? t('confirm.win', p) + (tokenNext ? t('confirm.winToken') : t('confirm.winProgress', { p: nextStreak % progress.winsPerToken, n: progress.winsPerToken }))
    : t(blOn() ? 'confirm.loss' : 'confirm.lossNoBl', p);
  const ok = await openModal({
    title: t(result === 'win' ? 'confirm.winTitle' : 'confirm.lossTitle'),
    html, media: avatar(pick), ok: t(result === 'win' ? 'confirm.yesWon' : 'confirm.yesLost'), variant: result === 'win' ? 'success' : 'danger',
  });
  if (!ok) return;
  try {
    const data = await call('reportResult', { result, played: m.autofill ? played : 'main' });
    S.ui.stageKey = '';
    render();
    showOutcome(data.outcome);
  } catch (err) { fail(err); }
}

function showOutcome(o) {
  const win = o.result === 'win';
  play(win ? 'win' : 'loss');
  if (o.tokenEarned) play('token');
  if (o.tokenEarned) $('#tokens')?.classList.add('bump');
  if (!anim()) {
    toast(win ? t('toast.victory', { name: o.championName }) + (o.tokenEarned ? t('toast.token') : '')
      : t(o.blacklisted ? 'toast.defeatBl' : 'toast.defeat', { name: o.championName }), win ? 'success' : 'error');
    return;
  }
  const el = $('#outcome');
  el.className = `outcome ${win ? 'win' : 'loss'}`;
  const line = win ? t('outcome.carries', { name: o.championName }) : o.blacklisted ? t('outcome.blacklisted', { name: o.championName }) : t('outcome.streakReset');
  el.innerHTML = `<div class="burst"></div><div class="word"><h1>${esc(t(win ? 'outcome.victory' : 'outcome.defeat'))}</h1>
    <p>${esc(line)}</p>
    ${o.tokenEarned ? `<div class="token-earned"><svg><use href="#i-token"/></svg>${esc(t('outcome.token'))}</div>` : ''}</div>`;
  el.hidden = false;
  clearTimeout(showOutcome.t);
  showOutcome.t = setTimeout(() => { el.hidden = true; }, o.tokenEarned ? 2600 : 2150);
}

async function resurrect() {
  const id = S.ui.selectedBl;
  const entry = S.state.blacklist.find((b) => b.championId === id);
  if (!entry) return;
  const tokens = S.state.progress.tokens;
  const ok = await openModal({
    title: t('resurrect.title', { name: entry.name }),
    html: t('resurrect.body', { name: esc(entry.name), n: tokens - 1 }),
    media: '<svg><use href="#i-token"/></svg>', ok: t('resurrect.ok'), variant: 'teal',
  });
  if (!ok) return;
  try {
    const card = $(`.bl-card[data-id="${CSS.escape(id)}"]`);
    if (card && anim()) { card.classList.add('rising'); play('resurrect'); await sleep(650); } else play('resurrect');
    await call('resurrect', { championId: id });
    S.ui.selectedBl = null;
    render();
    toast(t('resurrect.done', { name: entry.name }), 'success');
  } catch (err) { fail(err); render(); }
}

function showHistoryDetail(id) {
  const m = S.state.history.find((h) => h.id === id);
  if (!m) return;
  const pickRow = (p, role) => {
    const played = m.result !== 'pending' && (m.played || 'main') === role;
    return `<div class="detail-pick ${played ? 'played' : ''}">${avatar(p)}
      <div><div class="hist-name">${esc(p.name)}${m.autofill ? ` <small style="color:var(--muted)">(${esc(t(role === 'autofill' ? 'detail.autofill' : 'detail.main'))})</small>` : ''}</div>
      <div class="hist-meta"><svg><use href="#i-${p.lane}"/></svg>${esc(lane(p.lane))}${played ? ` · ${esc(t('detail.played'))}` : ''}</div></div>
      ${p.items.length ? `<div class="detail-items">${p.items.map(itemIcon).join('')}</div>` : ''}</div>`;
  };
  const resultText = t(m.result === 'pending' ? 'hist.pending' : m.result === 'win' ? 'card.victory' : 'card.defeat');
  openModal({
    title: `${resultText} · ${fmtDate(m.createdAt)}`,
    html: `<div class="detail">${pickRow(m.main, 'main')}${m.autofill ? pickRow(m.off, 'autofill') : ''}
      ${m.tokenEarned ? `<div>${esc(t('detail.token'))}</div>` : ''}${m.blacklisted ? `<div style="color:#ffa3a7">${esc(t('detail.bl'))}</div>` : ''}
      ${m.rerolls ? `<div style="font-size:12.5px">${esc(t('detail.rerolls', { n: m.rerolls }))}</div>` : ''}
      ${m.resolvedAt ? `<div style="font-size:12.5px">${esc(t('detail.registered', { date: fmtDate(m.resolvedAt) }))}</div>` : ''}</div>`,
    ok: t('confirm.close'), cancel: null, variant: m.result === 'win' ? 'success' : m.result === 'loss' ? 'danger' : '',
  });
}

// ------------------------------------------------------------------ rank widget
function openRank(open) {
  const pop = $('#rank-pop');
  if (open === undefined) open = pop.hidden;
  pop.hidden = !open;
  if (!open) return;
  const { rank } = S.state;
  const sel = $('#rank-tier-select');
  sel.innerHTML = TIERS.map((x) => `<option value="${x}" ${x === rank.tier ? 'selected' : ''}>${esc(tier(x))}</option>`).join('');
  $('#rank-div-select').value = rank.division || 'IV';
  $('#rank-lp-input').value = rank.lp;
  $('#rank-error').textContent = '';
  syncRankInputs();
  sel.focus();
}
function syncRankInputs() {
  const x = $('#rank-tier-select').value;
  const apex = APEX.has(x);
  $('#rank-div-select').disabled = apex;
  $('#rank-lp-input').max = apex ? 9999 : 100;
  $('#rank-pop').style.setProperty('--c', RANK_COLOR[x]);
}
async function saveRank() {
  const x = $('#rank-tier-select').value;
  const lp = Number($('#rank-lp-input').value);
  const max = APEX.has(x) ? 9999 : 100;
  if (!Number.isInteger(lp)) { $('#rank-error').textContent = t('rank.lpWhole'); play('error'); return; }
  if (lp < 0 || lp > max) { $('#rank-error').textContent = t('rank.lpRange', { max }); play('error'); return; }
  try {
    await call('setRank', { tier: x, division: APEX.has(x) ? '' : $('#rank-div-select').value, lp });
    openRank(false);
    play('click');
    renderTopbar();
    toast(t('rank.saved'), 'success', 1800);
  } catch (err) { $('#rank-error').textContent = errorText(err); play('error'); }
}
$('#rank-widget').addEventListener('click', (e) => { e.stopPropagation(); openRank(); });
$('#rank-tier-select').addEventListener('change', syncRankInputs);
$('#rank-save').addEventListener('click', saveRank);
$('#rank-cancel').addEventListener('click', () => openRank(false));
$('#rank-pop').addEventListener('keydown', (e) => { if (e.key === 'Enter') saveRank(); });
document.addEventListener('mousedown', (e) => { if (!$('#rank-pop').hidden && !e.target.closest('#rank-pop, #rank-widget')) openRank(false); });

// ------------------------------------------------------------------ settings
function openSettings() { $('#settings').hidden = false; $('#settings-backdrop').hidden = false; syncSettings(); setTimeout(() => $('#settings-close').focus(), 30); }
function closeSettings() { $('#settings').hidden = true; $('#settings-backdrop').hidden = true; }
function syncSettings() {
  if (!S.state) return;
  const s = S.state.settings;
  $('#set-lang').value = s.language || 'en';
  $('#set-mode').value = s.gameMode;
  $('#set-items').checked = s.randomItems;
  $('#set-blacklist').checked = s.blacklistEnabled !== false;
  $('#set-main').value = s.mainLane;
  $('#set-autofill').checked = s.autofillEnabled;
  $('#set-autofill-lane').value = s.autofillLane;
  $$('#set-autofill-lane option').forEach((o) => { o.disabled = o.value === s.mainLane; });
  $('#set-live').checked = s.liveTracking;
  $('#set-ranksync').checked = s.liveRankSync;
  $('#set-rankqueue').value = s.rankQueue || 'SOLO';
  $('#set-rankqueue').closest('.set-row').classList.toggle('disabled', !s.liveRankSync);
  const live = S.state.live || {};
  $('#set-live-status').textContent = !(s.liveTracking || s.liveRankSync) ? t('set.liveDisabled')
    : live.connected ? t('set.liveOn', { phase: livePhaseText() }) : t('set.liveOff');
  $('#set-rng').checked = s.smartRng;
  $('#set-rng-strength').value = s.rngStrength;
  $('#set-rng-strength').closest('.set-row').classList.toggle('disabled', !s.smartRng);
  $('#set-anim').checked = s.animations;
  $('#set-sound').checked = s.sound;
  $('#set-volume').value = Math.round(s.volume * 100);
  $('#set-volume').closest('.set-row').classList.toggle('disabled', !s.sound);
  const d = S.state.data;
  $('#set-data-info').textContent = d.phase === 'ready'
    ? t('set.dataReady', { v: d.version, n: d.championCount, state: t(d.source === 'online' && !d.offline ? 'set.upToDate' : 'set.offlineCache') })
    : t(d.phase === 'loading' ? 'set.downloading' : 'set.na');
}
function patch(p) { return call('updateSettings', { patch: p }).then(() => render(), (err) => { fail(err); syncSettings(); }); }

$('#btn-settings').addEventListener('click', () => { play('click'); openSettings(); });
$('#settings-close').addEventListener('click', closeSettings);
$('#settings-backdrop').addEventListener('click', closeSettings);
$('#set-lang').addEventListener('change', (e) => { patch({ language: e.target.value }).then(() => toast(t('toast.language'), 'info', 2500)); });
$('#set-mode').addEventListener('change', (e) => patch({ gameMode: e.target.value }));
$('#set-items').addEventListener('change', (e) => patch({ randomItems: e.target.checked }));
$('#set-blacklist').addEventListener('change', (e) => patch({ blacklistEnabled: e.target.checked }));
$('#set-main').addEventListener('change', (e) => {
  const main = e.target.value;
  const p = { mainLane: main };
  if (!S.state.settings.autofillEnabled) p.laneChoice = main;
  if (S.state.settings.autofillLane === main) p.autofillLane = main === 'SUPPORT' ? 'TOP' : 'SUPPORT';
  patch(p);
});
$('#set-autofill').addEventListener('change', (e) => patch({ autofillEnabled: e.target.checked }));
$('#set-autofill-lane').addEventListener('change', (e) => patch({ autofillLane: e.target.value }));
$('#set-anim').addEventListener('change', (e) => patch({ animations: e.target.checked }));
$('#set-rng').addEventListener('change', (e) => patch({ smartRng: e.target.checked }));
$('#set-live').addEventListener('change', (e) => patch({ liveTracking: e.target.checked }));
$('#set-ranksync').addEventListener('change', (e) => patch({ liveRankSync: e.target.checked }));
$('#set-rankqueue').addEventListener('change', (e) => patch({ rankQueue: e.target.value }));
$('#set-rng-strength').addEventListener('change', (e) => patch({ rngStrength: e.target.value }));
$('#set-sound').addEventListener('change', (e) => { patch({ sound: e.target.checked }).then(() => play('click')); });
$('#set-volume').addEventListener('change', (e) => { patch({ volume: Number(e.target.value) / 100 }).then(() => play('reroll')); });
$('#set-refresh').addEventListener('click', async () => {
  try { await call('retryData'); toast(t('toast.refresh')); render(); } catch (err) { fail(err); }
});
$('#set-folder').addEventListener('click', () => bridge.call('openDataFolder').catch(fail));

$$('[data-reset]').forEach((b) => b.addEventListener('click', async () => {
  const target = b.dataset.reset;
  const ok = await openModal({ title: t(`reset.${target}Title`), html: t(`reset.${target}Text`), ok: t('reset.ok'), variant: 'danger' });
  if (!ok) return;
  try {
    await call('reset', { target });
    S.ui.stageKey = '';
    render();
    toast(t(target === 'all' ? 'reset.doneAll' : 'reset.done'), 'success');
  } catch (err) { fail(err); }
}));

// ------------------------------------------------------------------ side panel, fullscreen, keys
$$('.tab').forEach((x) => x.addEventListener('click', () => { S.ui.tab = x.dataset.tab; play('click'); renderSide(); }));
$('#btn-side').addEventListener('click', () => document.body.classList.toggle('side-open'));
$('#side-close').addEventListener('click', () => document.body.classList.remove('side-open'));
document.addEventListener('mousedown', (e) => {
  if (document.body.classList.contains('side-open') && !e.target.closest('#side-panel, #btn-side, #modal')) document.body.classList.remove('side-open');
});
$('#spin-btn').addEventListener('click', spin);

function setFullscreenIcon(on) {
  S.ui.fullscreen = on;
  $('#btn-fullscreen use').setAttribute('href', on ? '#i-shrink' : '#i-expand');
}
function toggleFullscreen(force) {
  bridge.call('setFullscreen', force === undefined ? {} : { fullscreen: force }).then((d) => setFullscreenIcon(d.fullscreen), fail);
}
$('#btn-fullscreen').addEventListener('click', () => toggleFullscreen());
bridge.on('fullscreen', (d) => setFullscreenIcon(!!d.fullscreen));

document.addEventListener('keydown', (e) => {
  if (e.key === 'F11') { e.preventDefault(); toggleFullscreen(); return; }
  if (e.key === 'Escape') {
    if (!$('#modal').hidden) closeModal(false);
    else if (!$('#rank-pop').hidden) openRank(false);
    else if (!$('#settings').hidden) closeSettings();
    else if (document.body.classList.contains('side-open')) document.body.classList.remove('side-open');
    else if (S.ui.fullscreen) toggleFullscreen(false);
    return;
  }
  if (!$('#modal').hidden && e.key === 'Enter') { e.preventDefault(); closeModal(true); return; }
  const typing = e.target.closest?.('input, select, textarea, button');
  if ((e.code === 'Space') && !typing && $('#modal').hidden && $('#settings').hidden) { e.preventDefault(); spin(); }
});
document.addEventListener('contextmenu', (e) => { if (!e.target.closest('input')) e.preventDefault(); });

// ------------------------------------------------------------------ boot
function bootStatus(phase, message) {
  const boot = $('#boot');
  boot.classList.toggle('error', phase === 'error');
  $('#boot-msg').textContent = message;
  $('#boot-actions').hidden = phase !== 'error';
}
function noticeText(code) {
  const [key, arg] = String(code).split(':');
  return has(`notice.${key}`) ? t(`notice.${key}`, { file: arg || '' }) : code;
}
function finishBoot() {
  if (S.ui.booted) return;
  S.ui.booted = true;
  document.body.classList.remove('booting');
  for (const n of S.state.notices || []) toast(noticeText(n), 'error', 9000);
}
async function onStateEvent(state) {
  setState(state);
  try { await ensureCatalog(); } catch (err) { console.error(err); }
  S.ui.stageKey = '';
  updateBoot();
  render();
}
function updateBoot() {
  const d = S.state.data;
  if (d.phase === 'ready' || S.ui.continueWithoutData) finishBoot();
  else if (d.phase === 'error') bootStatus('error', t(d.offline ? 'boot.offline' : 'boot.failed'));
  else bootStatus('loading', t('boot.loading'));
}
$('#boot-retry').addEventListener('click', () => { bootStatus('loading', t('boot.contacting')); call('retryData').catch(fail); });
$('#boot-continue').addEventListener('click', () => { S.ui.continueWithoutData = true; finishBoot(); render(); });
bridge.on('state', (d) => onStateEvent(d.state));

// ------------------------------------------------------------------ live tracking (League client)
bridge.on('liveResult', (d) => {
  if (d.status === 'registered' && d.outcome) {
    closeModal(false); // a manual confirmation for the same match is no longer needed
    S.ui.stageKey = '';
    const o = d.outcome;
    toast(t('live.registered', { result: t(o.result === 'win' ? 'card.victory' : 'card.defeat'), name: o.championName }), o.result === 'win' ? 'success' : 'error', 6000);
    showOutcome(o);
  } else if (d.status === 'champion_mismatch') {
    toast(t('live.mismatch', { name: d.championName }), 'error', 9000);
  } else if (d.status === 'remake') {
    toast(t('live.remake'), 'info', 5000);
  }
});
bridge.on('rankSynced', (d) => {
  const rank = APEX.has(d.tier) ? tier(d.tier) : `${tier(d.tier)} ${d.division}`;
  toast(t('live.rankSynced', { rank, lp: d.lp }), 'success', 4500);
});

async function boot() {
  applyLanguage('en');
  if (!bridge.available) {
    bootStatus('error', t('boot.noHost'));
    $('#boot-actions').hidden = true;
    return;
  }
  const started = performance.now();
  try {
    const data = await bridge.call('getState');
    setState(data.state);
    bootStatus('loading', t('boot.loading'));
    await ensureCatalog();
    const info = await bridge.call('getAppInfo').catch(() => null);
    if (info) setFullscreenIcon(!!info.fullscreen);
  } catch (err) {
    bootStatus('error', t('boot.noCore', { e: errorText(err) }));
    return;
  }
  const wait = 900 - (performance.now() - started); // let the intro breathe for a moment
  if (wait > 0) await sleep(wait);
  render();
  updateBoot();
}
boot();
