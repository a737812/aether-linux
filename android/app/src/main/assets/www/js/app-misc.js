/* =====================================================================
   Aether Linux for Android - app-misc.js
   Files, Settings, About, Calculator and Notes.
   ===================================================================== */
(function (root) {
  'use strict';

  var AT = root.AT = root.AT || {};
  AT.apps = AT.apps || {};

  // =====================================================================
  // Files
  // =====================================================================
  AT.apps.files = {
    id: 'files',
    title: 'Files',
    icon: 'files',
    tone: 'cyan',
    subtitle: 'Packages and virtual files',
    short: 'Files',

    render: function (host, ctx) {
      var el = AT.h(
        '<div class="appx">' +
          '<div class="files-head">' +
            '<div class="files-path" data-role="path">/data/user/0/com.aether.linux/files/pkgs</div>' +
            '<button class="icon-btn" data-role="refresh" title="Refresh" aria-label="Refresh">' + AT.icon('refresh', 20) + '</button>' +
          '</div>' +
          '<div class="appx-scroll scroll" data-role="body"></div>' +
        '</div>'
      );
      host.appendChild(el);

      var body = AT.qs(el, '[data-role="body"]');
      var pathEl = AT.qs(el, '[data-role="path"]');
      var filesPath = AT.bridge.filesPath();
      if (filesPath) pathEl.textContent = filesPath;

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

      function packageRows() {
        var records = AT.repo.installedMap();
        var disk = AT.bridge.listPackages();
        var byName = {};
        disk.forEach(function (item) { byName[item.name] = item; });
        var rows = [];
        disk.forEach(function (item) {
          var record = records[item.name] || null;
          rows.push({
            filename: item.name,
            size: item.size,
            mtime: item.mtime,
            path: item.path,
            record: record
          });
        });
        if (!AT.bridge.available) {
          // browser preview: show registry entries even without a bridge
          Object.keys(records).forEach(function (filename) {
            rows.push({ filename: filename, size: records[filename].size || 0, mtime: records[filename].installedAt || Date.now(), path: '', record: records[filename] });
          });
        }
        return rows;
      }

      function render() {
        var rows = packageRows();
        var html = '';

        html += '<div class="section-title">Installed packages (' + rows.length + ')</div>';
        if (!rows.length) {
          html += '<div class="empty">' + AT.icon('repo', 26) +
            '<div>No packages in app storage yet.</div>' +
            '<div class="small">Install one from the Repository app.</div></div>';
        } else {
          rows.forEach(function (row) {
            var record = row.record || {};
            var meta = [];
            if (record.version) meta.push('v' + record.version);
            if (record.kind) meta.push(record.kind);
            meta.push(AT.fmtBytes(row.size));
            if (record.source) meta.push(record.source);
            if (record.verified) meta.push('verified: ' + record.verified);
            html += '<div class="file-row" data-file="' + AT.esc(row.filename) + '">' +
              '<div class="file-glyph">' + AT.icon('repo', 19) + '</div>' +
              '<div class="file-main">' +
                '<div class="file-name">' + AT.esc(row.filename) + '</div>' +
                '<div class="file-meta">' + AT.esc(meta.join(' \u00b7 ')) + '</div>' +
              '</div>' +
              '<div class="file-actions">' +
                '<button class="icon-btn" data-role="info" title="Details" aria-label="Details">' + AT.icon('about', 19) + '</button>' +
                '<button class="icon-btn danger" data-role="delete" title="Delete" aria-label="Delete">' + AT.icon('trash', 19) + '</button>' +
              '</div>' +
            '</div>';
          });
        }

        var files = virtualFiles();
        html += '<div class="section-title">/home/aether (' + Object.keys(files).length + ')</div>';
        Object.keys(files).forEach(function (name) {
          html += '<div class="file-row" data-vfile="' + AT.esc(name) + '">' +
            '<div class="file-glyph">' + AT.icon('files', 19) + '</div>' +
            '<div class="file-main">' +
              '<div class="file-name">' + AT.esc(name) + '</div>' +
              '<div class="file-meta">' + AT.fmtBytes(files[name].length) + ' \u00b7 virtual</div>' +
            '</div>' +
            '<div class="file-actions">' +
              '<button class="icon-btn" data-role="view" title="View" aria-label="View">' + AT.icon('forward', 19) + '</button>' +
            '</div>' +
          '</div>';
        });

        body.innerHTML = html;
      }

      function showInfo(row) {
        var record = row.record || {};
        var lines = '';
        var push = function (key, value) {
          if (!value) return;
          lines += '<div class="kv"><div class="kv-k">' + AT.esc(key) + '</div><div class="kv-v">' + AT.esc(value) + '</div></div>';
        };
        push('File', row.filename);
        push('Size', AT.fmtBytes(row.size));
        push('Modified', AT.fmtDateTime(new Date(row.mtime || Date.now())));
        push('Path', row.path);
        push('Version', record.version);
        push('Kind', record.kind);
        push('Source', record.source);
        push('SHA-256', record.sha256);
        push('Verified', record.verified ? (record.verified + ' (' + (record.verifiedBy || '') + ')') : '');
        push('URL', record.url);
        AT.modal({
          title: row.filename,
          icon: 'repo',
          html: '<div class="about-card">' + lines + '</div>',
          actions: [{ label: 'Close', kind: 'primary', value: 'ok' }]
        });
      }

      AT.on(el, 'click', '[data-role="refresh"]', function () { render(); });

      AT.on(el, 'click', '[data-role="info"]', function (ev, btn) {
        var row = btn.closest('.file-row');
        if (!row) return;
        var filename = row.getAttribute('data-file');
        var found = packageRows().filter(function (r) { return r.filename === filename; })[0];
        if (found) showInfo(found);
      });

      AT.on(el, 'click', '[data-role="delete"]', function (ev, btn) {
        var row = btn.closest('.file-row');
        if (!row) return;
        var filename = row.getAttribute('data-file');
        AT.modal({
          title: 'Delete package',
          icon: 'trash',
          html: '<div class="modal-text">Remove <b>' + AT.esc(filename) + '</b> from app storage?</div>',
          actions: [
            { label: 'Cancel', kind: 'ghost', value: 'cancel' },
            { label: 'Delete', kind: 'danger', value: 'delete' }
          ]
        }).then(function (result) {
          if (!result || result.value !== 'delete') return;
          AT.repo.uninstall({ filename: filename }).then(function () {
            AT.toast(filename + ' removed', 'info');
            render();
          }).catch(function (error) {
            AT.toast('Delete failed: ' + String((error && error.message) || error), 'err');
          });
        });
      });

      AT.on(el, 'click', '[data-role="view"]', function (ev, btn) {
        var row = btn.closest('.file-row');
        if (!row) return;
        var name = row.getAttribute('data-vfile');
        var files = virtualFiles();
        if (!Object.prototype.hasOwnProperty.call(files, name)) return;
        AT.modal({
          title: name,
          icon: 'files',
          html: '<pre class="term-line term-dim" style="margin:0;font-size:12px;white-space:pre-wrap;overflow-wrap:anywhere">' +
            AT.esc(files[name]) + '</pre>',
          actions: [{ label: 'Close', kind: 'primary', value: 'ok' }]
        });
      });

      render();
      var off = AT.repo.on('installed', render);
      return function dispose() { off(); };
    }
  };

  // =====================================================================
  // Settings
  // =====================================================================
  AT.apps.settings = {
    id: 'settings',
    title: 'Settings',
    icon: 'settings',
    tone: 'purple',
    subtitle: 'Shell, navigation, sources',
    short: 'Settings',

    render: function (host, ctx) {
      var mode = AT.store.get('aether.mode', 'phone');
      var nav = AT.store.get('aether.nav', 'both');
      var ack = AT.store.get('aether.community.ack', false);

      var el = AT.h(
        '<div class="appx">' +
          '<div class="appx-scroll scroll">' +
            '<div class="section-title">Shell mode</div>' +
            '<div class="mode-cards">' +
              '<button class="mode-card' + (mode === 'phone' ? ' active' : '') + '" data-mode="phone">' +
                AT.icon('phone', 24) +
                '<span class="mode-card-name">Phone</span>' +
                '<span class="mode-card-desc">Portrait shell with gestures and 3-button navigation</span>' +
              '</button>' +
              '<button class="mode-card desktop' + (mode === 'desktop' ? ' active' : '') + '" data-mode="desktop">' +
                AT.icon('monitor', 24) +
                '<span class="mode-card-name">Desktop</span>' +
                '<span class="mode-card-desc">Landscape Aurora desktop with taskbar and windows</span>' +
              '</button>' +
            '</div>' +

            '<div class="section-title">Navigation (phone shell)</div>' +
            '<div class="set-group">' +
              '<div class="set-row stack">' +
                '<div>' +
                  '<div class="set-label">Navigation style</div>' +
                  '<div class="set-hint">Gestures: swipe from the left/right edge to go back, swipe up from the bottom to go home, swipe up and pause (or from the middle) for recents. Both keeps gestures and the 3 buttons active.</div>' +
                '</div>' +
                '<div class="seg" data-role="nav">' +
                  '<button class="seg-btn' + (nav === 'gestures' ? ' active' : '') + '" data-nav="gestures">Gestures</button>' +
                  '<button class="seg-btn' + (nav === 'buttons' ? ' active' : '') + '" data-nav="buttons">3-Button</button>' +
                  '<button class="seg-btn' + (nav === 'both' ? ' active' : '') + '" data-nav="both">Both</button>' +
                '</div>' +
              '</div>' +
            '</div>' +

            '<div class="section-title">Repositories</div>' +
            '<div class="set-group">' +
              '<div class="set-row">' +
                '<div class="set-main">' +
                  '<div class="set-label">Official source</div>' +
                  '<div class="set-hint">' + AT.esc(AT.sources.official.index[0]) + '<br />mirror: ' + AT.esc(AT.sources.official.index[1]) + '</div>' +
                '</div>' +
                '<div class="set-control"><span class="chip ' + originChipClass('official') + '">' + AT.esc(originText('official')) + '</span></div>' +
              '</div>' +
              '<div class="set-row">' +
                '<div class="set-main">' +
                  '<div class="set-label">Community source</div>' +
                  '<div class="set-hint">' + AT.esc(AT.sources.community.index[0]) + '<br />mirror: ' + AT.esc(AT.sources.community.index[1]) + '</div>' +
                '</div>' +
                '<div class="set-control"><span class="chip ' + originChipClass('community') + '">' + AT.esc(originText('community')) + '</span></div>' +
              '</div>' +
              '<div class="set-row">' +
                '<div class="set-main">' +
                  '<div class="set-label">Reload indexes</div>' +
                  '<div class="set-hint">Fetch index.txt again from GitHub raw, then the Gitee mirror, then the offline list.</div>' +
                '</div>' +
                '<div class="set-control"><button class="btn small" data-role="reload">' + AT.icon('refresh', 15) + 'Reload</button></div>' +
              '</div>' +
              '<div class="set-row">' +
                '<div class="set-main">' +
                  '<div class="set-label">Community warning</div>' +
                  '<div class="set-hint">' + (ack ? 'The first-run confirmation is currently suppressed.' : 'The first-run confirmation is shown when you open the Community tab.') + '</div>' +
                '</div>' +
                '<div class="set-control"><button class="btn small" data-role="reset-warn">' + (ack ? 'Enable again' : 'Already enabled') + '</button></div>' +
              '</div>' +
            '</div>' +

            '<div class="section-title">System</div>' +
            '<div class="set-group">' +
              '<div class="set-row">' +
                '<div class="set-main">' +
                  '<div class="set-label">About Aether</div>' +
                  '<div class="set-hint">Version ' + AT.VERSION + ' "' + AT.CODENAME + '" and system information</div>' +
                '</div>' +
                '<div class="set-control"><button class="btn small" data-role="about">' + AT.icon('about', 15) + 'Open</button></div>' +
              '</div>' +
              '<div class="set-row">' +
                '<div class="set-main">' +
                  '<div class="set-label">Launch screen</div>' +
                  '<div class="set-hint">Show the Phone / Desktop chooser again on next start.</div>' +
                '</div>' +
                '<div class="set-control"><button class="btn small" data-role="resplash">Show</button></div>' +
              '</div>' +
              '<div class="set-row">' +
                '<div class="set-main">' +
                  '<div class="set-label">Reset app data</div>' +
                  '<div class="set-hint">Removes installed packages from app storage and clears settings, notes and the repository cache.</div>' +
                '</div>' +
                '<div class="set-control"><button class="btn small danger" data-role="reset-all">' + AT.icon('trash', 15) + 'Reset</button></div>' +
              '</div>' +
            '</div>' +

            '<div class="about-note">Aether Linux for Android \u00b7 build ' + AT.BUILD + ' \u00b7 package com.aether.linux</div>' +
          '</div>' +
        '</div>'
      );
      host.appendChild(el);

      function originText(sourceId) {
        var state = AT.repo.state[sourceId];
        if (!state) return 'not loaded';
        if (state.status === 'loading') return 'loading';
        if (state.status === 'offline' || state.origin === 'offline') return 'offline list';
        if (state.origin === 'github') return 'GitHub raw';
        if (state.origin === 'gitee') return 'Gitee mirror';
        return 'ready';
      }

      function originChipClass(sourceId) {
        var state = AT.repo.state[sourceId];
        if (!state) return '';
        return (state.status === 'offline' || state.origin === 'offline') ? 'warn' : 'ok';
      }

      AT.on(el, 'click', '[data-mode]', function (ev, btn) {
        var target = btn.getAttribute('data-mode');
        if (target === mode) return;
        if (typeof AT.setMode === 'function') AT.setMode(target, { animate: true });
      });

      AT.on(el, 'click', '[data-nav]', function (ev, btn) {
        var value = btn.getAttribute('data-nav');
        nav = value;
        AT.store.set('aether.nav', value);
        AT.qsa(el, '[data-nav]').forEach(function (b) {
          b.classList.toggle('active', b.getAttribute('data-nav') === value);
        });
        if (AT.activeShell && typeof AT.activeShell.setNav === 'function') {
          AT.activeShell.setNav(value);
        }
        AT.toast('Navigation: ' + value, 'info', 1500);
      });

      AT.on(el, 'click', '[data-role="reload"]', function () {
        AT.toast('Reloading indexes\u2026', 'info', 1500);
        AT.repo.loadAll({ force: true }).then(function () {
          AT.toast('Indexes reloaded', 'ok');
          if (AT.activeShell && typeof AT.activeShell.refreshHome === 'function') AT.activeShell.refreshHome();
        });
      });

      AT.on(el, 'click', '[data-role="reset-warn"]', function () {
        AT.store.remove('aether.community.ack');
        AT.toast('Community warning enabled', 'ok');
        AT.qsa(el, '[data-role="reset-warn"]').forEach(function (b) { b.textContent = 'Already enabled'; });
      });

      AT.on(el, 'click', '[data-role="about"]', function () {
        if (ctx && typeof ctx.open === 'function') ctx.open('about');
      });

      AT.on(el, 'click', '[data-role="resplash"]', function () {
        AT.store.remove('aether.mode');
        if (typeof AT.showSplash === 'function') AT.showSplash();
      });

      AT.on(el, 'click', '[data-role="reset-all"]', function () {
        AT.modal({
          title: 'Reset app data',
          icon: 'trash',
          html: '<div class="modal-text">This deletes every installed package and clears all settings, notes and cached data. It cannot be undone.</div>',
          actions: [
            { label: 'Cancel', kind: 'ghost', value: 'cancel' },
            { label: 'Reset', kind: 'danger', value: 'reset' }
          ]
        }).then(function (result) {
          if (!result || result.value !== 'reset') return;
          var names = AT.bridge.listPackages().map(function (item) { return item.name; });
          Object.keys(AT.repo.installedMap()).forEach(function (name) {
            if (names.indexOf(name) < 0) names.push(name);
          });
          names.forEach(function (name) { AT.bridge.deletePackage(name); });
          var keys = ['aether.installed', 'aether.notes', 'aether.nav', 'aether.community.ack', 'aether.repo.tab', 'aether.mode'];
          keys.forEach(function (key) { AT.store.remove(key); });
          AT.repo.markRemoved('__reset__');
          AT.toast('App data cleared', 'ok');
          if (typeof AT.showSplash === 'function') AT.showSplash();
        });
      });

      var off = AT.repo.on('change', function () {
        AT.qsa(el, '.chip').forEach(function (chip) { /* chips re-render lazily below */ });
      });

      return function dispose() { off(); };
    }
  };

  // =====================================================================
  // About
  // =====================================================================
  AT.apps.about = {
    id: 'about',
    title: 'About',
    icon: 'about',
    tone: 'cyan',
    subtitle: 'Version and system info',
    short: 'About',

    render: function (host, ctx) {
      var info = AT.bridge.info() || {};
      var mode = AT.store.get('aether.mode', 'phone');
      var installed = Object.keys(AT.repo.installedMap()).length;
      var onDisk = AT.bridge.listPackages().length;

      function kv(key, value) {
        if (value === null || value === undefined || value === '') return '';
        return '<div class="kv"><div class="kv-k">' + AT.esc(key) + '</div><div class="kv-v">' + AT.esc(String(value)) + '</div></div>';
      }

      var el = AT.h(
        '<div class="appx">' +
          '<div class="appx-scroll scroll">' +
            '<div class="about-hero">' +
              '<div class="about-logo">A</div>' +
              '<div class="about-name">Aether Linux</div>' +
              '<div class="about-ver">Version ' + AT.VERSION + ' \u00b7 "' + AT.CODENAME + '" \u00b7 build ' + AT.BUILD + '</div>' +
              '<div class="about-tag">Aurora desktop environment \u00b7 handheld edition</div>' +
            '</div>' +

            '<div class="section-title">Application</div>' +
            '<div class="about-card">' +
              kv('Name', 'Aether') +
              kv('Package', info.packageName || 'com.aether.linux') +
              kv('Version', (info.appVersion || AT.VERSION) + ' (' + (info.appVersionCode || AT.BUILD) + ')') +
              kv('Codename', AT.CODENAME) +
              kv('Shell', mode === 'desktop' ? 'Desktop (landscape)' : 'Phone (portrait)') +
              kv('Native bridge', info.native ? 'connected' : 'browser preview') +
              kv('WebCrypto', AT.hasWebCrypto() ? 'available (SHA-256)' : 'unavailable') +
              kv('Packages', installed + ' registered / ' + onDisk + ' in storage') +
            '</div>' +

            '<div class="section-title">System</div>' +
            '<div class="about-card">' +
              kv('Device', info.model ? ((info.manufacturer || '') + ' ' + info.model).trim() : 'unknown') +
              kv('Android', info.release ? (info.release + ' (API ' + info.sdkInt + ')') : 'unknown') +
              kv('Display', info.widthPx ? (info.widthPx + ' x ' + info.heightPx) : '') +
              kv('Density', info.density ? (info.density.toFixed ? info.density.toFixed(2) : info.density) + 'x' : '') +
              kv('Storage', info.pkgsPath || AT.bridge.filesPath() || 'not available') +
            '</div>' +

            '<div class="section-title">Repositories</div>' +
            '<div class="about-card">' +
              kv('Official', AT.sources.official.index[0]) +
              kv('Official mirror', AT.sources.official.index[1]) +
              kv('Community', AT.sources.community.index[0]) +
              kv('Community mirror', AT.sources.community.index[1]) +
            '</div>' +

            '<div class="section-title">Credits</div>' +
            '<div class="about-note">' +
              '<b>Aether Linux</b> is an independent Linux distribution with its own <b>Aurora</b> desktop, ' +
              'package format (.axp / .asp) and bytecode runtime.<br />' +
              'Source: <span class="cyan">github.com/a737812/aether-linux</span><br />' +
              'This Android application is a handheld shell for the same package repositories: ' +
              'a WebView interface over a small Java bridge (network, storage, orientation).<br />' +
              'Community packages are not reviewed by the Aether Linux team - install them at your own risk.' +
            '</div>' +
            '<div class="about-note">Palette: deep space blue #0b1026 \u00b7 panel #0e1533 \u00b7 window #1a2348 \u00b7 cyan #7df9ff \u00b7 blue #5b8cff \u00b7 purple #b66bff</div>' +
          '</div>' +
        '</div>'
      );
      host.appendChild(el);

      return function dispose() {};
    }
  };

  // =====================================================================
  // Calculator
  // =====================================================================
  AT.apps.calc = {
    id: 'calc',
    title: 'Calculator',
    icon: 'calc',
    tone: 'blue',
    subtitle: 'Simple calculator',
    short: 'Calc',

    render: function (host, ctx) {
      var state = { acc: null, op: null, entry: '0', fresh: true, expr: '' };

      var keys = [
        { label: 'C', cls: 'fn', act: 'clear' },
        { label: '\u232b', cls: 'fn', act: 'back' },
        { label: '%', cls: 'fn', act: 'percent' },
        { label: '\u00f7', cls: 'op', act: 'op', value: '/' },
        { label: '7', act: 'digit' }, { label: '8', act: 'digit' }, { label: '9', act: 'digit' },
        { label: '\u00d7', cls: 'op', act: 'op', value: '*' },
        { label: '4', act: 'digit' }, { label: '5', act: 'digit' }, { label: '6', act: 'digit' },
        { label: '\u2212', cls: 'op', act: 'op', value: '-' },
        { label: '1', act: 'digit' }, { label: '2', act: 'digit' }, { label: '3', act: 'digit' },
        { label: '+', cls: 'op', act: 'op', value: '+' },
        { label: '0', cls: 'span2', act: 'digit' }, { label: '.', act: 'dot' },
        { label: '=', cls: 'eq', act: 'equals' }
      ];

      var keysHtml = keys.map(function (key, index) {
        return '<button class="calc-key ' + (key.cls || '') + '" data-key="' + index + '">' + AT.esc(key.label) + '</button>';
      }).join('');

      var el = AT.h(
        '<div class="appx">' +
          '<div class="calc">' +
            '<div class="calc-display">' +
              '<div class="calc-expr" data-role="expr">&nbsp;</div>' +
              '<div class="calc-result" data-role="result">0</div>' +
            '</div>' +
            '<div class="calc-keys">' + keysHtml + '</div>' +
          '</div>' +
        '</div>'
      );
      host.appendChild(el);

      var resultEl = AT.qs(el, '[data-role="result"]');
      var exprEl = AT.qs(el, '[data-role="expr"]');

      function fmt(number) {
        if (!isFinite(number)) return 'Error';
        var rounded = Math.round(number * 1e10) / 1e10;
        var text = String(rounded);
        if (text.length > 14) text = rounded.toExponential(6);
        return text;
      }

      function apply(a, b, op) {
        if (op === '+') return a + b;
        if (op === '-') return a - b;
        if (op === '*') return a * b;
        if (op === '/') return b === 0 ? NaN : a / b;
        return b;
      }

      function paint() {
        resultEl.textContent = state.entry;
        exprEl.innerHTML = state.expr ? AT.esc(state.expr) : '&nbsp;';
      }

      function press(key) {
        if (!key) return;
        if (key.act === 'digit') {
          var digit = key.label;
          if (state.fresh) { state.entry = digit; state.fresh = false; }
          else state.entry = state.entry === '0' ? digit : (state.entry + digit);
          if (state.entry.length > 16) state.entry = state.entry.slice(0, 16);
        } else if (key.act === 'dot') {
          if (state.fresh) { state.entry = '0.'; state.fresh = false; }
          else if (state.entry.indexOf('.') < 0) state.entry += '.';
        } else if (key.act === 'clear') {
          state.acc = null; state.op = null; state.entry = '0'; state.fresh = true; state.expr = '';
        } else if (key.act === 'back') {
          if (state.fresh) return;
          state.entry = state.entry.length > 1 ? state.entry.slice(0, -1) : '0';
          if (state.entry === '-') state.entry = '0';
        } else if (key.act === 'percent') {
          state.entry = fmt(parseFloat(state.entry) / 100);
          state.fresh = true;
        } else if (key.act === 'op') {
          var current = parseFloat(state.entry);
          if (state.op !== null && state.acc !== null && !state.fresh) {
            var applied = apply(state.acc, current, state.op);
            state.acc = isFinite(applied) ? applied : current;
            state.entry = fmt(state.acc);
          } else {
            state.acc = current;
          }
          state.op = key.value;
          state.fresh = true;
          var symbol = { '+': '+', '-': '\u2212', '*': '\u00d7', '/': '\u00f7' }[key.value];
          state.expr = fmt(state.acc) + ' ' + symbol;
        } else if (key.act === 'equals') {
          if (state.op === null || state.acc === null) { paint(); return; }
          var rhs = parseFloat(state.entry);
          var result = apply(state.acc, rhs, state.op);
          var symbol2 = { '+': '+', '-': '\u2212', '*': '\u00d7', '/': '\u00f7' }[state.op];
          state.expr = fmt(state.acc) + ' ' + symbol2 + ' ' + fmt(rhs) + ' =';
          state.entry = fmt(result);
          state.acc = null;
          state.op = null;
          state.fresh = true;
        }
        paint();
      }

      AT.on(el, 'click', '[data-key]', function (ev, btn) {
        var index = parseInt(btn.getAttribute('data-key'), 10);
        press(keys[index]);
      });

      paint();
      return function dispose() {};
    }
  };

  // =====================================================================
  // Notes
  // =====================================================================
  AT.apps.notes = {
    id: 'notes',
    title: 'Notes',
    icon: 'notes',
    tone: 'purple',
    subtitle: 'Local notes',
    short: 'Notes',

    render: function (host, ctx) {
      var NOTES_KEY = 'aether.notes';
      var notes = AT.store.get(NOTES_KEY, []);
      if (!Array.isArray(notes)) notes = [];
      var activeId = null;
      var saveTimer = null;

      var el = AT.h(
        '<div class="appx notes">' +
          '<div class="notes-head">' +
            '<button class="btn small primary" data-role="new">' + AT.icon('plus', 15) + 'New note</button>' +
            '<span class="spacer"></span>' +
            '<span class="chip" data-role="count">0 notes</span>' +
          '</div>' +
          '<div class="notes-body">' +
            '<div class="note-list appx-scroll scroll" data-role="list"></div>' +
            '<div class="note-edit">' +
              '<input class="note-title-input" data-role="title" type="text" placeholder="Title" maxlength="80" />' +
              '<textarea class="note-body-input" data-role="body" placeholder="Write something..."></textarea>' +
              '<div class="notes-head">' +
                '<button class="btn small" data-role="save">' + AT.icon('check', 15) + 'Save</button>' +
                '<span class="spacer"></span>' +
                '<button class="btn small danger" data-role="delete">' + AT.icon('trash', 15) + 'Delete</button>' +
              '</div>' +
            '</div>' +
          '</div>' +
        '</div>'
      );
      host.appendChild(el);

      var listEl = AT.qs(el, '[data-role="list"]');
      var titleEl = AT.qs(el, '[data-role="title"]');
      var bodyEl = AT.qs(el, '[data-role="body"]');
      var countEl = AT.qs(el, '[data-role="count"]');

      function persist() {
        AT.store.set(NOTES_KEY, notes);
      }

      function current() {
        for (var i = 0; i < notes.length; i++) {
          if (notes[i].id === activeId) return notes[i];
        }
        return null;
      }

      function renderList() {
        countEl.textContent = notes.length + (notes.length === 1 ? ' note' : ' notes');
        if (!notes.length) {
          listEl.innerHTML = '<div class="empty">' + AT.icon('notes', 24) +
            '<div>No notes yet.</div><div class="small">Tap "New note" to write one.</div></div>';
          return;
        }
        listEl.innerHTML = notes.map(function (note) {
          return '<button class="note-item' + (note.id === activeId ? ' active' : '') + '" data-id="' + AT.esc(note.id) + '">' +
            '<div class="note-item-title">' + AT.esc(note.title || 'Untitled') + '</div>' +
            '<div class="note-item-date">' + AT.esc(AT.fmtAgo(note.updated)) + '</div>' +
          '</button>';
        }).join('');
      }

      function loadActive() {
        var note = current();
        if (!note) {
          titleEl.value = '';
          bodyEl.value = '';
          return;
        }
        titleEl.value = note.title || '';
        bodyEl.value = note.body || '';
      }

      function newNote() {
        var note = {
          id: 'n' + Date.now().toString(36) + Math.random().toString(36).slice(2, 6),
          title: '',
          body: '',
          updated: Date.now()
        };
        notes.unshift(note);
        activeId = note.id;
        persist();
        renderList();
        loadActive();
        titleEl.focus();
      }

      function saveActive() {
        var note = current();
        if (!note) return;
        note.title = titleEl.value.slice(0, 80);
        note.body = bodyEl.value;
        note.updated = Date.now();
        persist();
        renderList();
      }

      AT.on(el, 'click', '[data-role="new"]', function () { newNote(); });

      AT.on(el, 'click', '[data-role="save"]', function () {
        saveActive();
        AT.toast('Note saved', 'ok', 1400);
      });

      AT.on(el, 'click', '[data-role="delete"]', function () {
        var note = current();
        if (!note) return;
        AT.modal({
          title: 'Delete note',
          icon: 'trash',
          html: '<div class="modal-text">Delete <b>' + AT.esc(note.title || 'Untitled') + '</b>?</div>',
          actions: [
            { label: 'Cancel', kind: 'ghost', value: 'cancel' },
            { label: 'Delete', kind: 'danger', value: 'delete' }
          ]
        }).then(function (result) {
          if (!result || result.value !== 'delete') return;
          notes = notes.filter(function (item) { return item.id !== note.id; });
          persist();
          activeId = notes.length ? notes[0].id : null;
          renderList();
          loadActive();
        });
      });

      AT.on(el, 'click', '.note-item', function (ev, btn) {
        activeId = btn.getAttribute('data-id');
        renderList();
        loadActive();
      });

      function scheduleSave() {
        if (!current()) return;
        if (saveTimer) clearTimeout(saveTimer);
        saveTimer = setTimeout(saveActive, 400);
      }

      titleEl.addEventListener('input', scheduleSave);
      bodyEl.addEventListener('input', scheduleSave);

      if (!notes.length) newNote();
      else { activeId = notes[0].id; }
      renderList();
      loadActive();

      return function dispose() {
        if (saveTimer) clearTimeout(saveTimer);
        saveActive();
      };
    }
  };

})(typeof window !== 'undefined' ? window : globalThis);
