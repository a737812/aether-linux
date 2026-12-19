/* =====================================================================
   Aether Linux for Android - desktop.js
   Landscape Aurora desktop: desktop icons, taskbar, start menu and
   draggable / minimizable / maximizable / closable windows that host the
   very same app renderers as the phone shell.
   ===================================================================== */
(function (root) {
  'use strict';

  var AT = root.AT = root.AT || {};

  AT.DesktopShell = function (rootEl) {
    var wins = [];          // { id, appId, el, minimized, maximized, rect, z, dispose }
    var winSeq = 0;
    var zSeq = 10;
    var startOpen = false;
    var disposed = false;
    var timers = [];
    var focusedId = null;

    var PREFERRED = {
      repo: [780, 580],
      terminal: [660, 420],
      files: [640, 500],
      settings: [640, 580],
      about: [520, 580],
      calc: [330, 480],
      notes: [760, 500]
    };

    function appOrder() {
      return AT.appOrder || Object.keys(AT.apps);
    }

    // ------------------------------------------------------------- markup
    rootEl.innerHTML =
      '<div class="dt dotgrid aurora">' +
        '<div class="dt-surface" data-role="surface">' +
          '<div class="dt-icons" data-role="icons"></div>' +
          '<div class="dt-watermark">' +
            '<div class="dt-watermark-mark">AETHER</div>' +
            '<div class="dt-watermark-sub">Aurora ' + AT.VERSION + ' \u00b7 ' + AT.CODENAME + ' \u00b7 desktop</div>' +
          '</div>' +
          '<div data-role="windows"></div>' +
          '<div data-role="start-slot"></div>' +
        '</div>' +
        '<div class="dt-taskbar">' +
          '<button class="dt-start" data-role="start" aria-label="Start menu">' +
            AT.icon('aether', 20) + '<span>Aether</span>' +
          '</button>' +
          '<div class="dt-tasks" data-role="tasks"></div>' +
          '<div class="dt-clock">' +
            '<div class="dt-clock-text">' +
              '<div class="dt-clock-time" data-role="clock">--:--</div>' +
              '<div class="dt-clock-date" data-role="date">&nbsp;</div>' +
            '</div>' +
            '<button class="icon-btn" data-role="mode-switch" title="Switch to phone mode" aria-label="Switch to phone mode">' +
              AT.icon('phone', 20) +
            '</button>' +
          '</div>' +
        '</div>' +
      '</div>';

    var dtEl = AT.qs(rootEl, '.dt');
    var surfaceEl = AT.qs(rootEl, '[data-role="surface"]');
    var iconsEl = AT.qs(rootEl, '[data-role="icons"]');
    var windowsEl = AT.qs(rootEl, '[data-role="windows"]');
    var startSlot = AT.qs(rootEl, '[data-role="start-slot"]');
    var tasksEl = AT.qs(rootEl, '[data-role="tasks"]');
    var startBtn = AT.qs(rootEl, '[data-role="start"]');
    var clockEl = AT.qs(rootEl, '[data-role="clock"]');
    var dateEl = AT.qs(rootEl, '[data-role="date"]');

    // ------------------------------------------------------------- icons
    function renderIcons() {
      iconsEl.innerHTML = appOrder().map(function (id) {
        var app = AT.apps[id];
        if (!app) return '';
        return '<button class="dt-icon tone-' + (app.tone || 'cyan') + '" data-app="' + AT.esc(id) + '">' +
          '<span class="dt-icon-glyph">' + AT.icon(app.icon, 22) + '</span>' +
          '<span class="dt-icon-label">' + AT.esc(app.short || app.title) + '</span>' +
        '</button>';
      }).join('');
    }

    // ----------------------------------------------------------- windows
    function surfaceSize() {
      var rect = surfaceEl.getBoundingClientRect();
      return { width: rect.width || 800, height: rect.height || 480, rect: rect };
    }

    function cascadePosition(index, width, height) {
      var size = surfaceSize();
      var maxX = Math.max(8, size.width - width - 8);
      var maxY = Math.max(8, size.height - height - 8);
      var x = 22 + (index % 6) * 30;
      var y = 18 + (index % 6) * 26;
      return { x: Math.min(x, maxX), y: Math.min(y, maxY) };
    }

    function findWin(id) {
      for (var i = 0; i < wins.length; i++) if (wins[i].id === id) return wins[i];
      return null;
    }

    function focusWin(win) {
      if (!win) return;
      if (win.minimized) {
        win.minimized = false;
        win.el.classList.remove('minimized');
      }
      win.z = ++zSeq;
      win.el.style.zIndex = String(win.z);
      wins.forEach(function (item) { item.el.classList.toggle('focused', item === win); });
      focusedId = win.id;
      renderTasks();
    }

    function minimizeWin(win) {
      if (!win) return;
      win.minimized = true;
      win.el.classList.add('minimized');
      if (focusedId === win.id) {
        focusedId = null;
        win.el.classList.remove('focused');
        var next = wins.filter(function (item) { return !item.minimized; }).sort(function (a, b) { return b.z - a.z; })[0];
        if (next) focusWin(next);
      }
      renderTasks();
    }

    function toggleMaximize(win) {
      if (!win) return;
      if (win.maximized) {
        win.maximized = false;
        win.el.classList.remove('maximized');
        win.el.style.borderRadius = '';
        if (win.rect) {
          win.el.style.left = win.rect.x + 'px';
          win.el.style.top = win.rect.y + 'px';
          win.el.style.width = win.rect.width + 'px';
          win.el.style.height = win.rect.height + 'px';
        }
      } else {
        var box = win.el.getBoundingClientRect();
        var sRect = surfaceEl.getBoundingClientRect();
        win.rect = { x: box.left - sRect.left, y: box.top - sRect.top, width: box.width, height: box.height };
        win.maximized = true;
        win.el.classList.add('maximized');
        win.el.style.left = '0px';
        win.el.style.top = '0px';
        win.el.style.width = '100%';
        win.el.style.height = '100%';
        win.el.style.borderRadius = '0px';
      }
    }

    function closeWin(win) {
      if (!win) return;
      if (typeof win.dispose === 'function') {
        try { win.dispose(); } catch (e) { /* ignore */ }
      }
      if (win.el && win.el.parentNode) win.el.parentNode.removeChild(win.el);
      wins = wins.filter(function (item) { return item !== win; });
      if (focusedId === win.id) focusedId = null;
      var next = wins.filter(function (item) { return !item.minimized; }).sort(function (a, b) { return b.z - a.z; })[0];
      if (next) focusWin(next);
      renderTasks();
    }

    function makeDraggable(win) {
      var barEl = AT.qs(win.el, '[data-role="bar"]');
      if (!barEl) return;
      var drag = null;

      function begin(clientX, clientY) {
        var box = win.el.getBoundingClientRect();
        var sRect = surfaceEl.getBoundingClientRect();
        drag = {
          offsetX: clientX - box.left,
          offsetY: clientY - box.top,
          width: box.width,
          surfaceRect: sRect
        };
        win.el.classList.add('dragging');
      }

      function move(clientX, clientY) {
        if (!drag) return;
        var left = clientX - drag.surfaceRect.left - drag.offsetX;
        var top = clientY - drag.surfaceRect.top - drag.offsetY;
        var maxLeft = drag.surfaceRect.width - 120;
        var maxTop = drag.surfaceRect.height - 44;
        left = Math.max(-(drag.width - 120), Math.min(left, maxLeft));
        top = Math.max(0, Math.min(top, maxTop));
        win.el.style.left = Math.round(left) + 'px';
        win.el.style.top = Math.round(top) + 'px';
      }

      function end() {
        drag = null;
        win.el.classList.remove('dragging');
      }

      barEl.addEventListener('mousedown', function (ev) {
        if (win.maximized) return;
        if (ev.target && ev.target.closest && ev.target.closest('.win-btn')) return;
        ev.preventDefault();
        focusWin(win);
        begin(ev.clientX, ev.clientY);
        var onMove = function (e) { move(e.clientX, e.clientY); };
        var onUp = function () {
          document.removeEventListener('mousemove', onMove);
          document.removeEventListener('mouseup', onUp);
          end();
        };
        document.addEventListener('mousemove', onMove);
        document.addEventListener('mouseup', onUp);
      });

      barEl.addEventListener('touchstart', function (ev) {
        if (win.maximized) return;
        if (ev.target && ev.target.closest && ev.target.closest('.win-btn')) return;
        var touch = ev.touches[0];
        if (!touch) return;
        focusWin(win);
        begin(touch.clientX, touch.clientY);
        var onMove = function (e) {
          var t = e.touches[0];
          if (!t) return;
          if (e.cancelable) e.preventDefault();
          move(t.clientX, t.clientY);
        };
        var onEnd = function () {
          document.removeEventListener('touchmove', onMove);
          document.removeEventListener('touchend', onEnd);
          document.removeEventListener('touchcancel', onEnd);
          end();
        };
        document.addEventListener('touchmove', onMove, { passive: false });
        document.addEventListener('touchend', onEnd);
        document.addEventListener('touchcancel', onEnd);
      }, { passive: true });
    }

    function createWindow(appId) {
      var app = AT.apps[appId];
      if (!app) return null;
      var size = surfaceSize();
      var pref = PREFERRED[appId] || [640, 480];
      var width = Math.min(pref[0], Math.max(300, size.width - 60));
      var height = Math.min(pref[1], Math.max(200, size.height - 50));
      var pos = cascadePosition(wins.length, width, height);

      winSeq += 1;
      var win = {
        id: 'w' + winSeq,
        appId: appId,
        el: AT.h(
          '<div class="dt-win" data-win="w' + winSeq + '" data-app="' + AT.esc(appId) + '" ' +
            'style="left:' + pos.x + 'px;top:' + pos.y + 'px;width:' + width + 'px;height:' + height + 'px">' +
            '<div class="dt-win-bar" data-role="bar">' +
              '<div class="dt-win-title">' + AT.icon(app.icon, 16) + '<span>' + AT.esc(app.title) + '</span></div>' +
              '<div class="dt-win-btns">' +
                '<button class="win-btn" data-role="min" aria-label="Minimize">' + AT.icon('minimize', 17) + '</button>' +
                '<button class="win-btn" data-role="max" aria-label="Maximize">' + AT.icon('maximize', 16) + '</button>' +
                '<button class="win-btn close" data-role="close" aria-label="Close">' + AT.icon('close', 17) + '</button>' +
              '</div>' +
            '</div>' +
            '<div class="dt-win-body" data-role="host"></div>' +
          '</div>'
        ),
        minimized: false,
        maximized: false,
        rect: null,
        z: ++zSeq,
        dispose: null
      };

      windowsEl.appendChild(win.el);
      wins.push(win);
      makeDraggable(win);

      var host = AT.qs(win.el, '[data-role="host"]');
      try {
        var dispose = app.render(host, {
          mode: 'desktop',
          appId: appId,
          open: openApp,
          close: function () { closeWin(win); },
          toast: AT.toast,
          shell: api
        });
        win.dispose = typeof dispose === 'function' ? dispose : null;
      } catch (error) {
        host.innerHTML = '<div class="empty">' + AT.icon('warn', 26) +
          '<div>This app crashed.</div><div class="small">' + AT.esc(String((error && error.message) || error)) + '</div></div>';
      }

      win.el.addEventListener('mousedown', function () { focusWin(win); });
      win.el.addEventListener('touchstart', function () { focusWin(win); }, { passive: true });

      AT.on(win.el, 'click', '[data-role="min"]', function () { minimizeWin(win); });
      AT.on(win.el, 'click', '[data-role="max"]', function () { toggleMaximize(win); });
      AT.on(win.el, 'click', '[data-role="close"]', function () { closeWin(win); });

      focusWin(win);
      renderTasks();
      return win;
    }

    function openApp(appId) {
      if (disposed || !AT.apps[appId]) return;
      closeStartMenu();
      var existing = wins.filter(function (item) { return item.appId === appId; })[0];
      if (existing) {
        focusWin(existing);
        return;
      }
      createWindow(appId);
    }

    // --------------------------------------------------------- taskbar
    function renderTasks() {
      if (!wins.length) {
        tasksEl.innerHTML = '<span class="dt-tasks-empty">No windows open \u00b7 click an icon to launch</span>';
        return;
      }
      tasksEl.innerHTML = wins.map(function (win) {
        var app = AT.apps[win.appId] || { title: win.appId, icon: 'grid' };
        var active = win.id === focusedId && !win.minimized;
        return '<button class="dt-task' + (active ? ' active' : '') + '" data-win-id="' + win.id + '">' +
          AT.icon(app.icon, 16) +
          '<span class="dt-task-name">' + AT.esc(app.title) + '</span>' +
        '</button>';
      }).join('');
    }

    // ------------------------------------------------------- start menu
    function renderStartMenu() {
      var items = appOrder().map(function (id) {
        var app = AT.apps[id];
        if (!app) return '';
        return '<button class="dt-startmenu-item" data-app="' + AT.esc(id) + '">' +
          AT.icon(app.icon, 21) + '<span>' + AT.esc(app.short || app.title) + '</span>' +
        '</button>';
      }).join('');
      startSlot.innerHTML =
        '<div class="dt-startmenu" data-role="startmenu">' +
          '<div class="dt-startmenu-head">' +
            '<span class="dt-startmenu-title">Aether Linux</span>' +
            '<span class="dt-startmenu-ver">Aurora ' + AT.VERSION + ' \u00b7 ' + AT.CODENAME + '</span>' +
          '</div>' +
          '<div class="dt-startmenu-grid">' + items + '</div>' +
          '<div class="dt-startmenu-foot">' +
            '<span>' + Object.keys(AT.repo.installedMap()).length + ' packages installed</span>' +
            '<span class="spacer"></span>' +
            '<span>com.aether.linux</span>' +
          '</div>' +
        '</div>';
    }

    function openStartMenu() {
      startOpen = true;
      startBtn.classList.add('open');
      renderStartMenu();
    }

    function closeStartMenu() {
      startOpen = false;
      startBtn.classList.remove('open');
      startSlot.innerHTML = '';
    }

    function toggleStartMenu() {
      if (startOpen) closeStartMenu(); else openStartMenu();
    }

    // ---------------------------------------------------------------- clock
    function tickClock() {
      var now = new Date();
      clockEl.textContent = AT.fmtClock(now);
      dateEl.textContent = AT.fmtDate(now);
    }

    // --------------------------------------------------------------- events
    AT.on(rootEl, 'click', '[data-app]', function (ev, el) {
      // desktop icons and start menu entries
      if (!el.closest('.dt-icons') && !el.closest('.dt-startmenu')) return;
      openApp(el.getAttribute('data-app'));
    });

    AT.on(tasksEl, 'click', '.dt-task', function (ev, btn) {
      var win = findWin(btn.getAttribute('data-win-id'));
      if (!win) return;
      if (win.minimized) { focusWin(win); return; }
      if (focusedId === win.id) minimizeWin(win);
      else focusWin(win);
    });

    var unbindStart = AT.on(rootEl, 'click', '[data-role="start"]', function (ev) {
      ev.stopPropagation();
      toggleStartMenu();
    });

    var unbindMode = AT.on(rootEl, 'click', '[data-role="mode-switch"]', function () {
      if (typeof AT.setMode === 'function') AT.setMode('phone', { animate: true });
    });

    function onDocumentDown(ev) {
      if (!startOpen) return;
      var target = ev.target;
      if (target && target.closest && (target.closest('.dt-startmenu') || target.closest('[data-role="start"]'))) return;
      closeStartMenu();
    }
    document.addEventListener('mousedown', onDocumentDown);
    document.addEventListener('touchstart', onDocumentDown, { passive: true });

    function onKeyDown(ev) {
      if (ev.key === 'Escape' && startOpen) closeStartMenu();
    }
    document.addEventListener('keydown', onKeyDown);

    function onResize() {
      var size = surfaceSize();
      wins.forEach(function (win) {
        if (win.maximized) return;
        var box = win.el.getBoundingClientRect();
        var sRect = surfaceEl.getBoundingClientRect();
        var left = box.left - sRect.left;
        var top = box.top - sRect.top;
        if (left > size.width - 80) win.el.style.left = Math.max(0, size.width - 80 - box.width) + 'px';
        if (top > size.height - 44) win.el.style.top = Math.max(0, size.height - 44) + 'px';
      });
    }
    window.addEventListener('resize', onResize);

    // ----------------------------------------------------------------- boot
    renderIcons();
    renderTasks();
    tickClock();
    timers.push(setInterval(tickClock, 5000));
    timers.push(setInterval(function () {
      if (startOpen) renderStartMenu();
    }, 4000));

    // ------------------------------------------------------------------ api
    var api = {
      mode: 'desktop',
      openApp: openApp,
      goHome: function () { closeStartMenu(); return true; },
      back: function () {
        if (startOpen) { closeStartMenu(); return true; }
        return false;
      },
      setNav: function () { /* navigation style only applies to the phone shell */ },
      refreshHome: function () { if (startOpen) renderStartMenu(); },
      currentApp: function () { return focusedId; },
      windowCount: function () { return wins.length; },
      destroy: function () {
        disposed = true;
        wins.slice().forEach(function (win) {
          if (typeof win.dispose === 'function') {
            try { win.dispose(); } catch (e) { /* ignore */ }
          }
        });
        wins = [];
        unbindStart();
        unbindMode();
        document.removeEventListener('mousedown', onDocumentDown);
        document.removeEventListener('touchstart', onDocumentDown);
        document.removeEventListener('keydown', onKeyDown);
        window.removeEventListener('resize', onResize);
        timers.forEach(clearInterval);
        timers = [];
        rootEl.innerHTML = '';
      }
    };

    return api;
  };

})(typeof window !== 'undefined' ? window : globalThis);
