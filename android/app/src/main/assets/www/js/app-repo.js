/* =====================================================================
   Aether Linux for Android - app-repo.js
   The application repository: Official / Community tabs, the community
   warning banner + first-run confirmation, one-tap install / uninstall.
   ===================================================================== */
(function (root) {
  'use strict';

  var AT = root.AT = root.AT || {};
  AT.apps = AT.apps || {};

  var ACK_KEY = 'aether.community.ack';
  var TAB_KEY = 'aether.repo.tab';

  function glyphFor(name) {
    var text = String(name || '?').trim();
    return (text.charAt(0) || '?').toUpperCase();
  }

  function originLabel(sourceId) {
    var state = AT.repo.state[sourceId];
    if (!state) return '';
    if (state.status === 'loading') return 'Loading\u2026';
    if (state.status === 'offline' || state.origin === 'offline') return 'Offline list';
    if (state.origin === 'github') return 'GitHub raw';
    if (state.origin === 'gitee') return 'Gitee mirror';
    return 'Not loaded';
  }

  function originClass(sourceId) {
    var state = AT.repo.state[sourceId];
    if (!state) return '';
    if (state.status === 'offline' || state.origin === 'offline') return 'warn';
    return 'ok';
  }

  AT.apps.repo = {
    id: 'repo',
    title: 'Repository',
    icon: 'repo',
    tone: 'cyan',
    subtitle: 'Official + community packages',
    short: 'Packages',

    render: function (host, ctx) {
      var activeSource = AT.store.get(TAB_KEY, 'official');
      if (!AT.sources[activeSource]) activeSource = 'official';
      var busy = {};       // filename -> { phase, percent, message, error }
      var rowMap = {};
      var pkgMap = {};
      var disposed = false;

      var root_ = AT.h(
        '<div class="appx repo">' +
          '<div class="repo-head">' +
            '<div class="seg repo-tabs" role="tablist">' +
              '<button class="seg-btn" role="tab" data-src="official">Official</button>' +
              '<button class="seg-btn" role="tab" data-src="community">Community</button>' +
            '</div>' +
            '<div class="repo-meta">' +
              '<span class="chip" data-role="origin">\u2026</span>' +
              '<button class="icon-btn" data-role="refresh" title="Reload index" aria-label="Reload index">' + AT.icon('refresh', 20) + '</button>' +
            '</div>' +
          '</div>' +
          '<div class="repo-warn" data-role="warn" hidden>' +
            '<span class="repo-warn-ico">' + AT.icon('warn', 20) + '</span>' +
            '<span class="repo-warn-text">' + AT.esc(AT.COMMUNITY_WARNING) + '</span>' +
          '</div>' +
          '<div class="repo-list appx-scroll scroll" data-role="list"></div>' +
        '</div>'
      );
      host.appendChild(root_);

      var listEl = AT.qs(root_, '[data-role="list"]');
      var warnEl = AT.qs(root_, '[data-role="warn"]');
      var originEl = AT.qs(root_, '[data-role="origin"]');
      var tabsEl = AT.qs(root_, '.repo-tabs');

      // ------------------------------------------------------------- render
      function applyTabs() {
        AT.qsa(tabsEl, '.seg-btn').forEach(function (btn) {
          btn.classList.toggle('active', btn.getAttribute('data-src') === activeSource);
          btn.setAttribute('aria-selected', btn.getAttribute('data-src') === activeSource ? 'true' : 'false');
        });
        warnEl.hidden = activeSource !== 'community';
      }

      function applyMeta() {
        originEl.textContent = originLabel(activeSource);
        originEl.className = 'chip ' + originClass(activeSource);
      }

      function skeletons(count) {
        var html = '';
        for (var i = 0; i < count; i++) html += '<div class="skel"></div>';
        return html;
      }

      function statusLine(pkg) {
        var state = busy[pkg.filename];
        if (state && state.phase === 'error') {
          return '<span class="pkg-st err">' + AT.esc(state.error) + '</span>';
        }
        if (state) {
          return '<span class="pkg-st busy">' + AT.esc(state.message || (state.phase + '\u2026')) + '</span>';
        }
        if (AT.repo.isInstalled(pkg.filename)) {
          var record = AT.repo.record(pkg.filename) || {};
          var how = record.verified === 'webcrypto' ? 'sha256 verified (WebCrypto)'
            : record.verified === 'native' ? 'sha256 verified (native)'
            : 'checksum skipped';
          return '<span class="pkg-st ok">' + AT.icon('check', 14) + ' ' + AT.esc(how) +
            (record.size ? ' \u00b7 ' + AT.esc(AT.fmtBytes(record.size)) : '') + '</span>';
        }
        return '<span class="pkg-st">' + AT.esc(pkg.filename) + '</span>';
      }

      function rowHtml(pkg) {
        var state = busy[pkg.filename];
        var installed = AT.repo.isInstalled(pkg.filename);
        var working = !!(state && state.phase !== 'error');
        var showBar = working || (state && state.phase === 'error');
        var percent = state && state.percent ? state.percent : 0;
        var button;
        if (working) {
          button = '<button class="btn small primary" disabled>' + AT.esc(String(Math.round(percent)) + '%') + '</button>';
        } else if (installed) {
          button = '<button class="btn small danger" data-role="uninstall">Uninstall</button>';
        } else {
          button = '<button class="btn small primary" data-role="install">' + AT.icon('download', 15) + 'Install</button>';
        }
        return '' +
          '<div class="pkg' + (installed ? ' installed' : '') + '" data-file="' + AT.esc(pkg.filename) + '">' +
            '<div class="pkg-glyph">' + AT.esc(glyphFor(pkg.name)) + '</div>' +
            '<div class="pkg-main">' +
              '<div class="pkg-top">' +
                '<span class="pkg-name">' + AT.esc(pkg.name) + '</span>' +
                '<span class="chip cyan">' + AT.esc(pkg.version) + '</span>' +
                '<span class="chip blue">' + AT.esc(pkg.kind) + '</span>' +
              '</div>' +
              '<div class="pkg-desc">' + AT.esc(pkg.description) + '</div>' +
              '<div class="pkg-foot" data-role="status">' + statusLine(pkg) + '</div>' +
              '<div class="bar' + (working ? ' indeterminate' : '') + '" data-role="bar"' + (showBar ? '' : ' hidden') +
                '><i style="width:' + (working ? Math.max(6, percent) : 0) + '%"></i></div>' +
            '</div>' +
            '<div class="pkg-action">' + button + '</div>' +
          '</div>';
      }

      function renderList() {
        if (disposed) return;
        var state = AT.repo.state[activeSource];
        rowMap = {};
        pkgMap = {};
        applyTabs();
        applyMeta();
        if (!state || state.status === 'loading' || state.status === 'idle') {
          listEl.innerHTML = skeletons(3);
          return;
        }
        if (!state.packages.length) {
          listEl.innerHTML = '<div class="empty">' + AT.icon('repo', 28) +
            '<div>No packages found in this source.</div>' +
            '<div class="small">Tap refresh to reload index.txt</div></div>';
          return;
        }
        var html = '';
        state.packages.forEach(function (pkg) {
          pkgMap[pkg.filename] = pkg;
          html += rowHtml(pkg);
        });
        listEl.innerHTML = html;
        AT.qsa(listEl, '.pkg').forEach(function (row) {
          rowMap[row.getAttribute('data-file')] = row;
        });
      }

      /** Re-render a single row in place so the progress bar keeps animating. */
      function refreshRow(filename) {
        var pkg = pkgMap[filename];
        var row = rowMap[filename];
        if (!pkg || !row || disposed) return;
        var replacement = AT.h(rowHtml(pkg));
        row.parentNode.replaceChild(replacement, row);
        rowMap[filename] = replacement;
      }

      // ------------------------------------------------------------- actions
      function ensureLoaded(force) {
        var state = AT.repo.state[activeSource];
        if (!state || state.status === 'idle' || force) {
          AT.repo.load(activeSource, { force: !!force }).then(function () {
            renderList();
          });
        } else {
          renderList();
        }
      }

      function setSource(sourceId) {
        if (sourceId === activeSource) return;
        activeSource = sourceId;
        AT.store.set(TAB_KEY, sourceId);
        renderList();
        ensureLoaded(false);
      }

      function confirmCommunity(done) {
        if (AT.store.get(ACK_KEY, false)) {
          done(true);
          return;
        }
        AT.modal({
          title: 'Community Packages',
          icon: 'warn',
          html: '<div class="modal-text">' + AT.esc(AT.COMMUNITY_WARNING) + '</div>' +
            '<div class="modal-text small muted">Community packages are uploaded by third-party users. ' +
            'They are not reviewed by the Aether Linux team and run with the same privileges as any other package.</div>',
          checkbox: "Don't show this again",
          actions: [
            { label: 'Cancel', kind: 'ghost', value: 'cancel' },
            { label: 'I understand', kind: 'primary', value: 'continue' }
          ]
        }).then(function (result) {
          if (!result || result.value !== 'continue') {
            done(false);
            return;
          }
          if (result.checked) AT.store.set(ACK_KEY, true);
          done(true);
        });
      }

      function doInstall(pkg) {
        if (busy[pkg.filename]) return;
        busy[pkg.filename] = { phase: 'download', percent: 4, message: 'Starting download\u2026', error: '' };
        refreshRow(pkg.filename);
        AT.repo.install(activeSource, pkg, function (phase, percent, note) {
          if (disposed) return;
          busy[pkg.filename] = { phase: phase, percent: percent, message: note, error: '' };
          refreshRow(pkg.filename);
        }).then(function (record) {
          busy[pkg.filename] = null;
          refreshRow(pkg.filename);
          AT.toast(pkg.name + ' installed' + (record.verified === 'skipped' ? ' (checksum skipped)' : ''), 'ok');
        }).catch(function (error) {
          var message = String((error && error.message) || error || 'install failed');
          busy[pkg.filename] = { phase: 'error', percent: 0, message: '', error: message };
          refreshRow(pkg.filename);
          AT.toast('Install failed: ' + message, 'err', 3800);
        });
      }

      function doUninstall(pkg) {
        if (busy[pkg.filename]) return;
        busy[pkg.filename] = { phase: 'removing', percent: 50, message: 'Removing\u2026', error: '' };
        refreshRow(pkg.filename);
        AT.repo.uninstall(pkg).then(function () {
          busy[pkg.filename] = null;
          refreshRow(pkg.filename);
          AT.toast(pkg.name + ' uninstalled', 'info');
        }).catch(function (error) {
          var message = String((error && error.message) || error || 'uninstall failed');
          busy[pkg.filename] = { phase: 'error', percent: 0, message: '', error: message };
          refreshRow(pkg.filename);
          AT.toast('Uninstall failed: ' + message, 'err', 3800);
        });
      }

      // -------------------------------------------------------------- events
      var unbindTab = AT.on(tabsEl, 'click', '.seg-btn', function (ev, btn) {
        var target = btn.getAttribute('data-src');
        if (target === 'community') {
          confirmCommunity(function (ok) {
            if (ok) setSource('community');
            else applyTabs();
          });
        } else {
          setSource(target);
        }
      });

      var unbindRefresh = AT.on(root_, 'click', '[data-role="refresh"]', function () {
        AT.repo.load(activeSource, { force: true }).then(function () {
          renderList();
          AT.toast('Index reloaded (' + originLabel(activeSource) + ')', 'info', 1800);
        });
      });

      var unbindList = AT.on(listEl, 'click', 'button', function (ev, btn) {
        var row = btn.closest('.pkg');
        if (!row) return;
        var filename = row.getAttribute('data-file');
        var pkg = pkgMap[filename];
        if (!pkg) return;
        var role = btn.getAttribute('data-role');
        if (role === 'install') doInstall(pkg);
        else if (role === 'uninstall') doUninstall(pkg);
      });

      var offChange = AT.repo.on('change', function (sourceId) {
        if (sourceId === activeSource || !sourceId) renderList();
      });
      var offInstalled = AT.repo.on('installed', function () {
        Object.keys(rowMap).forEach(refreshRow);
      });

      // ---------------------------------------------------------------- boot
      renderList();
      ensureLoaded(false);

      // cleanup when the host element is removed (phone screen swap / window close)
      var cleanupTimer = setInterval(function () {
        if (!document.body.contains(root_)) {
          disposed = true;
          clearInterval(cleanupTimer);
          unbindTab(); unbindRefresh(); unbindList();
          offChange(); offInstalled();
        }
      }, 1500);

      return function dispose() {
        disposed = true;
        clearInterval(cleanupTimer);
        unbindTab(); unbindRefresh(); unbindList();
        offChange(); offInstalled();
      };
    }
  };

})(typeof window !== 'undefined' ? window : globalThis);
