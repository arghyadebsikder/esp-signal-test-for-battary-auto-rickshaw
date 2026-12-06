// Headless browser check of the website in demo mode (needs `playwright` for Node and a Chrome).
//   NODE_PATH=/opt/node-tools/node_modules node tools/browser_test.js [url] [chrome-path]
// Starts nothing itself: run tools/dev_server.sh first (default url http://localhost:8000/).
// Loads ?demo=1 at phone and laptop size, clicks every tab and form, fails on any console
// error / page error / failed request, and saves screenshots to tools/screenshots/.
const { chromium } = require('playwright');
const path = require('path');
const fs = require('fs');

const base = process.argv[2] || 'http://localhost:8000/';
const chrome = process.argv[3] || '/usr/bin/google-chrome';
const outDir = path.join(__dirname, 'screenshots');
fs.mkdirSync(outDir, { recursive: true });
let failures = 0;
const check = (ok, msg) => { console.log((ok ? 'ok   ' : 'FAIL ') + msg); if (!ok) failures++; };

(async () => {
  const browser = await chromium.launch({ executablePath: chrome, args: ['--no-sandbox'] });
  for (const [name, w, h, dpr] of [['phone', 390, 844, 2.625], ['phone-wide', 412, 915, 3], ['laptop', 1280, 800, 1], ['laptop-hidpi', 1280, 800, 2]]) {
    const ctx = await browser.newContext({ viewport: { width: w, height: h }, deviceScaleFactor: dpr });
    const page = await ctx.newPage();
    const errors = [];
    page.on('console', (m) => { if (m.type() === 'error' || m.type() === 'warning') errors.push(m.type() + ': ' + m.text()); });
    page.on('pageerror', (e) => errors.push('pageerror: ' + e.message));
    page.on('requestfailed', (r) => errors.push('requestfailed: ' + r.url()));
    page.on('dialog', async (d) => { errors.push('native dialog used: ' + d.type()); await d.dismiss(); });

    // PIN screen
    await page.goto(base, { waitUntil: 'load' });
    await page.screenshot({ path: path.join(outDir, `${name}-pin.png`) });
    await page.goto(base + '?demo=1', { waitUntil: 'load' });
    await page.waitForSelector('#app:not([hidden])', { timeout: 8000 });
    await page.waitForFunction(() => document.getElementById('v-hz').textContent !== '--', null, { timeout: 8000 });
    await page.waitForTimeout(1200);
    const hz = Number(await page.textContent('#v-hz')), rpm = Number(await page.textContent('#v-rpm'));
    check(hz > 1000 && hz < 3500 && Math.abs(rpm - hz * 60 / 42) < 2, `${name}: live tiles hz=${hz} rpm=${rpm}`);
    // Regression: canvases must not grow on redraw (pixel-ratio bug), header must stay compact, tabs reachable.
    await page.waitForTimeout(4000);
    const sizes = await page.evaluate(() => ['cv-spec', 'cv-wave'].map((id) => { const c = document.getElementById(id); return [c.height, c.clientHeight, c.width]; }));
    check(sizes.every(([bh, ch, bw]) => ch <= 300 && bh <= ch * 3 + 8 && bh <= 4096 && bw <= 4096), `${name}: canvases stay sized ${JSON.stringify(sizes)}`);
    await page.evaluate(() => window.scrollTo(0, 700)); await page.waitForTimeout(200);
    const lay = await page.evaluate(() => { const b = document.getElementById('bar').getBoundingClientRect(), t = document.getElementById('tabs').getBoundingClientRect(); return { barH: b.height, barBottom: b.bottom, tabsTop: t.top, tabsBottom: t.bottom }; });
    check(lay.tabsTop >= lay.barBottom - 1 && lay.tabsBottom < 140, `${name}: tabs sit below the header after scrolling ${JSON.stringify(lay)}`);
    if (w < 600) check(lay.barH <= 56, `${name}: header is one line (${lay.barH}px)`);
    await page.evaluate(() => window.scrollTo(0, 0));
    await page.fill('#tach', '3000');
    await page.waitForTimeout(600);
    check((await page.textContent('#badge')).match(/PASS|FAIL/) !== null, `${name}: tach comparison badge shows ${await page.textContent('#badge')}`);
    await page.screenshot({ path: path.join(outDir, `${name}-live.png`), fullPage: true });

    // Test log: record a point
    await page.click('#tabs button[data-t=log]');
    await page.fill('#r-thr', '35'); await page.fill('#r-note', 'browser test');
    const rowsBefore = await page.locator('#logbody tr').count();
    await page.click('#rec');
    await page.waitForFunction((n) => document.querySelectorAll('#logbody tr').length > n, rowsBefore, { timeout: 15000 });
    check(true, `${name}: record added a log row (${rowsBefore} -> ${await page.locator('#logbody tr').count()})`);
    await page.fill('#r-thr', '150'); await page.click('#rec');
    check(await page.locator('#r-thr.invalid').count() === 1, `${name}: invalid throttle is flagged`);
    await page.waitForTimeout(500);
    await page.screenshot({ path: path.join(outDir, `${name}-log.png`), fullPage: true });
    const [dl] = await Promise.all([page.waitForEvent('download'), page.click('#dl')]);
    const csv = fs.readFileSync(await dl.path(), 'utf8');
    check(csv.startsWith('id,uptime_s,throttle_pct') && csv.trim().split('\n').length === rowsBefore + 2, `${name}: CSV download has header + ${rowsBefore + 1} rows`);
    await page.click('#clear'); await page.waitForSelector('#modal.on'); await page.click('#m-no');
    check(await page.locator('#logbody tr').count() > 0, `${name}: clear can be cancelled in the in-page dialog`);

    // Calibrate
    await page.click('#tabs button[data-t=cal]');
    await page.fill('#s-r3k', '2'); await page.waitForTimeout(100);
    check((await page.textContent('#d-fc')).includes('Hz'), `${name}: derived fc preview ${await page.textContent('#d-fc')}`);
    await page.fill('#s-r3k', '1');
    await page.click('#cal-save'); await page.waitForTimeout(700);
    check((await page.textContent('#toast')).includes('saved'), `${name}: calibrate save acked`);
    await page.click('#zero'); await page.waitForSelector('#modal.on'); await page.click('#m-yes'); await page.waitForTimeout(600);
    await page.screenshot({ path: path.join(outDir, `${name}-cal.png`), fullPage: true });

    // Settings
    await page.click('#tabs button[data-t=set]');
    await page.fill('#t-fmax', '100'); await page.click('#set-save');
    check(await page.locator('#t-fmax.invalid').count() === 1 || (await page.textContent('#set-err')).length > 0, `${name}: bad band rejected`);
    await page.fill('#t-fmax', '7000'); await page.click('#set-save'); await page.waitForTimeout(700);
    await page.screenshot({ path: path.join(outDir, `${name}-settings.png`), fullPage: true });

    // Help
    await page.click('#tabs button[data-t=help]');
    await page.screenshot({ path: path.join(outDir, `${name}-help.png`), fullPage: true });

    // Back to live, hold
    await page.click('#tabs button[data-t=live]');
    await page.click('#hold'); await page.waitForTimeout(700);
    check((await page.textContent('#hold')) === 'Resume', `${name}: hold toggles`);
    await page.click('#hold'); await page.waitForTimeout(600);

    // Horizontal overflow check (phone usability)
    const overflow = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
    check(overflow <= 1, `${name}: no horizontal page overflow (${overflow}px)`);
    check(errors.length === 0, `${name}: no console/page errors${errors.length ? ' -> ' + errors.join(' | ') : ''}`);
    await ctx.close();
  }
  await browser.close();
  console.log(failures ? `\n${failures} check(s) FAILED` : '\nALL BROWSER CHECKS PASSED');
  process.exit(failures ? 1 : 0);
})().catch((e) => { console.error(e); process.exit(2); });
