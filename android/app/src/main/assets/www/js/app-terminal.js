/* =====================================================================
   Aether Linux for Android - app-terminal.js
   Simulated Aurora shell: help / ls / pwd / cat / echo / date / whoami /
   uname / neofetch / clear / aether / pkgs / install / open / mode.
   ===================================================================== */
(function (root) {
  'use strict';

  var AT = root.AT = root.AT || {};
  AT.apps = AT.apps || {};

  var NEOFETCH_ART = [
    '        /\\',
    '       /  \\',
    '      / /\\ \\',
    '     / /  \\ \\',
    '    /_/____\\_\\',
    '',
    '   aether'
  ].join('\n');

  function deviceInfo() {
    return AT.bridge.info() || {};
  }

  function virtualFiles() {
    var notes = AT.store.get('aether.notes', null);
    var noteText = '';
    if (Array.isArray(notes) && notes.length) {
      noteText = notes.map(function (n) {
        return '# ' + (n.title || 'Untitled') + '\n' + (n.body || '');
      }).join('\n\n');
    }
    return {
      'welcome.txt': 'Welcome to Aether Linux 1.0.0 "Horizon".\n' +
        'This handheld runs the Aether runtime on top of Android.\n' +
        'Open the Repository app to install packages from the official or community sources.',
      'aether-release': 'NAME="Aether Linux"\nVERSION="1.0.0"\nCODENAME="Horizon"\nID=aether\nPRETTY_NAME="Aether Linux 1.0.0 (Horizon)"',
      'notes.txt': noteText || '(no notes yet - create one in the Notes app)'
    };
  }

  function installedRows() {
    var map = AT.repo.installedMap();
    var disk = {};
    AT.bridge.listPackages().forEach(function (item) { disk[item.name] = item; });
    return Object.keys(map).map(function (filename) {
      var record = map[filename];
      return {
        filename: filename,
        name: record.name || filename,
        version: record.version || '?',
        kind: record.kind || 'package',
        size: disk[filename] ? disk[filename].size : (record.size || 0),
        verified: record.verified || 'unknown',
        source: record.source || 'official'
      };
    });
  }

  AT.apps.terminal = {
    id: 'terminal',
    title: 'Terminal',
    icon: 'terminal',
    tone: 'blue',
    subtitle: 'Aurora shell',
    short: 'Shell',

    render: function (host, ctx) {
      var state = { history: [], cursor: -1 };

      var el = AT.h(
        '<div class="appx">' +
          '<div class="term">' +
            '<div class="term-out scroll" data-role="out"></div>' +
            '<form class="term-form" data-role="form" autocomplete="off">' +
              '<span class="term-prompt">aether@aurora:~$</span>' +
              '<input class="term-input" data-role="input" type="text" spellcheck="false" ' +
                'autocapitalize="off" autocorrect="off" enterkeyhint="send" aria-label="Terminal input" />' +
            '</form>' +
          '</div>' +
        '</div>'
      );
      host.appendChild(el);

      var out = AT.qs(el, '[data-role="out"]');
      var form = AT.qs(el, '[data-role="form"]');
      var input = AT.qs(el, '[data-role="input"]');

      function print(html, cls) {
        var line = document.createElement('div');
        line.className = 'term-line' + (cls ? ' ' + cls : '');
        line.innerHTML = html;
        out.appendChild(line);
        out.scrollTop = out.scrollHeight;
        return line;
      }

      function printRaw(text, cls) {
        return print(AT.esc(text), cls);
      }

      function blank() { print('&nbsp;'); }

      // ------------------------------------------------------------ commands
      var commands = {
        help: function () {
          print('<span class="term-cyan term-bold">Aether shell</span> <span class="term-dim">- available commands</span>');
          var rows = [
            ['help', 'show this message'],
            ['aether', 'print the Aether banner'],
            ['neofetch', 'system information'],
            ['ls', 'list files and installed packages'],
            ['pwd', 'print working directory'],
            ['cat <file>', 'print a virtual file'],
            ['echo <text>', 'echo text back'],
            ['date', 'current date and time'],
            ['whoami', 'current user'],
            ['uname [-a]', 'kernel / runtime information'],
            ['pkgs', 'list installed packages'],
            ['install <name>', 'install a package from the repository'],
            ['open <app>', 'open an app (repo, terminal, files, settings, about, calc, notes)'],
            ['mode [phone|desktop]', 'show or switch the shell mode'],
            ['clear', 'clear the screen'],
            ['history', 'show command history']
          ];
          rows.forEach(function (row) {
            print('<span class="term-cyan">' + AT.esc(row[0]) + '</span>' +
              new Array(Math.max(1, 20 - row[0].length + 1)).join(' ') +
              '<span class="term-dim">' + AT.esc(row[1]) + '</span>');
          });
        },

        aether: function () {
          print('<span class="term-cyan term-bold">  AETHER LINUX 1.0.0 "Horizon"</span>');
          print('<span class="term-dim">  handheld edition - Aurora desktop environment</span>');
          print('<span class="term-dim">  type </span><span class="term-cyan">help</span><span class="term-dim"> to list commands, </span>' +
            '<span class="term-cyan">neofetch</span><span class="term-dim"> for system info</span>');
        },

        neofetch: function () {
          var info = deviceInfo();
          var mode = AT.store.get('aether.mode', 'phone');
          var packages = installedRows().length;
          var wrap = document.createElement('div');
          wrap.className = 'term-line nf';
          wrap.innerHTML =
            '<pre class="nf-art">' + AT.esc(NEOFETCH_ART) + '</pre>' +
            '<div class="nf-info">' +
              '<div><b>aether</b>@<b>aurora</b></div>' +
              '<div class="term-dim">-----------------</div>' +
              '<div><b>OS</b>: Aether Linux 1.0.0 Horizon (' + AT.esc(info.native ? 'Android runtime' : 'browser preview') + ')</div>' +
              '<div><b>Kernel</b>: aether-6.9.0-aurora</div>' +
              '<div><b>Shell</b>: ayctl 1.0.0</div>' +
              '<div><b>DE</b>: Aurora (' + AT.esc(mode) + ' shell)</div>' +
              '<div><b>Device</b> ' + AT.esc(info.model ? (info.manufacturer + ' ' + info.model) : 'unknown') + '</div>' +
              '<div><b>Android</b> ' + AT.esc(info.release || 'n/a') + ' (API ' + AT.esc(info.sdkInt || 'n/a') + ')</div>' +
              '<div><b>Resolution</b> ' + AT.esc(info.widthPx || 0) + 'x' + AT.esc(info.heightPx || 0) + '</div>' +
              '<div><b>Packages</b> ' + packages + ' installed</div>' +
              '<div><b>App</b> ' + AT.esc(info.appVersion || AT.VERSION) + ' (build ' + AT.esc(info.appVersionCode || AT.BUILD) + ')</div>' +
            '</div>';
          out.appendChild(wrap);
          out.scrollTop = out.scrollHeight;
        },

        ls: function () {
          var files = Object.keys(virtualFiles());
          var pkgs = installedRows();
          print('<span class="term-blue">' + AT.esc(files.join('  ')) + '</span>');
          if (pkgs.length) {
            print('<span class="term-dim">packages:</span>');
            pkgs.forEach(function (pkg) {
              print('  <span class="term-ok">' + AT.esc(pkg.filename) + '</span>' +
                '<span class="term-dim">  ' + AT.esc(pkg.version) + '  ' + AT.esc(AT.fmtBytes(pkg.size)) + '</span>');
            });
          } else {
            print('<span class="term-dim">(no packages installed - try "install hello")</span>');
          }
        },

        pwd: function () { print('/home/aether'); },

        cat: function (args) {
          var name = (args[0] || '').trim();
          if (!name) {
            print('<span class="term-err">cat: missing file operand</span>');
            return;
          }
          var files = virtualFiles();
          if (Object.prototype.hasOwnProperty.call(files, name)) {
            printRaw(files[name]);
            return;
          }
          var record = AT.repo.record(name);
          if (!record) {
            var keys = Object.keys(AT.repo.installedMap());
            for (var i = 0; i < keys.length; i++) {
              if (keys[i].replace(/\.[^.]+$/, '') === name) record = AT.repo.installedMap()[keys[i]];
            }
          }
          if (record) {
            print(AT.esc('package: ' + record.name + '\nversion: ' + record.version + '\nkind: ' + record.kind +
              '\nsource: ' + record.source + '\nfile: ' + record.filename + '\nsha256: ' + record.sha256 +
              '\nverified: ' + record.verified + '\ninstalled: ' + AT.fmtDateTime(new Date(record.installedAt || Date.now()))));
            return;
          }
          print('<span class="term-err">cat: ' + AT.esc(name) + ': No such file or directory</span>');
        },

        echo: function (args) {
          printRaw(args.join(' '));
        },

        date: function () {
          print(AT.fmtDateTime(new Date()) + ' ' + (new Date().toString().match(/\(([^)]+)\)$/) || ['', 'local time'])[1]);
        },

        whoami: function () { print('aether'); },

        uname: function (args) {
          var info = deviceInfo();
          if (args.indexOf('-a') >= 0 || args.length === 0 && false) {
            print('Aether Linux aether-aurora 6.9.0-aurora #1 SMP ' +
              (info.model ? info.model : 'generic') + ' ' + AT.esc(info.release || '') + ' aarch64 GNU/Linux');
          } else {
            print('Aether');
          }
        },

        pkgs: function () {
          var rows = installedRows();
          if (!rows.length) {
            print('<span class="term-dim">no packages installed</span>');
            return;
          }
          rows.forEach(function (row) {
            print('<span class="term-ok">' + AT.esc(row.name) + '</span>' +
              '<span class="term-dim"> ' + AT.esc(row.version) + ' \u00b7 ' + AT.esc(row.kind) +
              ' \u00b7 ' + AT.esc(AT.fmtBytes(row.size)) + ' \u00b7 ' + AT.esc(row.source) + '</span>');
          });
        },

        install: function (args) {
          var name = (args[0] || '').trim();
          if (!name) {
            print('<span class="term-err">install: missing package name</span>');
            return Promise.resolve();
          }
          print('<span class="term-dim">resolving ' + AT.esc(name) + ' from the repository index...</span>');
          return AT.repo.installByName(name, function (phase, percent, note) {
            print('<span class="term-dim">[' + String(Math.round(percent)).padStart(3, ' ') + '%] ' + AT.esc(phase) +
              ' \u00b7 ' + AT.esc(note) + '</span>');
          }).then(function (result) {
            print('<span class="term-ok">installed ' + AT.esc(result.record.name) + ' ' + AT.esc(result.record.version) +
              '</span><span class="term-dim"> (' + AT.esc(result.sourceId) + ', verified: ' + AT.esc(result.record.verified) + ')</span>');
          }).catch(function (error) {
            print('<span class="term-err">install: ' + AT.esc(String((error && error.message) || error)) + '</span>');
          });
        },

        open: function (args) {
          var target = (args[0] || '').trim().toLowerCase();
          if (!target) {
            print('<span class="term-err">open: missing app name</span>');
            return;
          }
          if (!AT.apps[target]) {
            print('<span class="term-err">open: unknown app "' + AT.esc(target) + '"</span>');
            return;
          }
          print('<span class="term-dim">opening ' + AT.esc(AT.apps[target].title) + '...</span>');
          if (ctx && typeof ctx.open === 'function') ctx.open(target);
        },

        mode: function (args) {
          var wanted = (args[0] || '').trim().toLowerCase();
          var current = AT.store.get('aether.mode', 'phone');
          if (!wanted) {
            print('current mode: <span class="term-cyan">' + AT.esc(current) + '</span>');
            return;
          }
          if (wanted !== 'phone' && wanted !== 'desktop') {
            print('<span class="term-err">mode: use "phone" or "desktop"</span>');
            return;
          }
          print('<span class="term-dim">switching to ' + AT.esc(wanted) + ' mode...</span>');
          if (typeof AT.setMode === 'function') AT.setMode(wanted, { animate: true });
        },

        clear: function () { out.innerHTML = ''; },

        history: function () {
          if (!state.history.length) {
            print('<span class="term-dim">(empty)</span>');
            return;
          }
          state.history.forEach(function (line, index) {
            print('<span class="term-dim">' + String(index + 1).padStart(3, ' ') + '</span>  ' + AT.esc(line));
          });
        }
      };

      commands.ls.raw = false;

      function run(rawLine) {
        var line = String(rawLine || '').trim();
        print('<span class="term-cmd">aether@aurora:~$</span> ' + AT.esc(line));
        if (!line) return Promise.resolve();
        state.history.push(line);
        state.cursor = state.history.length;
        var parts = line.split(/\s+/);
        var name = parts[0].toLowerCase();
        var args = parts.slice(1);
        var handler = commands[name];
        if (!handler) {
          print('<span class="term-err">' + AT.esc(name) + ': command not found</span>' +
            '<span class="term-dim"> - try "help"</span>');
          return Promise.resolve();
        }
        try {
          var result = handler(args);
          if (result && typeof result.then === 'function') return result;
        } catch (error) {
          print('<span class="term-err">' + AT.esc(String((error && error.message) || error)) + '</span>');
        }
        return Promise.resolve();
      }

      // ---------------------------------------------------------------- events
      var busy = false;

      form.addEventListener('submit', function (ev) {
        ev.preventDefault();
        if (busy) return;
        var value = input.value;
        input.value = '';
        busy = true;
        Promise.resolve(run(value)).then(function () {
          busy = false;
          input.focus();
        });
      });

      input.addEventListener('keydown', function (ev) {
        if (ev.key === 'ArrowUp') {
          if (!state.history.length) return;
          state.cursor = Math.max(0, state.cursor - 1);
          input.value = state.history[state.cursor] || '';
          ev.preventDefault();
        } else if (ev.key === 'ArrowDown') {
          if (!state.history.length) return;
          state.cursor = Math.min(state.history.length, state.cursor + 1);
          input.value = state.history[state.cursor] || '';
          ev.preventDefault();
        }
      });

      // click anywhere in the output focuses the prompt (mobile friendly)
      out.addEventListener('click', function () {
        if (!window.getSelection || String(window.getSelection()).length === 0) input.focus();
      });

      // ---------------------------------------------------------------- banner
      print('<span class="term-cyan term-bold">Aether Linux 1.0.0 "Horizon"</span> <span class="term-dim">- handheld shell</span>');
      print('<span class="term-dim">Type </span><span class="term-cyan">help</span><span class="term-dim"> for commands, </span>' +
        '<span class="term-cyan">neofetch</span><span class="term-dim"> for system info, </span>' +
        '<span class="term-cyan">install hello</span><span class="term-dim"> to try the repo.</span>');
      blank();

      setTimeout(function () {
        try { input.focus(); } catch (e) { /* ignore */ }
      }, 120);

      return function dispose() {};
    }
  };

})(typeof window !== 'undefined' ? window : globalThis);
