// node fail.mjs DAYTONA93.zip: a step out of memory once is tried again with fewer side by side; one that fails for good stops the build with
// its name, one of the show's does not; and "Try again" starts it anew.
import path from 'node:path';
import assert from 'node:assert';
import { createRequire } from 'node:module';
const { chromium } = createRequire(import.meta.url)('playwright');
const html = path.resolve(import.meta.dirname, '../../build/builder/builder.html');
const browser = await chromium.launch(), page = await browser.newPage();
page.on('pageerror', e => console.log('error:', e.message));
page.on('filechooser', () => {});
await page.addInitScript(() => {
  Object.defineProperty(navigator, 'hardwareConcurrency', { value: 6 });      // four steps side by side
  const Real = window.Worker; let short = false;       // the first step of the build's own to end was out of memory, the show's calls fail, and so does the course select's
  window.Worker = class extends Real {
    postMessage(m, ...more) { if (m.step) this.id = m.step.id; super.postMessage(m, ...more); }
    set onmessage(fn) {
      super.onmessage = e => {
        if (window.mended) return fn(e);
        if (this.id === 'calls') return fn({ data: { error: 'no calls (a test)', log: [] } });
        if (!short) { short = true; return fn({ data: { error: 'RangeError: Out of memory (a test)', log: [] } }); }
        if (this.id === 'world-lists') return fn({ data: { error: 'a test failure', log: ['its last words'] } });
        fn(e);
      };
    }
  };
});
await page.goto('file://' + html);
await page.click('#arcade');
await page.setInputFiles('#rom', process.argv[2]);
await page.waitForFunction(() => document.querySelector('#rom-result').className.includes('good'));
await page.selectOption('#cores', '4');
await page.click('#build');
await page.waitForSelector('#failed:not([hidden])', { timeout: 100000 });
const log = await page.textContent('#log'), said = await page.textContent('#failed-text');
console.log(log + '---\n' + said);
assert.match(log, /not enough memory .* Trying again with 2 at a time/);
assert.match(log, /no calls \(a test\)\. The build goes on without it/);
assert.match(log, /FAILED [\w-]+: a test failure\nits last words/);
assert.match(said, /: a test failure\. If it happens again/);
await page.evaluate(() => { window.mended = true; });
await page.click('#again');
await page.click('#build');
await page.waitForFunction(() => /[1-9] of \d+ steps/.test(document.querySelector('#percent').textContent), null, { timeout: 90000 });
console.log('started anew:', await page.textContent('#percent'));
await browser.close();
