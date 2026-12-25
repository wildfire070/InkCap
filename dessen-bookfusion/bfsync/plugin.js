// BookFusion in the browser: the library, downloads, linking books that are on
// the card already, and the app's settings. The reader does the fetching. What
// is written is what bfsync.c and library.h read: token.json, settings.json,
// book-<id>.txt and the id in a book's sidecar. Ported from KatiePoint's
// BookFusionPage.html.
CrossPoint.registerPlugin(async (root, api) => {
  const API = 'https://www.bookfusion.com';
  const PER_PAGE = 10;
  const LARGE = 10 * 1024 * 1024;
  const LISTS = [['', 'All books'], ['list:currently_reading', 'Currently reading'], ['list:favorites', 'Favorites'],
    ['list:planned_to_read', 'Plan to read'], ['list:completed', 'Completed']];
  const FOLDERS = ['The top of the card', 'One for each author', 'BookFusion', 'BookFusion, one for each author'];
  const DEFAULTS = { highlights: 1, time: 1, folder: 2, author: 0, triggers: 0 };

  // ---- small things ----
  const el = (tag, props, ...children) => {
    const e = Object.assign(document.createElement(tag), props || {});
    e.append(...children);
    return e;
  };
  const button = (text, onclick, disabled) => el('button', { type: 'button', textContent: text, onclick, disabled: !!disabled, className: 'btn' });
  const status = el('p', { role: 'status' });
  const say = (text, bad) => {
    status.textContent = text || '';
    status.style.color = bad ? '#c0392b' : '';
  };
  const size = (n) => (n >= 1048576 ? (n / 1048576).toFixed(1) + ' MB' : Math.max(1, Math.round(n / 1024)) + ' KB');
  const base = (path) => path.slice(path.lastIndexOf('/') + 1);
  const json = (text) => { try { return JSON.parse(text); } catch (e) { return null; } };

  // The reader does one thing at a time: a page waits for a download.
  let line = Promise.resolve();
  const inTurn = (fn) => {
    const turn = line.then(fn);
    line = turn.catch(() => {});
    return turn;
  };

  // ---- the card ----
  const toBase64 = (text) => btoa(String.fromCharCode(...new TextEncoder().encode(text)));
  const save = (path, text) => api.writeFile(path, toBase64(text));
  const own = async (file) => {
    const r = await fetch(api.pluginFile(file));
    if (r.status === 404) return null;
    if (!r.ok) throw new Error('could not read ' + file);
    return r.text();
  };
  const read = async (path) => {
    const r = await fetch('/download?path=' + encodeURIComponent(path));
    return r.ok ? r.text() : null;
  };
  const list = async (path) => {
    const r = await fetch('/api/files?path=' + encodeURIComponent(path));
    const files = r.ok ? await r.json() : [];
    return Array.isArray(files) ? files : [];
  };
  const join = (folder, name) => (folder === '/' ? '/' : folder + '/') + name;
  const sidecar = (book) => book + '.meta.json';
  // null: there is none. One that does not read is not to be written over.
  const readSidecar = async (book) => {
    const folder = book.slice(0, book.lastIndexOf('/')) || '/';
    if (!(await list(folder)).some((f) => f.name === base(sidecar(book)))) return null;
    const side = json(await read(sidecar(book)) || '');
    if (!side || typeof side !== 'object' || Array.isArray(side)) throw new Error('could not read ' + sidecar(book));
    return side;
  };
  const writeId = async (book, id) => {
    const side = await readSidecar(book);
    await save(sidecar(book), JSON.stringify(Object.assign(side || { source: 'bookfusion' }, { bookfusion_id: String(id) })));
  };

  // ---- BookFusion ----
  let token = '';
  async function call(path, body) {
    const headers = { Accept: 'application/json; api_version=10', 'Content-Type': 'application/json' };
    if (token) headers.Authorization = 'Bearer ' + token;
    return inTurn(() => api.relay('POST', API + path, headers, JSON.stringify(body)));
  }
  async function ask(path, body) {
    const r = await call(path, body);
    if (r.status === 401) {
      token = '';
      throw new Error('BookFusion signed this reader out. Reload the page to sign in again.');
    }
    const data = json(r.body);
    if (r.status !== 200 && r.status !== 201) throw new Error('BookFusion answered ' + r.status);
    if (data === null) throw new Error('BookFusion sent something unreadable');
    return data;
  }
  const entries = (data) => (Array.isArray(data) ? data : Object.values(data || {}).find(Array.isArray) || []);
  const toBook = (b) => ({
    id: b.id,
    title: b.title || 'Untitled',
    authors: (b.authors || []).map((a) => a && a.name).filter(Boolean),
    format: b.format || '',
    size: b.download_size || 0,
    cover: (b.cover && b.cover.url) || '',
  });
  const isEpub = (b) => !b.format || b.format.toLowerCase().startsWith('epub');
  // An answer over 64 KB does not come through: fewer are asked for then, as the
  // same books in smaller pages.
  async function search(page, filter) {
    for (const per of [PER_PAGE, 5, 2, 1]) {
      try {
        const books = [];
        for (let p = (page - 1) * (PER_PAGE / per) + 1; p <= page * (PER_PAGE / per); p++) {
          const got = entries(await ask('/api/user/books/search', { page: p, per_page: per, sort: 'added_at-desc', ...filter }));
          books.push(...got.map(toBook));
          if (got.length < per) break;
        }
        return books;
      } catch (e) {
        if (e.status !== 502 || per === 1) throw e;
      }
    }
  }

  // ---- where a book goes: bookPath() in library.h ----
  const cutName = (text, most) => {
    let out = '', bytes = 0;
    for (const c of text.replace(/^[ .]+/, '')) {
      if (c === '\x7f') continue;
      bytes += new TextEncoder().encode(c).length;
      if (bytes > most) break;
      out += c < ' ' ? ' ' : '/\\:*?"<>|'.includes(c) ? '_' : c;
    }
    return out.replace(/[ .]+$/, '');
  };
  function bookPath(book, withId) {
    const by = cutName(book.authors[0] || '', 55);
    let path = settings.folder >= 2 ? '/BookFusion/' : '/';
    if (settings.folder % 2 && by) path += by + '/';
    path += cutName(book.title, 95) || 'book';
    if (settings.author && by) path += ' - ' + by;
    return path + (withId ? ' (' + book.id + ')' : '') + '.epub';
  }

  // Which books are here: the reader's own notes, checked when it matters.
  let notes = new Set(), settings = { ...DEFAULTS };
  const loadNotes = async () => {
    notes = new Set((await list(api.dir)).map((f) => /^book-(\d+)\.txt$/.exec(f.name)).filter(Boolean).map((m) => Number(m[1])));
  };
  async function exists(path) {
    const folder = path.slice(0, path.lastIndexOf('/')) || '/';
    return (await list(folder)).some((f) => !f.isDirectory && f.name === base(path));
  }
  const idOf = async (path) => Number(((await readSidecar(path).catch(() => null)) || {}).bookfusion_id) || 0;
  async function whereIs(book) {
    const path = notes.has(book.id) ? await own('book-' + book.id + '.txt') : null;
    return path && path.startsWith('/') && (await exists(path)) && (await idOf(path)) === book.id ? path : null;
  }
  async function remember(book, path) {
    await writeId(path, book.id);
    await save(api.dir + '/book-' + book.id + '.txt', path);
    notes.add(book.id);
  }

  // ---- what the buttons do ----
  async function download(book, note) {
    if (book.size > LARGE && !confirm(book.title + ' is ' + size(book.size) +
        '. Large, image-heavy books can be slow on the reader. Download anyway?')) return;
    note('Waiting...');
    const path = await inTurn(async () => {
      note('Downloading...');
      let to = await whereIs(book);
      if (!to) {
        to = bookPath(book, false);
        // Another book of that title stays what it is.
        if ((await exists(to)) && (await idOf(to)) !== book.id) to = bookPath(book, true);
      }
      const headers = { Accept: 'application/json; api_version=10', 'Content-Type': 'application/json', Authorization: 'Bearer ' + token };
      const r = await api.relay('POST', API + '/api/user/books/' + book.id + '/download', headers, '{}');
      const link = r.status === 200 && json(r.body);
      if (!link || !link.url) throw new Error(r.status === 403 || r.status === 404 ? 'BookFusion does not offer this book for download' : 'BookFusion answered ' + r.status);
      await api.fetchToSd(link.url, to);
      await remember(book, to);
      return to;
    });
    note('Saved to ' + path);
  }

  async function localBooks(note) {
    const found = [], folders = ['/'];
    while (folders.length) {
      const folder = folders.shift();
      note('Looking through the card: ' + folder);
      const files = await inTurn(() => list(folder));
      const names = new Set(files.map((f) => f.name));
      for (const f of files) {
        if (f.isDirectory) folders.push(join(folder, f.name));
        else if (/\.epub$/i.test(f.name)) found.push({ path: join(folder, f.name), side: names.has(f.name + '.meta.json') });
      }
    }
    note('');
    return found;
  }
  const words = (text) => text.toLowerCase().normalize('NFKD').replace(/[\u0300-\u036f]/g, '').split(/[^\p{L}\p{N}]+/u).filter((w) => w.length > 1);
  let local = null;
  async function pickFile(book, row, note) {
    local = local || (await localBooks(note));
    const wanted = words(book.title + ' ' + book.authors.join(' '));
    const score = (path) => { const has = new Set(words(base(path))); return wanted.filter((w) => has.has(w)).length; };
    const ranked = local.map((f) => ({ ...f, score: score(f.path) })).sort((a, b) => b.score - a.score || a.path.localeCompare(b.path));
    const filter = el('input', { type: 'search', placeholder: 'Filter files', style: 'width:100%;box-sizing:border-box' });
    const box = el('div', { style: 'max-height:260px;overflow-y:auto' });
    const picker = el('div', { style: 'padding:8px 0' }, el('p', { textContent: 'Which file is this book? It then syncs with BookFusion.' }), filter, box);
    const draw = () => {
      const shown = ranked.filter((f) => f.path.toLowerCase().includes(filter.value.trim().toLowerCase())).slice(0, 50);
      box.replaceChildren(...shown.map((f) => el('div', { style: 'display:flex;gap:10px;align-items:center;padding:4px 0' },
        el('span', { textContent: f.path, style: 'flex:1;overflow-wrap:anywhere' }),
        button('Link', () => act(row, book, async (say2) => {
          const other = f.side ? await inTurn(() => idOf(f.path)) : 0;
          if (other && other !== book.id && !confirm(base(f.path) + ' is linked to another BookFusion book. Link it to "' + book.title + '" instead?')) return;
          await inTurn(() => remember(book, f.path));
          f.side = true;
          say2('Linked to ' + f.path);
        })))));
      if (!shown.length) box.textContent = 'No EPUB files.';
    };
    filter.oninput = draw;
    draw();
    row.append(picker);
  }

  // ---- the page ----
  const booksBox = el('div');
  const notesOf = new Map();  // what came of each book's last button, for when its row is drawn again
  const busy = new Set();
  let books = [], page = 1, filter = {}, load = 0;

  async function act(row, book, fn) {
    if (busy.has(book.id)) return;
    busy.add(book.id);
    const note = (text) => {
      notesOf.set(book.id, text);
      const at = booksBox.querySelector('[data-note="' + book.id + '"]');
      if (at) at.textContent = text;
    };
    drawBooks();
    try {
      await fn(note);
    } catch (e) {
      note('Failed: ' + e.message);
    } finally {
      busy.delete(book.id);
      drawBooks();
    }
  }
  function drawBooks() {
    booksBox.replaceChildren(...books.map((book) => {
      const here = notes.has(book.id), off = busy.has(book.id);
      const row = el('div', { style: 'border-bottom:1px solid var(--border-color,#ddd);padding:10px 0' });
      const cover = book.cover
        ? el('img', { src: book.cover, alt: '', loading: 'lazy', referrerPolicy: 'no-referrer', style: 'width:48px;height:72px;object-fit:cover' })
        : el('div', { style: 'width:48px;height:72px;background:var(--border-color,#ddd)' });
      const facts = [book.authors.join(', '), book.format || 'EPUB', book.size ? size(book.size) : '', here ? 'On this reader' : ''].filter(Boolean);
      const actions = el('div', { style: 'display:flex;flex-direction:column;gap:6px' });
      if (!isEpub(book)) {
        actions.append(button('Not an EPUB', null, true));
      } else {
        actions.append(button(here ? 'Download again' : 'Download', () => act(row, book, (note) => download(book, note)), off));
        if (here) {
          actions.append(button('Unlink', () => act(row, book, async (note) => {
            const path = await inTurn(() => whereIs(book));
            if (!confirm('Stop syncing "' + book.title + '" with BookFusion? The file stays on the reader.')) return;
            await inTurn(async () => {
              if (path) await writeId(path, '');
              const r = await fetch('/delete', { method: 'POST', body: new URLSearchParams({ path: api.dir + '/book-' + book.id + '.txt' }) });
              if (!r.ok) throw new Error('could not remove the link');
              notes.delete(book.id);
            });
            note('Unlinked.');
          }), off));
        } else {
          actions.append(button('Link a file...', () => pickFile(book, row, (t) => say(t)).catch((e) => say(e.message, true)), off));
        }
      }
      const note = el('div', { textContent: notesOf.get(book.id) || '' });
      note.dataset.note = book.id;
      row.append(el('div', { style: 'display:flex;gap:14px;align-items:center' }, cover,
        el('div', { style: 'flex:1;min-width:0;overflow-wrap:anywhere' }, el('b', { textContent: book.title }), el('div', { textContent: facts.join(' · ') }), note), actions));
      return row;
    }));
    if (!books.length) booksBox.append(el('p', { textContent: 'No books found.' }));
  }

  const previous = button('Previous', () => go(page - 1)), next = button('Next', () => go(page + 1)), pageText = el('span');
  async function go(to) {
    const mine = ++load;
    previous.disabled = next.disabled = true;
    say('Loading...');
    try {
      const got = await search(to, filter);
      if (mine !== load) return;
      page = to;
      books = got;
      say('');
      drawBooks();
      next.disabled = got.length < PER_PAGE;
    } catch (e) {
      if (mine !== load) return;
      say('Could not load the books: ' + e.message, true);
      next.disabled = books.length < PER_PAGE;
    }
    previous.disabled = page <= 1;
    pageText.textContent = 'Page ' + page;
  }

  function settingsPanel() {
    const note = el('span');
    const store = async (key, value, undo) => {
      const was = settings[key];
      settings[key] = value;
      try {
        // As they are now: the reader may have changed the others.
        const now = { ...DEFAULTS, ...json(await inTurn(() => own('settings.json')) || ''), [key]: value };
        await inTurn(() => save(api.dir + '/settings.json', JSON.stringify(now)));
        settings = now;
        note.textContent = 'Saved.';
      } catch (e) {
        settings[key] = was;
        undo();
        note.textContent = 'Could not save: ' + e.message;
      }
    };
    const check = (key, text) => {
      const box = el('input', { type: 'checkbox', checked: !!settings[key] });
      box.onchange = () => store(key, box.checked ? 1 : 0, () => { box.checked = !box.checked; });
      return el('p', null, el('label', null, box, ' ' + text));
    };
    const pick = (key, text, options) => {
      const select = el('select', null, ...options.map((o, i) => el('option', { value: i, textContent: o })));
      select.value = settings[key];
      select.onchange = () => store(key, Number(select.value), () => { select.value = settings[key]; });
      return el('p', null, el('label', null, text + ' ', select));
    };
    return el('details', null, el('summary', { textContent: 'Settings' }), check('highlights', 'Sync highlights'), check('time', 'Send reading time'),
      pick('folder', 'Download folder', FOLDERS), pick('author', 'File name', ['Title', 'Title - Author']),
      el('p', null, button('Unlink this reader', async () => {
        if (!confirm('Sign this reader out of BookFusion? Your books and places stay on it.')) return;
        try {
          // An empty one: the app would otherwise take the BookFusion plugin's sign-in.
          await inTurn(() => save(api.dir + '/token.json', '{"token":""}'));
          token = '';
          showSignIn();
        } catch (e) {
          note.textContent = 'Could not save: ' + e.message;
        }
      })), note);
  }

  async function showLibrary() {
    const source = el('select', { ariaLabel: 'Show' }, ...LISTS.map(([value, text]) => el('option', { value, textContent: text })));
    const query = el('input', { type: 'search', placeholder: 'Search your library', maxLength: 79, style: 'flex:1;min-width:150px' });
    const form = el('form', { style: 'display:flex;gap:10px;flex-wrap:wrap' }, source, query, el('button', { textContent: 'Search', className: 'btn' }));
    source.onchange = () => {
      const [kind, value] = source.value.split(':');
      query.value = '';
      filter = kind === 'list' ? { list: value } : kind === 'shelf' ? { bookshelf_id: Number(value) } : {};
      go(1);
    };
    form.onsubmit = (e) => {
      e.preventDefault();
      source.value = '';
      filter = query.value.trim() ? { query: query.value.trim() } : {};
      go(1);
    };
    body.replaceChildren(settingsPanel(), form, status, booksBox,
      el('div', { style: 'display:flex;justify-content:space-between;align-items:center;margin-top:12px' }, previous, pageText, next));
    await inTurn(loadNotes);
    await go(1);
    try {
      const shelves = entries(await ask('/api/user/bookshelves/search', { page: 1, per_page: 50 }));
      if (shelves.length) {
        source.append(el('optgroup', { label: 'Shelves' }, ...shelves.map((s) => el('option', { value: 'shelf:' + s.id, textContent: s.name }))));
      }
    } catch (e) {
      // The lists work without them.
    }
  }

  function showSignIn() {
    body.replaceChildren(el('p', { textContent: 'This reader is not signed in to BookFusion.' }), button('Sign in', signIn), status);
    say('');
  }
  async function signIn() {
    try {
      say('Asking BookFusion for a code...');
      const r = json((await call('/api/user/auth/device', { client_id: 'koreader' })).body);
      if (!r || !r.device_code || !r.user_code) throw new Error('BookFusion gave no code');
      body.replaceChildren(el('p', null, 'Open ', el('a', { href: 'https://bookfusion.com/device', target: '_blank', rel: 'noopener', textContent: 'bookfusion.com/device' }),
        ' and enter this code:'), el('p', null, el('b', { textContent: r.user_code, style: 'font-size:1.6em' })), status);
      say('Waiting for you to approve it...');
      let wait = Math.max(5, r.interval || 5);
      const until = Date.now() + (r.expires_in || 600) * 1000;
      while (Date.now() < until) {
        await new Promise((done) => setTimeout(done, wait * 1000));
        if (!root.isConnected) return;
        const answer = json((await call('/api/user/auth/token', { grant_type: 'urn:ietf:params:oauth:grant-type:device_code', client_id: 'koreader',
          device_code: r.device_code })).body) || {};
        if (answer.access_token) {
          await inTurn(() => save(api.dir + '/token.json', JSON.stringify({ token: answer.access_token })));
          token = answer.access_token;
          await showLibrary();
          return;
        }
        if (answer.error === 'slow_down') wait += 5;
        else if (answer.error && answer.error !== 'authorization_pending') break;
      }
      throw new Error('the code was not approved in time');
    } catch (e) {
      showSignIn();
      say('Could not sign in: ' + e.message, true);
    }
  }

  const body = el('div');
  root.replaceChildren(el('h2', { textContent: 'BookFusion' }), body);
  try {
    const info = await (await fetch('/api/status')).json();
    if (info.mode === 'AP') {
      body.textContent = 'The reader is its own hotspot now, so it cannot reach BookFusion. Join it to a Wi-Fi network with internet to see your library.';
      return;
    }
  } catch (e) {
    // It will show in what follows.
  }
  settings = { ...DEFAULTS, ...json(await own('settings.json') || '') };
  token = (json(await own('token.json') || '') || {}).token || '';
  if (token) await showLibrary();
  else showSignIn();
});
