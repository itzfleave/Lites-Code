// What the editor knows about the Lites language: colours, completion, fixes, formatting.
'use strict';
const Lites = (() => {
  const KEYWORDS = ['show', 'ask', 'save', 'when', 'else', 'end', 'repeat', 'while', 'for', 'in', 'range', 'return', 'break', 'continue', 'use', 'enum', 'match', 'case', 'default', 'and', 'or', 'not', 'true', 'false', 'game', 'if', 'loop'];
  const TYPE = { n: 'number', b: 'bool', s: 'text', i: 'image', p: 'color', l: 'list', m: 'map', v: 'nothing' };
  const COLORS = ['black', 'white', 'red', 'green', 'blue', 'yellow', 'gray', 'transparent'];
  const SNIPPETS = [
    ['when', 'when ${1:var.x > 0}\n\t$0\nend', 'if block'],
    ['whenelse', 'when ${1:condition}\n\t$2\nelse\n\t$0\nend', 'if / else'],
    ['repeat', 'repeat ${1:10}\n\t$0\nend', 'repeat a number of times'],
    ['while', 'while ${1:condition}\n\t$0\nend', 'while loop'],
    ['for', 'for var.${1:i} in range (${2:0}, ${3:10})\n\t$0\nend', 'counting loop'],
    ['fn', 'fn.${1:name} (var.${2:x})\n\t$0\n\treturn var.${2:x}\nend', 'new function'],
    ['match', 'match var.${1:value}\n\tcase ${2:1}\n\t\t$0\n\tdefault\nend', 'choose by value'],
    ['window', 'window.create ("${1:My App}", 640, 360)\nvar.canvas = canvas.create (640, 360)\nloop.game {\n\tinput.update ();\n\tif (input.key ("escape")) { game.quit (); }\n\tcanvas.clear (var.canvas, color.rgb (24, 26, 38));\n\t$0\n\tcanvas.present (var.canvas);\n\twindow.update ();\n}', 'window with a game loop'],
  ];
  let builtins = [];                                  // [name, argTypes, returnType]
  const setBuiltins = b => { builtins = b; };
  const blankStrings = line => line.replace(/"(\\.|[^"\\])*"?/g, m => '"'.padEnd(m.length - 1, ' ') + '"').replace(/\/\/.*/, '');

  function symbols(text) {
    const functions = [], variables = new Set(), uses = [];
    text.split('\n').forEach((raw, i) => {
      const use = raw.match(/^\s*use\s+("?)([\w./-]+)\1/);
      if (use) uses.push(use[2]);
      const line = blankStrings(raw);
      const f = line.match(/^\s*fn\.(\w+)\s*(\((.*)\))?\s*\{?\s*$/);
      if (f && !/^\s/.test(raw)) {
        let doc = '';
        const above = text.split('\n')[i - 1];
        if (above && /^\s*\/\//.test(above)) doc = above.replace(/^\s*\/\/\s?/, '');
        functions.push({ name: f[1], params: (f[3] || '').trim(), line: i + 1, doc });
      }
      for (const m of line.matchAll(/\bvar\.(?:(?:number|text|bool|list|map)\.)?(\w+)/g)) variables.add(m[1]);
    });
    return { functions, variables: [...variables], uses };
  }

  function distance(a, b) {            // edits between two words, swaps count once
    const d = Array.from({ length: a.length + 1 }, (_, i) => [i, ...Array(b.length).fill(0)]);
    for (let j = 0; j <= b.length; j++) d[0][j] = j;
    for (let i = 1; i <= a.length; i++) for (let j = 1; j <= b.length; j++) {
      d[i][j] = Math.min(d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (a[i - 1] === b[j - 1] ? 0 : 1));
      if (i > 1 && j > 1 && a[i - 1] === b[j - 2] && a[i - 2] === b[j - 1]) d[i][j] = Math.min(d[i][j], d[i - 2][j - 2] + 1);
    }
    return d[a.length][b.length];
  }
  function closest(word, list) {
    let best = null, score = Math.max(2, Math.floor(word.length / 3)) + 1;
    for (const c of list) { if (c === word) continue; const s = distance(word.toLowerCase(), c.toLowerCase()); if (s < score) { score = s; best = c; } }
    return best;
  }

  const TYPOS = { shwo: 'show', sohw: 'show', hsow: 'show', shw: 'show', whne: 'when', wehn: 'when', whn: 'when', esle: 'else', els: 'else', ned: 'end', edn: 'end',
    reapet: 'repeat', repaet: 'repeat', repet: 'repeat', whlie: 'while', wihle: 'while', retrun: 'return', retun: 'return', reutrn: 'return', retrn: 'return',
    brek: 'break', braek: 'break', contniue: 'continue', contine: 'continue', ture: 'true', flase: 'false', fasle: 'false', amtch: 'match', csae: 'case' };
  // A keyword typo at the start of a line, or "vra." / "fn," style slips.
  function autocorrect(line) {
    const m = line.match(/^(\s*)([A-Za-z]+)(?=\s|\(|$)/);
    if (m && TYPOS[m[2]]) return line.slice(0, m[1].length) + TYPOS[m[2]] + line.slice(m[0].length);
    const fixed = line.replace(/\b(vra|avr|var)[,;](?=\w)/g, 'var.').replace(/\b(vra|avr)\./g, 'var.');
    return fixed;
  }

  // Fixes for one compiler message. Each: {title, edits:[{line, text}] or {insert: line, text}}
  function fixes(message, line, source, libs) {
    const lines = source.split('\n'), text = lines[line - 1] || '', out = [];
    const replace = (title, from, to) => { const next = text.replace(from, to); if (next !== text) out.push({ title, line, text: next }); };
    let m;
    if ((m = message.match(/'([\w.]+)' is not known\. Variables need/))) {
      const known = builtins.map(b => b[0]).concat(['true', 'false']), near = closest(m[1], known);
      replace('Write var.' + m[1], new RegExp('(?<![\\w.])' + m[1].replace(/\./g, '\\.') + '(?![\\w.])'), 'var.' + m[1]);
      if (near) replace('Change to ' + near, m[1], near);
    }
    if ((m = message.match(/there is no function fn\.(\w+)/))) {
      const name = m[1], mine = symbols(source).functions.map(f => f.name);
      for (const lib of libs) if (symbols(lib.source).functions.some(f => f.name === name)) out.push({ title: 'Add "use ' + lib.name + '"', insert: 1, text: 'use ' + lib.name });
      const all = mine.concat(...libs.filter(l => symbols(source).uses.includes(l.name)).map(l => symbols(l.source).functions.map(f => f.name)));
      const near = closest(name, all);
      if (near) replace('Change to ' + near, new RegExp('\\b' + name + '\\b'), near);
      out.push({ title: 'Create fn.' + name, insert: lines.length + 1, text: '\nfn.' + name + ' ()\n    return 0\nend' });
    }
    if ((m = message.match(/var\.(\w+) is used before it is given a value/))) {
      const near = closest(m[1], symbols(source).variables);
      if (near) replace('Change to var.' + near, 'var.' + m[1], 'var.' + near);
      out.push({ title: 'Give var.' + m[1] + ' a value first', insert: line, text: text.match(/^\s*/)[0] + 'var.' + m[1] + ' = 0' });
    }
    if ((m = message.match(/([\w.]+) is not available in this version/))) {
      const near = closest(m[1], builtins.map(b => b[0]));
      if (near) replace('Change to ' + near, m[1], near);
    }
    if (/missing its closing quote/.test(message)) out.push({ title: 'Add the closing quote', line, text: text.replace(/(\)?)\s*$/, '"$1') });
    if (/missing .*(closing '\}'|'\}')|missing '\}'/.test(message)) out.push({ title: "Add 'end' at the bottom", insert: lines.length + 1, text: 'end' });
    if (/expected '\)'/.test(message)) out.push({ title: "Add ')'", line, text: text.replace(/\s*$/, ')') });
    if (/every variable must be written as var\.name/.test(message)) replace('Write var.', /\bvar\s+/, 'var.');
    if (/this line does nothing/.test(message)) {
      const word = (text.trim().match(/^\w+/) || [''])[0], near = closest(word, KEYWORDS);
      if (near) replace('Change to ' + near, word, near);
    }
    return out;
  }

  function format(source) {
    let depth = 0;
    const opens = /^(when\b|repeat\b|while\b|for\b|match\b|enum\b|if\b|game$|fn\.\w+\s*(\(.*\))?$)/;
    return source.split('\n').map(raw => {
      const line = raw.trim();
      if (!line) return '';
      const code = blankStrings(line).trim();
      const braces = (code.match(/\{/g) || []).length - (code.match(/\}/g) || []).length;
      const closesNow = code === 'end' || /^\}/.test(code);
      if (closesNow) depth = Math.max(0, depth - 1);
      const middle = /^(else\b|case\b|default$)/.test(code);
      const out = '    '.repeat(Math.max(0, depth - (middle ? 1 : 0))) + line;
      // "fn.x (..)" only opens a block when it is a definition at the top level
      const isFn = /^fn\./.test(code);
      if (braces > 0) depth += braces;
      else if (braces < 0 && !closesNow) depth = Math.max(0, depth + braces);
      else if (braces === 0 && opens.test(code) && !code.includes('{') && (!isFn || !/^\s/.test(raw))) depth++;
      return out;
    }).join('\n');
  }

  function register(monaco, getLibs) {
    monaco.languages.register({ id: 'lites', extensions: ['.li'] });
    monaco.languages.setLanguageConfiguration('lites', {
      comments: { lineComment: '//' },
      brackets: [['(', ')'], ['{', '}']],
      autoClosingPairs: [{ open: '(', close: ')' }, { open: '{', close: '}' }, { open: '"', close: '"', notIn: ['string'] }],
      indentationRules: { increaseIndentPattern: /^\s*(when|else|repeat|while|for|match|enum|if|game|case|default)\b.*$|^fn\.\w+.*$|\{\s*$/, decreaseIndentPattern: /^\s*(end|else|case|default|\})/ },
    });
    monaco.languages.setMonarchTokensProvider('lites', {
      keywords: KEYWORDS,
      tokenizer: { root: [
        [/\/\/.*$/, 'comment'], [/"([^"\\]|\\.)*"?/, 'string'], [/\d+(\.\d+)?/, 'number'],
        [/(var)(\.)(\w+)/, ['keyword', 'delimiter', 'variable']],
        [/(fn)(\.)(\w+)/, ['keyword', 'delimiter', 'function']],
        [/(color)(\.)(black|white|red|green|blue|yellow|gray|transparent)\b/, ['type', 'delimiter', 'constant']],
        [/[a-z]+(\.[a-z_]+)+/, 'type'],
        [/[A-Za-z_]\w*(?=\s*\()/, { cases: { '@keywords': 'keyword', '@default': 'function' } }],
        [/[A-Za-z_]\w*/, { cases: { '@keywords': 'keyword', '@default': 'identifier' } }],
      ] },
    });
    // black, gray and white, with green only for keywords and the active things
    for (const [name, dark] of [['lites-dark', true], ['lites-light', false]]) {
      const c = dark
        ? { bg: '#0e0e0e', bg2: '#161616', bg3: '#262626', line: '#2b2b2b', fg: '#e6e6e6', mid: '#b4b4b4', dim: '#6e6e6e', green: '#3fb950' }
        : { bg: '#ffffff', bg2: '#f4f4f4', bg3: '#e4e4e4', line: '#d6d6d6', fg: '#141414', mid: '#4a4a4a', dim: '#8a8a8a', green: '#1a7f37' };
      const colors = {
        'editor.background': c.bg, 'editor.foreground': c.fg, 'editorCursor.foreground': c.green, focusBorder: c.dim,
        'editorLineNumber.foreground': c.dim, 'editorLineNumber.activeForeground': c.fg,
        'editor.lineHighlightBackground': c.bg2, 'editor.lineHighlightBorder': c.bg2,
        'editor.selectionBackground': c.bg3, 'editor.inactiveSelectionBackground': c.bg3, 'editor.selectionHighlightBackground': c.bg3,
        'editor.wordHighlightBackground': c.bg3, 'editor.wordHighlightStrongBackground': c.bg3,
        'editor.findMatchBackground': c.bg3, 'editor.findMatchBorder': c.green, 'editor.findMatchHighlightBackground': c.bg3,
        'editorBracketMatch.background': c.bg3, 'editorBracketMatch.border': c.dim,
        'editorIndentGuide.background1': c.line, 'editorIndentGuide.activeBackground1': c.dim,
        'editorError.foreground': c.fg, 'editorWarning.foreground': c.mid, 'editorInfo.foreground': c.mid,
        'editorOverviewRuler.errorForeground': c.mid, 'editorLightBulb.foreground': c.fg, 'editorLightBulbAutoFix.foreground': c.fg,
        'editorWidget.background': c.bg2, 'editorWidget.border': c.line, 'editorHoverWidget.background': c.bg2, 'editorHoverWidget.border': c.line,
        'editorSuggestWidget.background': c.bg2, 'editorSuggestWidget.border': c.line, 'editorSuggestWidget.selectedBackground': c.bg3,
        'editorSuggestWidget.selectedForeground': c.fg, 'editorSuggestWidget.highlightForeground': c.green, 'editorSuggestWidget.focusHighlightForeground': c.green,
        'list.hoverBackground': c.bg3, 'list.focusBackground': c.bg3, 'list.focusForeground': c.fg, 'list.activeSelectionBackground': c.bg3, 'list.highlightForeground': c.green,
        'quickInput.background': c.bg2, 'quickInputList.focusBackground': c.bg3, 'quickInputList.focusForeground': c.fg, 'pickerGroup.foreground': c.mid,
        'input.background': c.bg, 'input.border': c.line, 'inputOption.activeBorder': c.green, 'textLink.foreground': c.green,
        'widget.shadow': '#00000000', 'scrollbar.shadow': '#00000000',
      };
      for (const kind of ['method', 'function', 'variable', 'keyword', 'snippet', 'color', 'field', 'constant', 'class', 'module', 'text']) colors['symbolIcon.' + kind + 'Foreground'] = c.mid;
      const rule = (token, color, fontStyle) => ({ token, foreground: color.slice(1), fontStyle });
      monaco.editor.defineTheme(name, {
        base: dark ? 'vs-dark' : 'vs', inherit: true, colors,
        rules: [rule('', c.fg), rule('keyword', c.green), rule('comment', c.dim, 'italic'), rule('string', c.mid), rule('number', c.mid), rule('function', c.fg, 'bold'),
          rule('variable', c.fg), rule('identifier', c.fg), rule('type', c.mid), rule('constant', c.mid), rule('delimiter', c.dim)],
      });
    }

    const libraryFunctions = model => {
      const used = symbols(model.getValue()).uses;
      return getLibs().filter(l => used.includes(l.name)).flatMap(l => symbols(l.source).functions.map(f => ({ ...f, lib: l.name })));
    };
    const signature = (name, args, ret) => name + '(' + [...args].map(a => TYPE[a]).join(', ') + ')' + (ret !== 'v' ? ' → ' + TYPE[ret] : '');
    const K = monaco.languages.CompletionItemKind, asSnippet = monaco.languages.CompletionItemInsertTextRule.InsertAsSnippet;

    monaco.languages.registerCompletionItemProvider('lites', {
      triggerCharacters: ['.'],
      provideCompletionItems(model, position) {
        const before = model.getLineContent(position.lineNumber).slice(0, position.column - 1);
        const typed = before.match(/[A-Za-z_][\w.]*$/), prefix = typed ? typed[0] : '';
        const range = { startLineNumber: position.lineNumber, endLineNumber: position.lineNumber, startColumn: position.column - prefix.length, endColumn: position.column };
        const here = symbols(model.getValue()), items = [], seen = new Set();
        const add = (label, kind, insertText, detail, documentation, snippet) => {
          if (seen.has(label)) return; seen.add(label);
          items.push({ label, kind, insertText, detail, documentation, range, filterText: label, insertTextRules: snippet ? asSnippet : undefined });
        };
        if (prefix.startsWith('var.')) { here.variables.forEach(v => add('var.' + v, K.Variable, 'var.' + v, 'variable')); return { suggestions: items }; }
        for (const f of here.functions.concat(libraryFunctions(model))) {
          const args = f.params ? f.params.split(',').map((p, i) => '${' + (i + 1) + ':' + p.split('=')[0].trim().replace(/^var\.(\w+\.)?/, '') + '}').join(', ') : '';
          const call = (prefix.startsWith('fn.') ? 'fn.' : '') + f.name;
          add(call, K.Function, call + ' (' + args + ')', f.lib ? 'from ' + f.lib : 'your function', f.params + (f.doc ? '\n' + f.doc : ''), true);
        }
        for (const [name, args, ret] of builtins) {
          const holes = [...args].map((a, i) => '${' + (i + 1) + ':' + TYPE[a] + '}').join(', ');
          add(name, K.Method, name + ' (' + holes + ')', signature(name, args, ret), '', true);
        }
        COLORS.forEach(c => add('color.' + c, K.Color, 'color.' + c, 'color'));
        KEYWORDS.forEach(k => add(k, K.Keyword, k, 'keyword'));
        here.variables.forEach(v => add('var.' + v, K.Variable, 'var.' + v, 'variable'));
        SNIPPETS.forEach(([n, body, d]) => { items.push({ label: n + ' …', kind: K.Snippet, insertText: body, detail: d, range, filterText: n, insertTextRules: asSnippet }); });
        return { suggestions: items };
      },
    });
    const callAt = (model, name) => {
      const mine = symbols(model.getValue()).functions.concat(libraryFunctions(model)).find(f => f.name === name.replace(/^fn\./, ''));
      if (mine) return { label: 'fn.' + mine.name + ' (' + mine.params + ')', doc: mine.doc || (mine.lib ? 'from library ' + mine.lib : '') };
      const b = builtins.filter(x => x[0] === name);
      return b.length ? { label: signature(b[0][0], b[0][1], b[0][2]), doc: b.length > 1 ? b.length + ' versions' : '' } : null;
    };
    const wordAt = (model, position) => {
      const line = model.getLineContent(position.lineNumber);
      for (const m of line.matchAll(/[A-Za-z_][\w.]*/g)) if (position.column > m.index && position.column <= m.index + m[0].length + 1) return m[0];
      return null;
    };
    monaco.languages.registerHoverProvider('lites', {
      provideHover(model, position) {
        const w = wordAt(model, position), info = w && callAt(model, w);
        return info ? { contents: [{ value: '```\n' + info.label + '\n```' }, { value: info.doc }] } : null;
      },
    });
    monaco.languages.registerSignatureHelpProvider('lites', {
      signatureHelpTriggerCharacters: ['(', ','],
      provideSignatureHelp(model, position) {
        const before = blankStrings(model.getLineContent(position.lineNumber).slice(0, position.column - 1));
        let depth = 0, commas = 0;
        for (let i = before.length - 1; i >= 0; i--) {
          const c = before[i];
          if (c === ')') depth++;
          else if (c === ',' && !depth) commas++;
          else if (c === '(') {
            if (depth) { depth--; continue; }
            const name = before.slice(0, i).match(/([A-Za-z_][\w.]*)\s*$/), info = name && callAt(model, name[1]);
            if (!info) return null;
            const inner = info.label.slice(info.label.indexOf('(') + 1, info.label.lastIndexOf(')'));
            return { value: { signatures: [{ label: info.label, documentation: info.doc, parameters: inner ? inner.split(', ').map(p => ({ label: p })) : [] }], activeSignature: 0, activeParameter: commas }, dispose() {} };
          }
        }
        return null;
      },
    });
    monaco.languages.registerDocumentSymbolProvider('lites', {
      provideDocumentSymbols: model => symbols(model.getValue()).functions.map(f => {
        const range = { startLineNumber: f.line, startColumn: 1, endLineNumber: f.line, endColumn: 200 };
        return { name: 'fn.' + f.name, detail: f.params, kind: monaco.languages.SymbolKind.Function, range, selectionRange: range, tags: [] };
      }),
    });
    monaco.languages.registerDefinitionProvider('lites', {
      provideDefinition(model, position) {
        const w = wordAt(model, position); if (!w) return null;
        const f = symbols(model.getValue()).functions.find(x => x.name === w.replace(/^fn\./, ''));
        let line = f ? f.line : 0;
        if (!line && w.startsWith('var.')) { const name = w.split('.')[1]; line = model.getLinesContent().findIndex(l => new RegExp('var\\.(\\w+\\.)?' + name + '\\b').test(l)) + 1; }
        return line ? { uri: model.uri, range: { startLineNumber: line, startColumn: 1, endLineNumber: line, endColumn: 1 } } : null;
      },
    });
    // rename a variable or function everywhere in the file (not inside text or comments)
    monaco.languages.registerRenameProvider('lites', {
      provideRenameEdits(model, position, newName) {
        const w = wordAt(model, position);
        const clean = newName.replace(/^(var|fn)\./, '');
        if (!w || !/^[A-Za-z_]\w*$/.test(clean)) return { edits: [], rejectReason: 'Put the cursor on a variable or function and type a simple name.' };
        const isVar = w.startsWith('var.'), name = w.split('.').pop(), edits = [];
        if (!isVar && !symbols(model.getValue()).functions.some(f => f.name === name)) return { edits: [], rejectReason: 'Only your own variables and functions can be renamed.' };
        const re = isVar ? new RegExp('(?<=\\bvar\\.(?:(?:number|text|bool|list|map)\\.)?)' + name + '\\b', 'g') : new RegExp('(?<![\\w.]|(?<!fn)\\.)' + name + '(?=\\s*(\\(|$))', 'g');
        model.getLinesContent().forEach((l, i) => {
          for (const m of blankStrings(l).matchAll(re)) edits.push({ resource: model.uri, versionId: undefined, textEdit: { range: { startLineNumber: i + 1, startColumn: m.index + 1, endLineNumber: i + 1, endColumn: m.index + 1 + name.length }, text: clean } });
        });
        return { edits };
      },
    });
    monaco.languages.registerDocumentFormattingEditProvider('lites', {
      provideDocumentFormattingEdits: model => [{ range: model.getFullModelRange(), text: format(model.getValue()) }],
    });
  }

  return { symbols, fixes, format, autocorrect, register, setBuiltins, TYPE, KEYWORDS };
})();
if (typeof module !== 'undefined') module.exports = Lites;
