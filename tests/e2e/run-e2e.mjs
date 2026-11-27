// run-e2e.mjs - drives the real web UI against the real C++ core (HostSim) in headless Chromium.
// usage: node tests/e2e/run-e2e.mjs <HostSim binary> <screenshot-dir>
// Requires the `playwright` package. The WebView2 bridge is emulated 1:1: page.postMessage(string)
// goes to HostSim's stdin, every stdout line is delivered as a web message event.
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import readline from 'node:readline';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const { chromium } = require('playwright');
const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const [hostBin, shotDir = path.join(os.tmpdir(), 'lolroulette-shots')] = process.argv.slice(2);
fs.mkdirSync(shotDir, { recursive: true });

let failures = 0, checks = 0;
const check = (cond, msg) => { checks++; if (!cond) { failures++; console.log('  FAIL', msg); } };
const step = (name) => console.log('•', name);

function startHost(dataDir, offline = false) {
  const child = spawn(hostBin, [path.join(ROOT, 'tests/fixtures'), dataDir, ...(offline ? ['--offline'] : [])], { stdio: ['pipe', 'pipe', 'inherit'] });
  const rl = readline.createInterface({ input: child.stdout });
  return { child, rl };
}

async function openApp(browser, host, viewport = { width: 1440, height: 900 }) {
  const page = await browser.newPage({ viewport, deviceScaleFactor: 1 });
  const errors = [];
  page.on('pageerror', (e) => errors.push(String(e)));
  page.on('console', (m) => { if (m.type() === 'error' && !/Failed to load resource/.test(m.text())) errors.push(m.text()); });
  await page.route('https://app.lolroulette/**', (route) => {
    const rel = decodeURIComponent(new URL(route.request().url()).pathname).replace(/^\//, '') || 'index.html';
    const file = path.join(ROOT, 'web', rel);
    if (!file.startsWith(path.join(ROOT, 'web')) || !fs.existsSync(file)) return route.fulfill({ status: 404, body: '' });
    const types = { '.html': 'text/html', '.css': 'text/css', '.js': 'text/javascript', '.png': 'image/png', '.ttf': 'font/ttf' };
    return route.fulfill({ status: 200, body: fs.readFileSync(file), contentType: types[path.extname(file)] || 'application/octet-stream' });
  });
  // artwork is unavailable in this sandbox -> exercises the missing-art fallbacks
  await page.route('https://img.lolroulette/**', (route) => route.fulfill({ status: 404, body: '' }));
  await page.exposeFunction('__hostPost', (s) => host.child.stdin.write(s.replace(/\n/g, ' ') + '\n'));
  host.rl.on('line', (line) => page.evaluate((m) => window.__hostDeliver(m), JSON.parse(line)).catch(() => {}));
  await page.addInitScript(() => {
    const listeners = [];
    window.chrome = { webview: { postMessage: (s) => window.__hostPost(s), addEventListener: (t, f) => listeners.push(f) } };
    window.__hostDeliver = (data) => listeners.forEach((f) => f({ data }));
  });
  await page.goto('https://app.lolroulette/index.html');
  return { page, errors };
}

const text = async (page, sel) => ((await page.locator(sel).first().textContent()) || '').trim();
const confirmModal = async (page) => { await page.locator('#modal-ok').click(); await page.waitForSelector('#modal', { state: 'hidden' }); };
const waitIdle = (page) => page.waitForFunction(() => !document.querySelector('#spin-btn').classList.contains('rolling'));

const browser = await chromium.launch();
const dataDir = fs.mkdtempSync(path.join(os.tmpdir(), 'lolr-e2e-'));
let host = startHost(dataDir);
let { page, errors } = await openApp(browser, host);

step('boot screen disappears once data is ready');
await page.waitForFunction(() => !document.body.classList.contains('booting'), null, { timeout: 15000 });
check((await text(page, '#data-pill')).includes('16.23.1'), 'data pill shows patch');
check(await page.locator('#spin-btn').isEnabled(), 'spin enabled');
await page.screenshot({ path: path.join(shotDir, '01-empty.png') });

step('lane selection + spin with reveal reel');
await page.locator('.lane-btn[data-lane="MID"]').click();
await page.waitForSelector('.lane-btn[data-lane="MID"].active');
await page.locator('#spin-btn').click();
await page.waitForSelector('.reel', { timeout: 3000 });
await page.waitForTimeout(900);
await page.screenshot({ path: path.join(shotDir, '02-reel.png') });
await waitIdle(page);
await page.waitForSelector('.champ-card');
const champ1 = await text(page, '.champ-name');
check(champ1.length > 0, 'champion name shown');
check((await text(page, '.champ-card .lane-chip')).toUpperCase().includes('MID'), 'lane chip says Mid');
check(await page.locator('#spin-btn').isDisabled(), 'spin locked while result pending');
check((await page.locator('.item-slot:not(.empty-slot)').count()) === 6, 'six items');
check((await text(page, '.champ-card .odds-chip')).includes('% roll'), 'roll chance chip');
await page.waitForTimeout(1200);
await page.screenshot({ path: path.join(shotDir, '03-revealed.png') });

step('reroll a single item and the whole build');
const firstItem = await text(page, '.item-slot[data-slot="0"] .item-name');
const firstCat = await page.locator('.item-slot[data-slot="0"] .item-cat').getAttribute('class');
const secondItem = await text(page, '.item-slot[data-slot="1"] .item-name');
await page.locator('.item-reroll[data-slot="0"]').click();
await page.waitForFunction((n) => document.querySelector('.item-slot[data-slot="0"] .item-name')?.innerText !== n, firstItem);
check((await text(page, '.item-slot[data-slot="1"] .item-name')) === secondItem, 'other slots unchanged');
check((await page.locator('.item-slot[data-slot="0"] .item-cat').getAttribute('class')) === firstCat, 'rerolled slot keeps its category');
await page.locator('#reroll-build').click();
await page.waitForTimeout(300);
check((await page.locator('.item-slot:not(.empty-slot)').count()) === 6, 'still six after full reroll');

step('win three in a row -> token');
for (let i = 0; i < 3; i++) {
  if (i > 0) { await page.locator('#spin-btn').click(); await waitIdle(page); }
  await page.locator('#btn-won').click();
  await page.waitForSelector('#modal:not([hidden])');
  if (i === 2) check((await text(page, '#modal-body')).includes('Resurrection Token'), 'modal announces token');
  await confirmModal(page);
  if (i === 2) { await page.waitForTimeout(500); await page.screenshot({ path: path.join(shotDir, '04-victory-token.png') }); }
  await page.waitForSelector('#outcome', { state: 'hidden', timeout: 5000 });
}
check((await text(page, '.tokens .num')) === '1', 'one token after 3 wins');
check((await text(page, '.pips .frac')) === '0/3', 'progress resets to 0/3');
check((await text(page, '.streak-label b')) === '3', 'streak 3');

step('loss blacklists the played champion, keeps the token');
await page.locator('#spin-btn').click(); await waitIdle(page);
const lost = await text(page, '.champ-name');
await page.locator('#btn-lost').click();
await page.waitForSelector('#modal:not([hidden])');
check((await text(page, '#modal-body')).toLowerCase().includes('blacklisted'), 'loss modal warns');
await confirmModal(page);
await page.waitForSelector('#outcome', { state: 'hidden', timeout: 5000 });
check((await text(page, '#bl-count')) === '1', 'blacklist badge 1');
check((await text(page, '.tokens .num')) === '1', 'token kept after loss');
check((await text(page, '.streak-label b')) === '0', 'streak reset');
await page.locator('#tab-blacklist').click();
check((await text(page, '.bl-card .nm')).toUpperCase() === lost.toUpperCase(), 'lost champion listed');
await page.screenshot({ path: path.join(shotDir, '05-blacklist.png') });

step('resurrect consumes the token');
check(await page.locator('#btn-resurrect').isDisabled(), 'resurrect disabled before selection');
await page.locator('.bl-card').first().click();
check(await page.locator('#btn-resurrect').isEnabled(), 'resurrect enabled after selection');
await page.locator('#btn-resurrect').click();
await page.waitForSelector('#modal:not([hidden])');
await confirmModal(page);
await page.waitForFunction(() => document.querySelector('#bl-count').innerText === '0', null, { timeout: 4000 });
check((await text(page, '.tokens .num')) === '0', 'token spent');

step('history shows coloured rows');
await page.locator('#tab-history').click();
check((await page.locator('.hist-row.win').count()) === 3 && (await page.locator('.hist-row.loss').count()) === 1, 'history 3W 1L');
await page.locator('.hist-row').first().click();
await page.waitForSelector('#modal:not([hidden])');
check((await page.locator('#modal .detail-pick').count()) >= 1, 'history detail opens');
await confirmModal(page);

step('smart rng: odds chip, odds tab, toggle');
await page.locator('#tab-odds').click();
await page.waitForSelector('.odds-row', { timeout: 4000 });
check((await page.locator('.odds-row').count()) >= 50, 'odds list populated');
check((await page.locator('.odds-row.zero').count()) >= 1, "last match's champion shows 0%");
check((await text(page, '.odds-head b')).includes('Smart RNG'), 'smart rng header');
await page.screenshot({ path: path.join(shotDir, '05b-odds.png') });
await page.locator('.odds-lanes button[data-lane="RANDOM"]').click();
await page.waitForSelector('.lane-odds span', { timeout: 4000 });
check((await page.locator('.lane-odds span').count()) === 5, 'lane odds for random lane');
await page.locator('#btn-settings').click();
await page.locator('label:has(#set-rng)').click();
await page.waitForTimeout(250);
await page.locator('#settings-close').click();
await page.waitForFunction(() => document.querySelector('.odds-head b')?.textContent.includes('Pure'), null, { timeout: 4000 });
check(true, 'pure random header');
await page.locator('#btn-settings').click();
await page.locator('label:has(#set-rng)').click();
await page.waitForTimeout(250);
await page.locator('#settings-close').click();
await page.locator('#tab-history').click();

step('rank widget: apex tier has no division');
await page.locator('#rank-widget').click();
await page.selectOption('#rank-tier-select', 'GRANDMASTER');
check(await page.locator('#rank-div-select').isDisabled(), 'division disabled for apex');
await page.fill('#rank-lp-input', '612');
await page.locator('#rank-save').click();
await page.waitForSelector('#rank-pop', { state: 'hidden' });
check((await text(page, '#rank-tier')) === 'Grandmaster' && (await text(page, '#rank-lp')) === '612 LP', 'rank saved');
await page.locator('#rank-widget').click();
await page.selectOption('#rank-tier-select', 'GOLD');
await page.fill('#rank-lp-input', '140');
await page.locator('#rank-save').click();
await page.waitForTimeout(200);
check((await text(page, '#rank-error')).includes('100'), 'invalid LP rejected by core');
await page.selectOption('#rank-div-select', 'II');
await page.fill('#rank-lp-input', '54');
await page.locator('#rank-save').click();
await page.waitForSelector('#rank-pop', { state: 'hidden' });
check((await text(page, '#rank-tier')) === 'Gold II', 'gold II saved');

step('autofill protection');
await page.locator('#btn-settings').click();
await page.selectOption('#set-main', 'MID');
await page.waitForTimeout(150);
await page.selectOption('#set-autofill-lane', 'SUPPORT');
await page.waitForTimeout(150);
await page.locator('label:has(#set-autofill)').click();
await page.waitForTimeout(200);
await page.screenshot({ path: path.join(shotDir, '06-settings.png') });
await page.locator('#settings-close').click();
check((await page.locator('.autofill-banner').count()) === 1, 'autofill banner');
await page.locator('#spin-btn').click(); await waitIdle(page);
check((await page.locator('.champ-card').count()) === 2, 'two cards');
const mainName = await text(page, '.champ-card:nth-child(1) .champ-name');
const offName = await text(page, '.champ-card:nth-child(2) .champ-name');
check(mainName !== offName, 'different champions');
check(await page.locator('#btn-lost').isDisabled(), 'result locked until played champion chosen');
await page.locator('.reroll-champ[data-which="autofill"]').click();
await page.waitForFunction((n) => document.querySelector('.champ-card:nth-child(2) .champ-name')?.innerText !== n, offName);
check((await text(page, '.champ-card:nth-child(1) .champ-name')) === mainName, 'main unchanged after autofill reroll');
const off2 = await text(page, '.champ-card:nth-child(2) .champ-name');
await page.locator('.played-toggle[data-played="autofill"]').click();
check(await page.locator('#btn-lost').isEnabled(), 'result unlocked');
await page.waitForTimeout(1000);
await page.screenshot({ path: path.join(shotDir, '07-autofill.png') });
await page.locator('#btn-lost').click();
await confirmModal(page);
await page.waitForSelector('#outcome', { state: 'hidden', timeout: 5000 });
await page.locator('#tab-blacklist').click();
const blNames = await page.locator('.bl-card .nm').allTextContents();
check(blNames.map((s) => s.toUpperCase()).includes(off2.toUpperCase()), 'autofill champion blacklisted');
check(!blNames.map((s) => s.toUpperCase()).includes(mainName.toUpperCase()), 'main champion not blacklisted');

step('random items toggle off/on');
await page.locator('#items-toggle').click();
await page.waitForSelector('.items-empty');
await page.locator('#items-toggle').click();
await page.waitForTimeout(200);

step('champion rerolls: 3 per match, shared');
await page.locator('#spin-btn').click(); await waitIdle(page);
const mainBefore = await text(page, '.champ-card:nth-child(1) .champ-name');
const offBefore = await text(page, '.champ-card:nth-child(2) .champ-name');
check((await text(page, '.reroll-champ[data-which="main"]')).includes('3 left'), 'shows 3 rerolls left');
await page.locator('.reroll-champ[data-which="main"]').click();
await page.waitForFunction((n) => document.querySelector('.champ-card:nth-child(1) .champ-name')?.textContent !== n, mainBefore);
check((await text(page, '.champ-card:nth-child(2) .champ-name')) === offBefore, 'main reroll keeps autofill champion');
check((await text(page, '.reroll-champ[data-which="autofill"]')).includes('2 left'), 'budget is shared');
await page.locator('.reroll-champ[data-which="main"]').click(); await page.waitForTimeout(250);
await page.locator('.reroll-champ[data-which="autofill"]').click(); await page.waitForTimeout(250);
check(await page.locator('.reroll-champ[data-which="main"]').isDisabled(), 'no 4th reroll (main)');
check(await page.locator('.reroll-champ[data-which="autofill"]').isDisabled(), 'no 4th reroll (autofill)');
check((await text(page, '.reroll-champ[data-which="main"]')).includes('No rerolls'), 'no rerolls label');
await page.locator('.played-toggle[data-played="main"]').click();
await page.locator('#btn-won').click(); await confirmModal(page);
await page.waitForSelector('#outcome', { state: 'hidden', timeout: 5000 });

step('blacklist system can be switched off');
const blBefore = await text(page, '#bl-count');
await page.locator('#btn-settings').click();
await page.locator('label:has(#set-blacklist)').click();
await page.waitForTimeout(250);
await page.locator('#settings-close').click();
await page.locator('#spin-btn').click(); await waitIdle(page);
step('lane-specific reroll under the champion');
check(await page.locator('.lr-btn[data-which="autofill"][data-lane="MID"]').isDisabled(), "autofill card can't take the main lane");
await page.locator('.lr-btn[data-which="main"][data-lane="TOP"]').click();
await page.waitForFunction(() => document.querySelector('.champ-card:nth-child(1) .lane-chip')?.textContent.includes('Top'), null, { timeout: 4000 });
check((await text(page, '.champ-card:nth-child(2) .lane-chip')).includes('Support'), 'autofill card keeps its lane');
check(await page.locator('.lr-btn[data-which="autofill"][data-lane="TOP"]').isDisabled(), 'new main lane now blocked for autofill');
check((await text(page, '.reroll-champ[data-which="main"]')).includes('2 left'), 'lane reroll uses the budget');
await page.waitForTimeout(900);
await page.screenshot({ path: path.join(shotDir, '07d-lane-reroll.png') });
await page.locator('.played-toggle[data-played="main"]').click();
await page.locator('#btn-lost').click();
check((await text(page, '#modal-body')).includes('stays in the pool'), 'loss modal says no blacklist');
await confirmModal(page);
await page.waitForSelector('#outcome', { state: 'hidden', timeout: 5000 });
check((await text(page, '#bl-count')) === blBefore, 'loss did not blacklist');
await page.locator('#tab-blacklist').click();
check((await page.locator('.bl-off').count()) === 1, 'blacklist-off banner');
await page.screenshot({ path: path.join(shotDir, '07b-blacklist-off.png') });
await page.locator('#btn-settings').click();
await page.locator('label:has(#set-blacklist)').click();
await page.waitForTimeout(250);
await page.locator('#settings-close').click();
check((await page.locator('.bl-off').count()) === 0, 'blacklist back on');
await page.locator('#tab-history').click();

step('language switching');
for (const [code, spinLabel, historyTab] of [['tr', 'Rastgele Şampiyon', 'Geçmiş'], ['de', 'Zufälliger Champion', 'Verlauf']]) {
  await page.locator('#btn-settings').click();
  await page.selectOption('#set-lang', code);
  await page.waitForFunction((l) => document.documentElement.lang === l, code, { timeout: 4000 });
  await page.waitForTimeout(300);
  check((await text(page, '#settings h2')) !== 'Settings', `settings title translated (${code})`);
  await page.locator('#settings-close').click();
  check((await text(page, '.spin-label')) === spinLabel, `spin label in ${code}`);
  check((await text(page, '#tab-history span')) === historyTab, `history tab in ${code}`);
  await page.screenshot({ path: path.join(shotDir, `07c-lang-${code}.png`) });
}
await page.locator('#btn-settings').click();
await page.selectOption('#set-lang', 'en');
await page.waitForFunction(() => document.documentElement.lang === 'en');
await page.locator('#settings-close').click();
check((await text(page, '.spin-label')) === 'Random Champion', 'back to English');

step('live tracking (simulated League client)');
const fixtureChamps = JSON.parse(fs.readFileSync(path.join(ROOT, 'tests/fixtures/champion.json'), 'utf8')).data;
const keyOf = (name) => Object.values(fixtureChamps).find((c) => c.name.toUpperCase() === name.toUpperCase()).key;
const simLive = (kind, payload) => page.evaluate(([k, p]) => window.chrome.webview.postMessage(JSON.stringify({ id: 'sim', cmd: 'simLive', args: { kind: k, payload: p } })), [kind, payload]);
const eog = (gameId, key, win) => ({ gameId, gameLength: 1700, gameType: 'MATCHED_GAME', gameMode: 'CLASSIC', localPlayer: { championId: Number(key), stats: { [win ? 'WIN' : 'LOSE']: 1 } },
  teams: [{ isPlayerTeam: true, isWinningTeam: win }, { isPlayerTeam: false, isWinningTeam: !win }] });
await simLive('status', { connected: true, phase: 'InProgress' });
await page.waitForFunction(() => document.querySelector('#live-pill')?.textContent === 'In game', null, { timeout: 4000 });
check(await page.locator('#live-pill.ingame').isVisible(), 'live pill shows in game');
await page.locator('#spin-btn').click(); await waitIdle(page);
const streakBefore = Number(await text(page, '.streak-label b'));
const liveOffName = await text(page, '.champ-card:nth-child(2) .champ-name');
await simLive('eog', eog(9001, keyOf(liveOffName), true));
await page.waitForFunction(() => [...document.querySelectorAll('.toast')].some((x) => x.textContent.includes('registered automatically')), null, { timeout: 4000 });
await page.waitForTimeout(500);
await page.screenshot({ path: path.join(shotDir, '07e-live-result.png') });
await page.waitForSelector('#outcome', { state: 'hidden', timeout: 5000 });
check(Number(await text(page, '.streak-label b')) === streakBefore + 1, 'auto win counted');
check(await page.locator('#spin-btn').isEnabled(), 'match closed automatically');
check((await page.locator('.hist-row').first().getAttribute('class')).includes('win'), 'history shows the auto win');
await page.locator('#spin-btn').click(); await waitIdle(page);
const cardNames = (await page.locator('.champ-name').allTextContents()).map((x) => x.toUpperCase());
const other = Object.values(fixtureChamps).find((c) => !cardNames.includes(c.name.toUpperCase()));
await simLive('eog', eog(9002, other.key, false));
await page.waitForFunction(() => [...document.querySelectorAll('.toast')].some((x) => x.textContent.includes("isn't your rolled champion")), null, { timeout: 4000 });
check(await page.locator('#spin-btn').isDisabled(), 'other champion: match stays open');
await page.locator('.played-toggle[data-played="main"]').click();
await page.locator('#btn-won').click(); await confirmModal(page);
await page.waitForSelector('#outcome', { state: 'hidden', timeout: 5000 });
await simLive('ranked', { queues: [{ queueType: 'RANKED_SOLO_5x5', tier: 'DIAMOND', division: 'I', leaguePoints: 33 }] });
await page.waitForFunction(() => document.querySelector('#rank-lp')?.textContent === '33 LP', null, { timeout: 4000 });
check((await text(page, '#rank-tier')) === 'Diamond I', 'rank synced from client');
await page.locator('#btn-settings').click();
check((await text(page, '#set-live-status')).includes('connected'), 'settings show client status');
await page.locator('#settings-close').click();
await simLive('status', { connected: false, phase: '' });
await page.waitForFunction(() => document.querySelector('#live-pill')?.textContent === 'Client offline', null, { timeout: 4000 });

step('persistence across restart');
await page.close();
host.child.kill(); await new Promise((r) => setTimeout(r, 200));
host = startHost(dataDir);
({ page, errors } = await openApp(browser, host));
await page.waitForFunction(() => !document.body.classList.contains('booting'), null, { timeout: 15000 });
check((await text(page, '#bl-count')) === '1', 'blacklist persisted');
check((await page.locator('.hist-row').count()) === 9, 'history persisted');
check((await text(page, '#rank-tier')) === 'Diamond I', 'rank persisted');
check((await page.locator('.autofill-banner').count()) === 1, 'settings persisted');
await page.screenshot({ path: path.join(shotDir, '08-restarted.png') });

step('responsive layouts');
await page.setViewportSize({ width: 1280, height: 760 });
await page.waitForTimeout(300);
await page.screenshot({ path: path.join(shotDir, '09-1280.png') });
await page.locator('#btn-side').click();
await page.waitForTimeout(450);
await page.screenshot({ path: path.join(shotDir, '10-1280-side.png') });
await page.keyboard.press('Escape');
await page.setViewportSize({ width: 1024, height: 700 });
await page.waitForTimeout(300);
const overflowX = await page.evaluate(() => document.documentElement.scrollWidth > window.innerWidth + 1);
check(!overflowX, 'no horizontal overflow at 1024px');
await page.setViewportSize({ width: 1440, height: 900 });

step('reset all');
await page.locator('#btn-settings').click();
await page.locator('[data-reset="all"]').click();
await confirmModal(page);
await page.waitForTimeout(200);
await page.keyboard.press('Escape');
check((await page.locator('.hist-row').count()) === 0, 'history cleared');
check((await text(page, '#bl-count')) === '0', 'blacklist cleared');
check((await text(page, '#rank-tier')) === 'Iron IV', 'rank reset');
check(errors.length === 0, 'no page errors: ' + errors.join(' | '));
await page.close();
host.child.kill();

step('offline first start shows error, retry recovers');
const offDir = fs.mkdtempSync(path.join(os.tmpdir(), 'lolr-e2e-off-'));
host = startHost(offDir, true);
({ page, errors } = await openApp(browser, host));
await page.waitForSelector('#boot-actions:not([hidden])', { timeout: 8000 });
check((await text(page, '#boot-msg')).toLowerCase().includes('internet'), 'offline message');
await page.screenshot({ path: path.join(shotDir, '11-offline.png') });
await page.locator('#boot-retry').click();
await page.waitForFunction(() => !document.body.classList.contains('booting'), null, { timeout: 8000 });
check(await page.locator('#spin-btn').isEnabled(), 'spin enabled after retry');
check(errors.length === 0, 'no page errors (offline run): ' + errors.join(' | '));
host.child.kill();

await browser.close();
console.log(`${checks} checks, ${failures} failures`);
process.exit(failures ? 1 : 0);
