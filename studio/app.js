'use strict';
const $ = s => document.querySelector(s), $$ = s => [...document.querySelectorAll(s)];
const hash = new URLSearchParams(location.hash.slice(1));
const token = hash.get('token') || sessionStorage.token || '';
try { sessionStorage.token = token; } catch (e) {}

const store = {
  get(k, d) { try { const v = localStorage.getItem('lites.' + k); return v === null ? d : JSON.parse(v); } catch (e) { return d; } },
  set(k, v) { try { localStorage.setItem('lites.' + k, JSON.stringify(v)); } catch (e) {} },
};
const settings = Object.assign({ theme: 'dark', fontSize: 14, autocorrect: true, autosave: true, minimap: true, wrap: false }, store.get('settings', {}));

async function api(name, params = {}, body) {
  const r = await fetch('/api/' + name + '?' + new URLSearchParams({ token, ...params }), { method: 'POST', body });
  if (!r.ok) throw new Error('Lites Studio is not running any more. Start it again.');
  const data = await r.json();
  if (data.fail) throw new Error(data.fail);
  return data;
}

let monaco, editor, libs = [], folder = '', current = null, run = null, paused = null;
const tabs = new Map();                    // path -> {model, saved, view, breaks:Set, decorations, problems}
const base = p => p.split(/[\\/]/).pop();
const joinPath = (d, n) => d.replace(/[\\/]$/, '') + (d.includes('\\') ? '\\' : '/') + n;
const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text !== undefined) e.textContent = text; return e; };
const status = t => { $('#status').textContent = t; };

function print(text, cls) {
  if (!text) return;
  const out = $('#output'), atEnd = out.scrollHeight - out.scrollTop - out.clientHeight < 40;
  out.append(el('span', cls || '', text));
  while (out.childNodes.length > 2000) out.firstChild.remove();
  if (atEnd) out.scrollTop = out.scrollHeight;
}
function showPanel(name) {
  $$('#panel nav [data-panel]').forEach(b => b.classList.toggle('on', b.dataset.panel === name));
  ['output', 'problems', 'debugger'].forEach(n => { $('#panel-' + n).hidden = n !== name; });
}
function showView(name) {
  $$('#side nav button').forEach(b => b.classList.toggle('on', b.dataset.view === name));
  ['files', 'outline', 'search', 'libs', 'help'].forEach(n => { $('#view-' + n).hidden = n !== name; });
  if (name === 'outline') drawOutline();
  if (name === 'libs' || name === 'help') loadLibs().then(() => { drawLibs(); drawHelp(); });
}

// ---------- dialogs ----------
function ask(title, build) {
  return new Promise(resolve => {
    const d = $('#modal'), body = $('#modalBody');
    $('#modalTitle').textContent = title; body.textContent = '';
    const value = build(body);
    d.returnValue = '';
    d.onclose = () => resolve(d.returnValue === 'ok' ? value() : null);
    d.showModal();
  });
}
const askText = (title, initial = '') => ask(title, body => { const i = el('input'); i.value = initial; body.append(i); setTimeout(() => i.select()); return () => i.value.trim() || null; });
const confirmBox = (title, text) => ask(title, body => { body.append(el('p', '', text)); return () => true; });
const pickFolder = () => ask('Open folder', body => {
  const input = el('input'), list = el('div', 'list'); body.append(input, list);
  const show = async dir => {
    try {
      const r = await api('list', { dir }); input.value = r.dir; list.textContent = '';
      const up = el('div', 'row', '.. (up one folder)'); up.onclick = () => show(r.parent); list.append(up);
      for (const e of r.entries) if (e.dir) { const row = el('div', 'row folder', e.name); row.onclick = () => show(e.path); list.append(row); }
    } catch (e) { status(e.message); }
  };
  input.onchange = () => show(input.value);
  show(folder);
  return () => input.value;
});

// ---------- files ----------
async function drawFolder(container, dir) {
  let r;
  try { r = await api('list', { dir }); } catch (e) { status(e.message); return; }
  container.textContent = '';
  for (const e of r.entries) {
    const row = el('div', 'row ' + (e.dir ? 'folder' : 'file'), e.name); row.dataset.path = e.path; row.title = e.path;
    container.append(row);
    if (e.dir) {
      const kids = el('div', 'kids'); kids.hidden = true; container.append(kids);
      row.onclick = () => { kids.hidden = !kids.hidden; row.classList.toggle('open', !kids.hidden); if (!kids.hidden) drawFolder(kids, e.path); };
    } else row.onclick = () => open(e.path);
    if (e.path === current) row.classList.add('on');
  }
  if (!r.entries.length) container.append(el('div', 'row dim', '(empty)'));
}
async function setFolder(dir) {
  const r = await api('list', { dir });
  folder = r.dir; $('#folderName').textContent = base(folder) || folder; $('#folderName').title = folder;
  store.set('folder', folder);
  await drawFolder($('#tree'), folder);
}
async function open(path, line) {
  if (!/\.(li|txt|md|pkg|json|csv|log|ini|cfg)$/i.test(path)) { status('Lites Studio only opens text files.'); return; }
  if (!tabs.has(path)) {
    let r;
    try { r = await api('read', { path }); } catch (e) { status(e.message); return; }
    if (!tabs.has(path)) {
      const model = monaco.editor.createModel(r.text.replace(/^\uFEFF/, ''), path.endsWith('.li') ? 'lites' : 'plaintext');
      const tab = { path, model, saved: model.getValue(), view: null, breaks: new Map(), problems: [] };
      model.onDidChangeContent(() => changed(tab));
      tabs.set(path, tab);
    }
  }
  activate(path);
  if (line) { editor.setPosition({ lineNumber: line, column: 1 }); editor.revealLineInCenter(line); }
  editor.focus();
}
function activate(path) {
  if (current && tabs.has(current)) tabs.get(current).view = editor.saveViewState();
  current = path;
  const tab = tabs.get(path);
  $('#editor').hidden = !tab; $('#welcome').hidden = !!tab;
  if (tab) { editor.setModel(tab.model); if (tab.view) editor.restoreViewState(tab.view); drawBreaks(tab); check(tab); }
  drawTabs(); drawProblems(); drawOutline(); mark();
  $$('#tree .row').forEach(r => r.classList.toggle('on', r.dataset.path === path));
}
function drawTabs() {
  const bar = $('#tabs'); bar.textContent = '';
  for (const [path, tab] of tabs) {
    const t = el('div', 'tab' + (path === current ? ' on' : ''), base(path)), x = el('b', '', tab.model.getValue() !== tab.saved ? '•' : '×');
    t.title = path; t.append(x);
    t.onclick = () => activate(path);
    x.onclick = e => { e.stopPropagation(); closeTab(path); };
    bar.append(t);
  }
}
async function closeTab(path) {
  const tab = tabs.get(path); if (!tab) return;
  if (tab.model.getValue() !== tab.saved && !await confirmBox('Close without saving?', base(path) + ' has unsaved changes. OK throws them away.')) return;
  tab.model.dispose(); tabs.delete(path);
  if (current === path) { current = null; activate([...tabs.keys()].pop() || null); } else drawTabs();
}
async function save(tab = tabs.get(current)) {
  if (!tab) return true;
  const text = tab.model.getValue();
  try { await api('save', { path: tab.path }, text); } catch (e) { print(e.message + '\n', 'err'); showPanel('output'); return false; }
  tab.saved = text; drawTabs(); return true;
}
const saveAll = async () => { for (const t of tabs.values()) if (t.model.getValue() !== t.saved && !await save(t)) return false; return true; };

// ---------- checking, errors, fixes ----------
let checkTimer, saveTimer;
function changed(tab) {
  drawTabs();
  clearTimeout(checkTimer); checkTimer = setTimeout(() => { check(tab); drawOutline(); }, 400);
  clearTimeout(saveTimer); if (settings.autosave) saveTimer = setTimeout(() => { if (tabs.has(tab.path)) save(tab); }, 1500);
}
async function loadLibs() { try { libs = await api('libs', { path: current || '' }); } catch (e) { status(e.message); } }
async function check(tab) {
  if (!tab.path.endsWith('.li') || tab.model.isDisposed()) return;
  const version = tab.model.getVersionId();
  let text = tab.model.getValue();
  const found = [];
  for (let i = 0; i < 8; i++) {           // the compiler stops at one error; blank that line and look again
    let r; try { r = await api('check', { path: tab.path }, text); } catch (e) { status(e.message); return; }
    if (!r.error) break;
    const m = r.error.match(/^(.*?):(\d+): (?:error: )?([\s\S]*)$/);
    const p = m ? { file: m[1], line: +m[2], message: m[3] } : { file: base(tab.path), line: 1, message: r.error.replace(/^error: /, '') };
    if (found.some(f => f.line === p.line && f.file === p.file)) break;
    found.push(p);
    const lines = text.split('\n'), bad = (lines[p.line - 1] || '').trim();
    // removing a line that opens or closes a block would only invent new errors
    if (p.file !== base(tab.path) || !bad || /^(when|else|end|repeat|while|for|match|case|default|enum|if|fn\.|loop|game|use|\{|\})|[{}]/.test(bad) || /missing|expected/.test(p.message)) break;
    lines[p.line - 1] = ''; text = lines.join('\n');
    if (i > 0 && /used before/.test(p.message)) break;
  }
  if (tab.model.isDisposed() || tab.model.getVersionId() !== version) return;
  // messages caused only by the blanked lines are not real
  tab.problems = found.filter((p, i) => i === 0 || !/used before|there is no function|does not return/.test(p.message));
  monaco.editor.setModelMarkers(tab.model, 'lites', tab.problems.filter(p => p.file === base(tab.path)).map(p => {
    const line = Math.min(Math.max(p.line, 1), tab.model.getLineCount());
    return { severity: monaco.MarkerSeverity.Error, message: p.message, startLineNumber: line, endLineNumber: line, startColumn: tab.model.getLineFirstNonWhitespaceColumn(line) || 1, endColumn: tab.model.getLineMaxColumn(line) };
  }));
  if (tab.path === current) drawProblems();
}
const fixesFor = (tab, p) => p.file === base(tab.path) ? Lites.fixes(p.message, p.line, tab.model.getValue(), libs) : [];
function toEdit(model, fix) {
  if (fix.insert) {
    if (fix.insert > model.getLineCount()) { const last = model.getLineCount(), c = model.getLineMaxColumn(last); return { range: new monaco.Range(last, c, last, c), text: '\n' + fix.text }; }
    return { range: new monaco.Range(fix.insert, 1, fix.insert, 1), text: fix.text + '\n' };
  }
  return { range: new monaco.Range(fix.line, 1, fix.line, model.getLineMaxColumn(fix.line)), text: fix.text };
}
function applyFix(tab, fix) { activate(tab.path); editor.executeEdits('fix', [toEdit(tab.model, fix)]); editor.pushUndoStop(); editor.focus(); }
function drawProblems() {
  const box = $('#panel-problems'), tab = tabs.get(current); box.textContent = '';
  const list = tab ? tab.problems : [];
  $('#problemCount').textContent = list.length || '';
  if (!list.length) { box.append(el('div', 'problem dim', 'No problems found.')); return; }
  for (const p of list) {
    const row = el('div', 'problem'); row.append(el('i', '', 'Error'), el('span', '', p.file + ':' + p.line + '  ' + p.message));
    row.onclick = () => { if (p.file === base(tab.path)) { editor.setPosition({ lineNumber: p.line, column: 1 }); editor.revealLineInCenter(p.line); editor.focus(); } };
    for (const f of fixesFor(tab, p)) { const b = el('button', '', f.title); b.onclick = e => { e.stopPropagation(); applyFix(tab, f); }; row.append(b); }
    const missing = p.message.match(/cannot find library.*lites install (\w+)/);
    if (missing) { const b = el('button', '', 'Install ' + missing[1]); b.onclick = async e => { e.stopPropagation(); b.textContent = 'Installing…'; try { print((await api('library', { name: missing[1], op: 'install' })).output); await loadLibs(); check(tab); } catch (x) { print(x.message + '\n', 'err'); showPanel('output'); } }; row.append(b); }
    box.append(row);
  }
}
async function fixAll() {
  const tab = tabs.get(current); if (!tab) return;
  let count = 0;
  for (let i = 0; i < 20; i++) {
    await check(tab);
    // only apply fixes that change existing code or add a missing piece; never invent functions or values
    const fix = tab.problems.flatMap(p => fixesFor(tab, p)).find(f => !/^(Create|Give)/.test(f.title));
    if (!fix) break;
    applyFix(tab, fix); count++;
  }
  status(count ? 'Applied ' + count + ' fix(es). ' + tab.problems.length + ' problem(s) left.' : 'Nothing to fix automatically.');
}

// ---------- run and debug ----------
const breakList = () => [...tabs.values()].flatMap(t => [...t.breaks.values()].map(id => { const r = t.model.getDecorationRange(id); return r ? base(t.path) + ':' + r.startLineNumber : ''; })).filter(Boolean).join(';');
function toggleBreak(line) {
  const tab = tabs.get(current); if (!tab) return;
  for (const [key, id] of tab.breaks) {
    const r = tab.model.getDecorationRange(id);
    if (r && r.startLineNumber === line) { tab.model.deltaDecorations([id], []); tab.breaks.delete(key); sendBreaks(); return; }
  }
  const [id] = tab.model.deltaDecorations([], [{ range: new monaco.Range(line, 1, line, 1), options: { glyphMarginClassName: 'bp', stickiness: 1 } }]);
  tab.breaks.set(id, id); sendBreaks();
}
const drawBreaks = () => {};
function sendBreaks() { if (paused) api('input', {}, 'break ' + breakList() + '\n'); }

async function start(mode) {               // 'run', 'debug', 'step'
  if (paused && mode !== 'run') { resume('continue'); return; }
  const tab = tabs.get(current);
  if (!tab || !tab.path.endsWith('.li')) { status('Open a .li file first.'); return; }
  if (!await saveAll()) return;
  const debug = mode !== 'run';
  showPanel('output'); $('#output').textContent = ''; print('Building ' + base(tab.path) + '…\n', 'info');
  let r;
  try { r = await api('run', { path: tab.path, debug: debug ? '1' : '0', stop: mode === 'step' ? '1' : '0', breaks: breakList() }); }
  catch (e) { print(e.message + '\n', 'err'); return; }
  if (r.error) { print(r.error + '\n', 'err'); await check(tab); showPanel(tab.problems.length ? 'problems' : 'output'); return; }
  const p = await api('poll').catch(() => null);
  run = { debug, dir: tab.path.slice(0, tab.path.length - base(tab.path).length), buffer: '' };
  setRunning(true);
  if (p) handle(p);
  pollLoop(run);
}
async function pollLoop(mine) {
  while (run === mine) {
    await new Promise(r => setTimeout(r, 100));
    let p; try { p = await api('poll'); } catch (e) { print(e.message + '\n', 'err'); break; }
    if (run === mine) handle(p);
  }
}
function handle(p) {
  print(p.out);
  run.buffer += p.err;
  let nl;
  while ((nl = run.buffer.indexOf('\n')) >= 0) {
    const line = run.buffer.slice(0, nl).replace(/\r$/, ''); run.buffer = run.buffer.slice(nl + 1);
    if (line.startsWith('\x1e')) { try { pauseAt(JSON.parse(line.slice(1))); } catch (e) { print(line + '\n', 'err'); } }
    else print(line + '\n', 'err');
  }
  if (!p.running) {
    print(run.buffer, 'err');
    print('\nProgram finished' + (p.code ? ' with exit code ' + p.code : '') + '.\n', p.code ? 'err' : 'info');
    run = null; setRunning(false);
  }
}
function setRunning(on) {
  $('[data-cmd=stop]').disabled = !on; $('#stdin').disabled = !on;
  document.querySelector('footer').classList.toggle('debugging', on && run && run.debug);
  if (!on) { paused = null; $('.debugbar').hidden = true; mark(); $('#stack').textContent = ''; $('#vars').textContent = ''; $('#vars').append(el('p', 'dim', 'Not debugging. Click left of a line number to set a breakpoint.')); }
  status(on ? 'Running…' : 'Ready');
}
let markIds = [], markModel = null, frame = 0;
function mark() {
  if (markModel && !markModel.isDisposed()) markModel.deltaDecorations(markIds, []);
  markIds = []; markModel = null;
  const tab = tabs.get(current);
  if (!paused || !tab) return;
  const f = paused.stack[frame];
  if (f.file !== base(tab.path)) return;
  markModel = tab.model;
  markIds = tab.model.deltaDecorations([], [{ range: new monaco.Range(f.line, 1, f.line, 1), options: { isWholeLine: true, className: 'current-line', glyphMarginClassName: 'current-glyph' } }]);
  editor.revealLineInCenterIfOutsideViewport(f.line);
}
function drawFrame() {
  const vars = $('#vars'), stack = $('#stack'); vars.textContent = ''; stack.textContent = '';
  const table = el('table');
  for (const [name, value] of paused.stack[frame].vars) { const tr = el('tr'); tr.append(el('td', '', 'var.' + name), el('td', '', value)); table.append(tr); }
  vars.append(paused.stack[frame].vars.length ? table : el('p', 'dim', 'No variables here yet.'));
  paused.stack.forEach((f, i) => { const row = el('div', 'row' + (i === frame ? ' on' : ''), f.name + '  — ' + f.file + ':' + f.line); row.onclick = () => showFrame(i); stack.append(row); });
}
async function showFrame(i) {
  frame = i;
  const f = paused.stack[i], path = [...tabs.keys()].find(p => base(p) === f.file) || run.dir + f.file;
  if (path !== current) await open(path);
  if (paused) { drawFrame(); mark(); }
}
function pauseAt(state) {
  paused = state; frame = 0; $('.debugbar').hidden = false; showPanel('debugger');
  status('Paused on line ' + state.stack[0].line); showFrame(0);
}
function resume(command) {
  if (!paused) return;
  paused = null; $('.debugbar').hidden = true; mark(); status('Running…'); showPanel('output');
  api('input', {}, command + '\n');
}
async function stop() { await api('stop').catch(() => {}); }
async function buildApp() {
  const tab = tabs.get(current); if (!tab || !await saveAll()) return;
  showPanel('output'); print('Building…\n', 'info');
  try { const r = await api('build', { path: tab.path }); if (r.error) print(r.error + '\n', 'err'); else print('Built ' + r.exe + '\n', 'ok'); drawFolder($('#tree'), folder); }
  catch (e) { print(e.message + '\n', 'err'); }
}

// ---------- side views ----------
function drawOutline() {
  const box = $('#outline'), tab = tabs.get(current); box.textContent = '';
  const fns = tab ? Lites.symbols(tab.model.getValue()).functions : [];
  for (const f of fns) { const row = el('div', 'row', f.name + ' '); row.append(el('small', '', '(' + f.params + ')')); row.onclick = () => { editor.setPosition({ lineNumber: f.line, column: 1 }); editor.revealLineInCenter(f.line); editor.focus(); }; box.append(row); }
  if (!fns.length) box.append(el('div', 'row dim', 'No functions in this file.'));
}
async function search() {
  const query = $('#searchBox').value.toLowerCase(), box = $('#results'); box.textContent = '';
  if (!query) return;
  let files = 0, hits = 0;
  const walk = async (dir, depth) => {
    if (files > 300 || hits > 200 || depth > 6) return;
    const r = await api('list', { dir });
    for (const e of r.entries) {
      if (e.dir) { if (e.name !== 'build') await walk(e.path, depth + 1); continue; }
      if (!/\.(li|txt|md|pkg)$/.test(e.name)) continue;
      files++;
      let text; try { text = tabs.has(e.path) ? tabs.get(e.path).model.getValue() : (await api('read', { path: e.path })).text; } catch (x) { continue; }
      text.split('\n').forEach((l, i) => {
        if (hits > 200 || !l.toLowerCase().includes(query)) return;
        hits++;
        const row = el('div', 'row', e.name + ':' + (i + 1) + ' '); row.append(el('small', '', l.trim())); row.onclick = () => open(e.path, i + 1); box.append(row);
      });
    }
  };
  try { await walk(folder, 0); } catch (e) { status(e.message); }
  if (!hits) box.append(el('div', 'row dim', 'No matches.'));
}
function drawLibs() {
  const box = $('#libList'); box.textContent = '';
  for (const l of libs) {
    const row = el('div', 'row', l.name + ' '); row.append(el('small', '', Lites.symbols(l.source).functions.length + ' functions'));
    row.title = 'Click to add "use ' + l.name + '" to the current file';
    row.onclick = () => { const tab = tabs.get(current); if (tab && !Lites.symbols(tab.model.getValue()).uses.includes(l.name)) applyFix(tab, { insert: 1, text: 'use ' + l.name }); };
    box.append(row);
  }
  if (!libs.length) box.append(el('div', 'row dim', 'No libraries installed.'));
}
let builtinData = [];
function drawHelp() {
  const box = $('#help'), q = $('#helpBox').value.toLowerCase(); box.textContent = '';
  const all = builtinData.map(([n, a, r]) => [n, n + '(' + [...a].map(x => Lites.TYPE[x]).join(', ') + ')' + (r === 'v' ? '' : ' → ' + Lites.TYPE[r])])
    .concat(libs.flatMap(l => Lites.symbols(l.source).functions.map(f => [f.name, l.name + ': ' + f.name + ' (' + f.params + ')'])));
  for (const [name, label] of all.filter(x => x[1].toLowerCase().includes(q)).slice(0, 300)) {
    const row = el('div', 'help', label); row.title = 'Insert'; row.onclick = () => { if (tabs.has(current)) { editor.trigger('help', 'type', { text: name + ' (' }); editor.focus(); } }; box.append(row);
  }
}

function setFullscreen(on) {
  if (on === !!document.fullscreenElement) return;
  const done = on ? document.documentElement.requestFullscreen() : document.exitFullscreen();
  done.catch(() => status('This window does not allow fullscreen.'));
}

// ---------- commands ----------
const commands = {
  async newFile() {
    const name = await askText('New file name', 'main.li'); if (!name) return;
    const path = joinPath(folder, /\.\w+$/.test(name) ? name : name + '.li');
    try { await api('create', { path }, 'show "Hello World"\n'); } catch (e) { status(e.message); return; }
    await drawFolder($('#tree'), folder); open(path);
  },
  async newProject() {
    const name = await askText('New project name', 'MyApp'); if (!name) return;
    try { const r = await api('newproject', { dir: folder, name }); await drawFolder($('#tree'), folder); await setFolder(r.path); open(joinPath(joinPath(r.path, 'src'), 'main.li')); }
    catch (e) { print(e.message + '\n', 'err'); showPanel('output'); }
  },
  async openFolder() { const d = await pickFolder(); if (d) setFolder(d).catch(e => status(e.message)); },
  save: () => save(), saveAll,
  run: () => start('run'), debug: () => start('debug'), stepDebug: () => (paused ? resume('over') : start('step')),
  stop, cont: () => resume('continue'), over: () => resume('over'), into: () => resume('into'), out: () => resume('out'),
  build: buildApp, fixAll,
  format: () => editor.getAction('editor.action.formatDocument').run(),
  refresh: () => drawFolder($('#tree'), folder),
  clear: () => { $('#output').textContent = ''; },
  fullscreen: () => setFullscreen(!document.fullscreenElement),
  palette: () => { editor.focus(); editor.trigger('ui', 'editor.action.quickCommand'); },
  async settings() {
    const r = await ask('Settings', body => {
      const fields = {};
      const add = (key, label, input) => { const l = el('label', '', label); l.append(input); body.append(l); fields[key] = input; };
      const theme = el('select'); for (const t of ['dark', 'light']) theme.append(new Option(t, t)); theme.value = settings.theme; add('theme', 'Theme', theme);
      const size = el('input'); size.type = 'number'; size.min = 10; size.max = 30; size.value = settings.fontSize; size.style.width = '80px'; add('fontSize', 'Font size', size);
      for (const [k, label] of [['autocorrect', 'Fix typing mistakes automatically'], ['autosave', 'Save automatically'], ['minimap', 'Show minimap'], ['wrap', 'Wrap long lines']]) { const c = el('input'); c.type = 'checkbox'; c.checked = settings[k]; add(k, label, c); }
      const full = el('input'); full.type = 'checkbox'; full.checked = !!document.fullscreenElement; add('fullscreen', 'Fullscreen (F11)', full);
      return () => ({ theme: theme.value, fontSize: Math.min(30, Math.max(10, +size.value || 14)), autocorrect: fields.autocorrect.checked, autosave: fields.autosave.checked, minimap: fields.minimap.checked, wrap: fields.wrap.checked, fullscreen: full.checked });
    });
    if (r) { setFullscreen(r.fullscreen); delete r.fullscreen; Object.assign(settings, r); store.set('settings', settings); applySettings(); }
  },
};
function applySettings() {
  document.body.className = settings.theme;
  monaco.editor.setTheme('lites-' + settings.theme);
  editor.updateOptions({ fontSize: settings.fontSize, minimap: { enabled: settings.minimap }, wordWrap: settings.wrap ? 'on' : 'off' });
}

function splitter(handle, target, vertical) {
  handle.onpointerdown = e => {
    handle.setPointerCapture(e.pointerId);
    const start = vertical ? e.clientX : e.clientY, size = vertical ? target.offsetWidth : target.offsetHeight;
    handle.onpointermove = m => { target.style[vertical ? 'width' : 'height'] = Math.max(60, vertical ? size + m.clientX - start : size - m.clientY + start) + 'px'; };
    handle.onpointerup = () => { handle.onpointermove = null; };
  };
}

require.config({ paths: { vs: '/vs' } });
require(['vs/editor/editor.main'], async () => {
  monaco = window.monaco;
  Lites.register(monaco, () => libs);
  editor = monaco.editor.create($('#editor'), { model: null, automaticLayout: true, glyphMargin: true, theme: 'lites-dark', tabSize: 4, fontFamily: '"Cascadia Code", Consolas, monospace', scrollBeyondLastLine: false, formatOnPaste: false, bracketPairColorization: { enabled: false }, fixedOverflowWidgets: true });
  window.studio = { editor, commands, tabs, toggleBreak, open };
  applySettings();

  const K = monaco.KeyCode, M = monaco.KeyMod;
  const actions = [['save', 'Save file', M.CtrlCmd | K.KeyS], ['saveAll', 'Save all'], ['run', 'Run', M.CtrlCmd | K.F5], ['debug', 'Debug / Continue', K.F5], ['stop', 'Stop', M.Shift | K.F5], ['fullscreen', 'Toggle fullscreen'],
    ['stepDebug', 'Step over / start paused', K.F10], ['into', 'Step into', K.F8], ['out', 'Step out', M.Shift | K.F8], ['build', 'Build app', M.CtrlCmd | M.Shift | K.KeyB],
    ['format', 'Format document', M.Shift | M.Alt | K.KeyF], ['palette', 'Show all commands', M.CtrlCmd | M.Shift | K.KeyP],
    ['fixAll', 'Fix all errors that can be fixed'], ['newFile', 'New file', M.CtrlCmd | M.Alt | K.KeyN], ['newProject', 'New project'], ['openFolder', 'Open folder', M.CtrlCmd | K.KeyO], ['settings', 'Settings']];
  for (const [id, label, key] of actions) editor.addAction({ id: 'lites.' + id, label: 'Lites: ' + label, keybindings: key ? [key] : [], run: () => commands[id]() });
  editor.addAction({ id: 'lites.breakpoint', label: 'Lites: Toggle breakpoint', keybindings: [K.F9], run: () => toggleBreak(editor.getPosition().lineNumber) });

  monaco.languages.registerCodeActionProvider('lites', {
    provideCodeActions(model, range, context) {
      const tab = [...tabs.values()].find(t => t.model === model), actions = [];
      for (const marker of context.markers) {
        for (const f of tab ? fixesFor(tab, { file: base(tab.path), line: marker.startLineNumber, message: marker.message }) : [])
          actions.push({ title: f.title, kind: 'quickfix', diagnostics: [marker], edit: { edits: [{ resource: model.uri, versionId: undefined, textEdit: toEdit(model, f) }] } });
      }
      return { actions, dispose() {} };
    },
  });
  editor.onMouseDown(e => { if (e.target.type === monaco.editor.MouseTargetType.GUTTER_GLYPH_MARGIN || e.target.type === monaco.editor.MouseTargetType.GUTTER_LINE_NUMBERS) toggleBreak(e.target.position.lineNumber); });
  editor.onDidChangeCursorPosition(e => { $('#position').textContent = 'Line ' + e.position.lineNumber + ', Column ' + e.position.column; });
  // autocorrect the line just finished
  editor.onDidChangeModelContent(e => {
    if (!settings.autocorrect || e.isUndoing || e.isRedoing || e.changes.length !== 1) return;
    const c = e.changes[0];
    if (!/^(\r?\n[ \t]*| )$/.test(c.text)) return;
    const model = editor.getModel(), n = c.range.startLineNumber;
    if (model.getLanguageId() !== 'lites') return;
    const line = model.getLineContent(n), fixed = Lites.autocorrect(line);
    if (fixed !== line) setTimeout(() => { if (!model.isDisposed() && model.getLineContent(n) === line) { editor.executeEdits('autocorrect', [{ range: new monaco.Range(n, 1, n, line.length + 1), text: fixed }]); status('Corrected: ' + fixed.trim()); } });
  });

  $$('[data-cmd]').forEach(b => { b.onclick = () => commands[b.dataset.cmd](); });
  $$('#side nav button').forEach(b => { b.onclick = () => showView(b.dataset.view); });
  $$('#panel nav [data-panel]').forEach(b => { b.onclick = () => showPanel(b.dataset.panel); });
  $('#searchBox').onkeydown = e => { if (e.key === 'Enter') search(); };
  $('#helpBox').oninput = drawHelp;
  $('#stdin').onkeydown = e => { if (e.key !== 'Enter' || !run || paused) return; const v = e.target.value; e.target.value = ''; print(v + '\n', 'info'); api('input', {}, v + '\n'); };
  $('#libInstall').onclick = async () => {
    $('#libLog').textContent = 'Working…';
    try { $('#libLog').textContent = (await api('library', { name: $('#libName').value.trim(), op: 'install' })).output; await loadLibs(); drawLibs(); tabs.has(current) && check(tabs.get(current)); }
    catch (e) { $('#libLog').textContent = e.message; }
  };
  window.addEventListener('keydown', e => {          // app shortcuts also work outside the editor
    if (editor.hasTextFocus()) return;
    const keyName = e.key.toLowerCase(), mod = e.ctrlKey || e.metaKey;
    let command = null;
    if (mod && e.shiftKey && keyName === 'p') command = 'palette';
    else if (mod && e.shiftKey && keyName === 'b') command = 'build';
    else if (e.shiftKey && e.altKey && keyName === 'f') command = 'format';
    else if (mod && e.altKey && keyName === 'n') command = 'newFile';
    else if (mod && !e.shiftKey && !e.altKey && keyName === 'o') command = 'openFolder';
    else if (mod && !e.shiftKey && !e.altKey && keyName === 's') command = 'save';
    else if (e.key === 'F5') command = mod ? 'run' : e.shiftKey ? 'stop' : 'debug';
    else if (e.key === 'F10' && !mod) command = 'stepDebug';
    else if (e.key === 'F8' && !mod) command = e.shiftKey ? 'out' : 'into';
    if (command) { e.preventDefault(); e.stopPropagation(); commands[command](); }
  });
  window.addEventListener('keydown', e => {          // F11 everywhere, also inside the editor
    if (e.key !== 'F11') return;
    e.preventDefault(); e.stopPropagation(); if (!e.repeat) commands.fullscreen();
  }, true);
  splitter($('#splitSide'), $('#side'), true); splitter($('#splitPanel'), $('#panel'), false);
  window.addEventListener('beforeunload', e => { if ([...tabs.values()].some(t => t.model.getValue() !== t.saved)) e.preventDefault(); });
  window.addEventListener('pagehide', () => { navigator.sendBeacon('/api/bye?token=' + token); });
  setInterval(() => api('hello').catch(() => status('Lites Studio was closed. Start it again.')), 5000);

  try {
    await api('hello');
    builtinData = await api('builtins'); Lites.setBuiltins(builtinData);
    await setFolder(hash.get('folder') || store.get('folder', '.'));
    await loadLibs();
    if (hash.get('file')) await open(hash.get('file')); else activate(null);
    status('Ready');
  } catch (e) { status(e.message); }
});
