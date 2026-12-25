// The browser page (bfsync/plugin.js) in headless Chrome, hosted by CrossPoint's
// own plugin-host.js against a made-up reader and BookFusion.
// Usage: PLAYWRIGHT=<node_modules/playwright> node test_page.mjs <crosspoint checkout> [screenshot]
import fs from 'node:fs';
import http from 'node:http';
import { createRequire } from 'node:module';
const { chromium } = createRequire(import.meta.url)(process.env.PLAYWRIGHT || 'playwright');
const host = fs.readFileSync(process.argv[2] + '/src/network/html/js/plugin-host.js');
const script = fs.readFileSync(new URL('../bfsync/plugin.js', import.meta.url));
const DIR = '/.crosspoint/plugins/bfsync';
const card = new Map(), relayed = [];
let approved = false, big = 64, bad = 0;
const check = (what, ok, detail) => { bad += !ok; console.log(ok ? 'ok  ' : 'FAIL', what, ok ? '' : detail ?? ''); };
const library = Array.from({ length: 12 }, (_, i) => ({ id: 21 + i, title: i ? 'Book ' + i : 'Dune: Part / One', authors: [{ name: 'Frank Herbert' }], format: i === 1 ? 'PDF' : 'EPUB',
  download_size: i === 2 ? 20 << 20 : 1500000, description: 'x'.repeat(900), cover: {} }));
const files = (path) => {
  const at = path === '/' ? '/' : path + '/', seen = new Map();
  for (const name of card.keys()) if (name.startsWith(at)) {
    const rest = name.slice(at.length).split('/');
    if (at !== '/' || !rest[0].startsWith('.')) seen.set(rest[0], rest.length > 1);
  }
  return [...seen].map(([name, isDirectory]) => ({ name, isDirectory }));
};
function bookfusion({ url, body }) {
  const b = JSON.parse(body), path = url.replace('https://www.bookfusion.com', '');
  relayed.push([path, b]);
  if (path === '/api/user/auth/device') return [200, { device_code: 'd', user_code: 'ABCD-1234', interval: 1 }];
  if (path === '/api/user/auth/token') return approved ? [200, { access_token: 'tok' }] : [400, { error: 'authorization_pending' }];
  if (path === '/api/user/bookshelves/search') return [200, [{ id: 5, name: 'Space' }]];
  if (path === '/api/user/books/search') return [200, library.filter((x) => !b.query || x.title.includes(b.query)).slice((b.page - 1) * b.per_page, b.page * b.per_page)];
  return [200, { url: 'https://files.test/book?sig=1' }];
}
const server = http.createServer(async (req, res) => {
  const u = new URL(req.url, 'http://x'), q = u.searchParams, chunks = [];
  for await (const c of req) chunks.push(c);
  const raw = Buffer.concat(chunks).toString('latin1');
  const send = (code, body, headers) => { res.writeHead(code, headers); res.end(typeof body === 'object' && !Buffer.isBuffer(body) ? JSON.stringify(body) : body); };
  if (u.pathname === '/') return send(200, '<!doctype html><meta charset=utf-8><body><div id="plugin-container"></div><script src="/host.js"></script><script>loadPlugins("settings")</script>', { 'Content-Type': 'text/html' });
  if (u.pathname === '/host.js') return send(200, host, { 'Content-Type': 'text/javascript' });
  if (u.pathname === '/api/plugins') return send(200, [{ name: 'bfsync', dir: DIR, title: 'BookFusion', mount: 'settings', hasPluginJs: true }]);
  if (u.pathname === '/plugin') return q.get('file') === 'plugin.js' ? send(200, script, { 'Content-Type': 'text/javascript; charset=utf-8' })
    : card.has(DIR + '/' + q.get('file')) ? send(200, card.get(DIR + '/' + q.get('file'))) : send(404, 'no');
  if (u.pathname === '/api/status') return send(200, { mode: 'STA' });
  if (u.pathname === '/api/files') return send(200, files(q.get('path')));
  if (u.pathname === '/download') return card.has(q.get('path')) ? send(200, card.get(q.get('path'))) : send(404, 'no');
  if (u.pathname === '/delete') return card.delete(new URLSearchParams(raw).get('path')) ? send(200, 'ok') : send(500, 'no');
  if (u.pathname === '/api/plugin-fs') { card.set(q.get('path'), Buffer.from(raw.split('\r\n\r\n')[1].split('\r\n------')[0], 'latin1').toString()); return send(200, { ok: true }); }
  if (u.pathname === '/api/relay') {
    const [code, body] = bookfusion(JSON.parse(raw)), text = JSON.stringify(body);
    return text.length > big * 1024 ? send(502, { error: 'relay failed' }) : send(200, text, { 'X-Relay-Status': code, 'X-Relay-Headers': '[]' });
  }
  if (u.pathname === '/api/fetch') { card.set(JSON.parse(raw).dest, 'PK'); return send(200, { status: 200, bytes: 2, complete: true }); }
  send(404, 'no');
}).listen(0);
const browser = await chromium.launch({ channel: 'chrome' });
const page = await browser.newPage({ viewport: { width: 760, height: 900 } });
page.setDefaultTimeout(9000);
page.on('pageerror', (e) => check('no error on the page', false, e));
const asks = [];
let answer = true;
page.on('dialog', (d) => { asks.push(d.message()); return answer ? d.accept() : d.dismiss(); });
const at = 'http://localhost:' + server.address().port + '/', row = (title) => page.locator('[data-note]').locator('xpath=../../..').filter({ hasText: title }).first();
const own = (name) => JSON.parse(card.get(DIR + '/' + name) || 'null'), DUNE = '/BookFusion/Dune_ Part _ One.epub';
try {
  await page.goto(at);
  await page.getByRole('button', { name: 'Sign in' }).click();
  await page.getByText('ABCD-1234').waitFor();
  approved = true;
  await page.getByText('Book 9').waitFor();
  check('signs in', own('token.json')?.token === 'tok');
  await page.getByRole('button', { name: 'Next' }).click();
  await page.getByText('Book 11').waitFor();
  check('the last page is the last', await page.getByRole('button', { name: 'Next' }).isDisabled());
  await page.getByRole('button', { name: 'Previous' }).click();
  await page.getByText('Dune').waitFor();
  await row('Dune').getByRole('button', { name: 'Download' }).click();
  await page.getByText('Saved to ' + DUNE).waitFor();
  check('downloads, as the app does', card.get(DUNE) === 'PK' && card.get(DIR + '/book-21.txt') === DUNE
    && JSON.parse(card.get(DUNE + '.meta.json')).bookfusion_id === '21', [...card]);
  if (process.argv[3]) await page.screenshot({ path: process.argv[3] });
  answer = false;
  await row('Book 2').getByRole('button', { name: 'Download' }).click();
  check('a large book asks', /20\.0 MB/.test(asks.at(-1)) && !card.has('/BookFusion/Book 2.epub'), asks);
  answer = true;
  check('a PDF is not offered', await row('Book 1').getByRole('button').first().isDisabled());
  card.set('/Mine/book three.epub', 'PK').set('/Mine/book three.epub.meta.json', '{"other":7}').set('/Mine/zzz.epub', 'PK');
  await row('Book 3').getByRole('button', { name: 'Link a file' }).click();
  await page.getByPlaceholder('Filter files').fill('three');
  await row('Book 3').getByRole('button', { name: 'Link', exact: true }).first().click();
  await page.getByText('Linked to /Mine/book three.epub').waitFor();
  const side = JSON.parse(card.get('/Mine/book three.epub.meta.json'));
  check('links, and leaves what others keep', side.other === 7 && side.bookfusion_id === '24', side);
  await row('Book 3').getByRole('button', { name: 'Unlink' }).click();
  await page.getByText('Unlinked.').waitFor();
  check('unlinks', JSON.parse(card.get('/Mine/book three.epub.meta.json')).bookfusion_id === '' && !card.has(DIR + '/book-24.txt') && card.has('/Mine/book three.epub'));
  card.set('/BookFusion/Book 4.epub', 'mine');
  await row('Book 4').getByRole('button', { name: 'Download' }).click();
  await page.getByText('Book 4 (25).epub').waitFor();
  check('another book of that name stays', card.get('/BookFusion/Book 4.epub') === 'mine');
  card.set(DIR + '/settings.json', '{"highlights":1,"time":0,"folder":2,"author":0,"triggers":1}');
  await page.getByText('Settings').click();
  await page.getByLabel('Download folder').selectOption('3');
  await page.getByText('Saved.').waitFor();
  check('a setting is kept, with those of the reader', JSON.stringify(own('settings.json')) === '{"highlights":1,"time":0,"folder":3,"author":0,"triggers":1}', card.get(DIR + '/settings.json'));
  await row('Book 5').getByRole('button', { name: 'Download' }).click();
  await page.getByText('Saved to /BookFusion/Frank Herbert/Book 5.epub').waitFor();
  await page.getByLabel('Show').selectOption('shelf:5');
  await page.waitForTimeout(300);
  check('a shelf', relayed.at(-1)[1].bookshelf_id === 5, relayed.at(-1));
  big = 4;
  await page.getByPlaceholder('Search your library').fill('Book');
  await page.getByRole('button', { name: 'Search' }).click();
  await page.getByText('Book 10').waitFor();
  check('too much at once comes in parts', await page.locator('[data-note]').count() === 10, relayed.slice(-9));
  await page.getByRole('button', { name: 'Unlink this reader' }).click();
  await page.getByRole('button', { name: 'Sign in' }).waitFor();
  check('signs out', own('token.json').token === '');
} catch (e) {
  check('went through', false, e.message);
}
await browser.close();
server.close();
console.log(bad ? 'FAILED ' + bad : 'all passed');
process.exit(bad ? 1 : 0);
