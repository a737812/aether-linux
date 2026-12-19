/* =====================================================================
   Aether Linux for Android - phone.js
   Portrait shell: status bar, launcher, app screens, 3-button navigation
   and full-screen gestures (edge swipe back / bottom swipe home /
   bottom swipe + pause or bottom-middle swipe for recents).
   ===================================================================== */
(function (root) {
  'use strict';

  var AT = root.AT = root.AT || {};

  function appOrder() {
    return AT.appOrder || Object.keys(AT.apps);
  }

  AT.PhoneShell = function (rootEl) {
    var stack = [];        // open app screens, last = visible
    var recents = [];      // most recently used app ids
    var recentsOpen = false;
    var navMode = AT.store.get('aether.nav', 'both');
    var disposed = false;
    var currentDispose = null;
    var timers = [];
    var sym = null;        // current gesture state

    // ------------------------------------------------------------- markup
    rootEl.innerHTML =
      '<div class="phone dotgrid aurora">' +
        '<div class="ph-status">' +
          '<div class="ph-status-l">' +
            '<span class="ph-brand">AETHER</span>' +
            '<span class="ph-brand-sub">AURORA</span>' +
          '</div>' +
          '<div class="ph-status-c" data-role="status-clock">--:--</div>' +
          '<div class="ph-status-r">' +
            '<button class="ph-mode-btn" data-role="mode-switch" aria-label="Switch to desktop mode">' +
              AT.icon('monitor', 15) + '<span>Desktop</span>' +
            '</button>' +
          '</div>' +
        '</div>' +

        '<div class="ph-body" data-role="body">' +
          '<div class="ph-home" data-role="home">' +
            '<div class="ph-home-scroll scroll">' +
              '<div class="ph-hero">' +
                '<div class="ph-hero-mark">A</div>' +
                '<div>' +
                  '<div class="ph-hero-title">Aether Linux</div>' +
                  '<div class="ph-hero-sub">Aurora ' + AT.VERSION + ' \u00b7 ' + AT.CODENAME + ' \u00b7 handheld edition</div>' +
                '</div>' +
              '</div>' +
              '<div class="ph-clock">' +
                '<div class="ph-clock-time" data-role="home-clock">--:--</div>' +
                '<div class="ph-clock-date" data-role="home-date">&nbsp;</div>' +
              '</div>' +
              '<div class="ph-chips" data-role="home-chips"></div>' +
              '<div class="section-title">Applications</div>' +
              '<div class="ph-grid" data-role="home-grid"></div>' +
            '</div>' +
          '</div>' +
          '<div data-role="screen-slot"></div>' +
          '<div data-role="recents-slot"></div>' +
          '<div class="gesture-hint" data-role="hint"></div>' +
          '<div class="edge-flash left" data-role="edge-left"></div>' +
          '<div class="edge-flash right" data-role="edge-right"></div>' +
        '</div>' +

        '<div class="ph-nav" data-role="nav">' +
          '<button class="nav-btn" data-nav="back" aria-label="Back">' + AT.icon('back', 22) + '</button>' +
          '<button class="nav-btn" data-nav="home" aria-label="Home">' + AT.icon('home', 22) + '</button>' +
          '<button class="nav-btn" data-nav="recents" aria-label="Recent apps">' + AT.icon('recents', 20) + '</button>' +
        '</div>' +
        '<div class="gesture-pill" data-role="pill"></div>' +
      '</div>';

    var phoneEl = AT.qs(rootEl, '.phone');
    var screenSlot = AT.qs(rootEl, '[data-role="screen-slot"]');
    var recentsSlot = AT.qs(rootEl, '[data-role="recents-slot"]');
    var homeEl = AT.qs(rootEl, '[data-role="home"]');
    var navEl = AT.qs(rootEl, '[data-role="nav"]');
    var pillEl = AT.qs(rootEl, '[data-role="pill"]');
    var hintEl = AT.qs(rootEl, '[data-role="hint"]');
    var edgeLeft = AT.qs(rootEl, '[data-role="edge-left"]');
    var edgeRight = AT.qs(rootEl, '[data-role="edge-right"]');
    var gridEl = AT.qs(rootEl, '[data-role="home-grid"]');
    var chipsEl = AT.qs(rootEl, '[data-role="home-chips"]');
    var statusClock = AT.qs(rootEl, '[data-role="status-clock"]');
    var homeClock = AT.qs(rootEl, '[data-role="home-clock"]');
    var homeDate = AT.qs(rootEl, '[data-role="home-date"]');

    // ---------------------------------------------------------- launcher
    function renderGrid() {
      gridEl.innerHTML = appOrder().map(function (id) {
        var app = AT.apps[id];
        if (!app) return '';
        return '<button class="ph-tile tone-' + (app.tone || 'cyan') + '" data-app="' + AT.esc(id) + '">' +
          '<span class="ph-tile-glyph">' + AT.icon(app.icon, 22) + '</span>' +
          '<span class="ph-tile-name">' + AT.esc(app.short || app.title) + '</span>' +
          '<span class="ph-tile-sub">' + AT.esc(app.subtitle || '') + '</span>' +
        '</button>';
      }).join('');
    }

    function renderChips() {
      var chips = AT.SOURCE_IDS.map(function (id) {
        var state = AT.repo.state[id];
        var count = state && state.packages ? state.packages.length : 0;
        var origin = !state ? 'idle' : state.status === 'loading' ? 'loading'
          : state.origin === 'github' ? 'github'
          : state.origin === 'gitee' ? 'gitee'
          : state.origin === 'offline' ? 'offline list' : state.status;
        var dot = state && (state.status === 'offline' || state.origin === 'offline') ? 'warn' : 'ok';
        return '<span class="ph-chip"><span class="dot ' + dot + '"></span>' +
          AT.esc(AT.sources[id].label) + ' <b>' + count + '</b> \u00b7 ' + AT.esc(origin) + '</span>';
      }).join('');
      var installed = Object.keys(AT.repo.installedMap()).length;
      chips += '<span class="ph-chip"><span class="dot cyan"></span>Installed <b>' + installed + '</b></span>';
      chipsEl.innerHTML = chips;
    }

    function tickClock() {
      var now = new Date();
      statusClock.textContent = AT.fmtClock(now);
      homeClock.textContent = AT.fmtClock(now);
      homeDate.textContent = AT.fmtDate(now);
    }

    // ---------------------------------------------------------- screens
    function appCtx(appId) {
      return {
        mode: 'phone',
        appId: appId,
        open: openApp,
        close: back,
        toast: AT.toast,
        shell: api
      };
    }

    function showHome() {
      homeEl.style.display = '';
      screenSlot.innerHTML = '';
    }

    function disposeCurrent() {
      if (typeof currentDispose === 'function') {
        try { currentDispose(); } catch (e) { /* ignore */ }
      }
      currentDispose = null;
    }

    function renderScreen() {
      disposeCurrent();
      var appId = stack[stack.length - 1];
      if (!appId) { showHome(); return; }
      var app = AT.apps[appId];
      if (!app) { stack.pop(); showHome(); return; }
      homeEl.style.display = 'none';
      screenSlot.innerHTML = '';
      var screen = AT.h(
        '<div class="ph-screen" data-app="' + AT.esc(appId) + '">' +
          '<div class="appbar">' +
            '<button class="icon-btn" data-role="back" aria-label="Back">' + AT.icon('back', 22) + '</button>' +
            '<div class="appbar-title">' + AT.esc(app.title) + '</div>' +
            '<div class="appbar-actions"></div>' +
          '</div>' +
          '<div class="app-body" data-role="host"></div>' +
        '</div>'
      );
      screenSlot.appendChild(screen);
      var host = AT.qs(screen, '[data-role="host"]');
      try {
        var dispose = app.render(host, appCtx(appId));
        currentDispose = typeof dispose === 'function' ? dispose : null;
      } catch (error) {
        host.innerHTML = '<div class="empty">' + AT.icon('warn', 26) +
          '<div>This app crashed.</div><div class="small">' + AT.esc(String((error && error.message) || error)) + '</div></div>';
        currentDispose = null;
      }
    }

    function openApp(appId) {
      if (disposed || !AT.apps[appId]) return;
      var existing = recents.indexOf(appId);
      if (existing >= 0) recents.splice(existing, 1);
      recents.unshift(appId);
      if (recents.length > 8) recents.length = 8;
      stack.push(appId);
      if (stack.length > 12) stack.shift();
      closeRecents();
      renderScreen();
    }

    function goHome() {
      if (!stack.length) {
        if (recentsOpen) closeRecents();
        return false;
      }
      stack.length = 0;
      closeRecents();
      renderScreen();
      return true;
    }

    function back() {
      if (recentsOpen) { closeRecents(); return true; }
      if (stack.length) {
        stack.pop();
        renderScreen();
        return true;
      }
      return false;
    }

    // ---------------------------------------------------------- recents
    function renderRecents() {
      var current = stack[stack.length - 1];
      var cards = recents.length ? recents.map(function (id) {
        var app = AT.apps[id];
        if (!app) return '';
        return '<div class="recents-card' + (id === current ? ' current' : '') + '" data-app="' + AT.esc(id) + '">' +
          '<div class="recents-glyph">' + AT.icon(app.icon, 20) + '</div>' +
          '<div class="recents-main">' +
            '<div class="recents-name">' + AT.esc(app.title) + '</div>' +
            '<div class="recents-sub">' + AT.esc(app.subtitle || '') + (id === current ? ' \u00b7 active' : '') + '</div>' +
          '</div>' +
          '<button class="icon-btn" data-close="' + AT.esc(id) + '" aria-label="Close ' + AT.esc(app.title) + '">' +
            AT.icon('close', 19) + '</button>' +
        '</div>';
      }).join('') : '<div class="empty">' + AT.icon('recents', 26) + '<div>No recent apps</div></div>';

      recentsSlot.innerHTML =
        '<div class="ph-recents">' +
          '<div class="ph-recents-head">' +
            '<span class="ph-recents-title">Recent apps</span>' +
            '<span class="spacer"></span>' +
            '<button class="btn small ghost" data-role="clear-recents">Clear all</button>' +
          '</div>' +
          '<div class="ph-recents-list scroll">' + cards + '</div>' +
        '</div>';
    }

    function openRecents() {
      recentsOpen = true;
      renderRecents();
    }

    function closeRecents() {
      recentsOpen = false;
      recentsSlot.innerHTML = '';
    }

    function toggleRecents() {
      if (recentsOpen) closeRecents(); else openRecents();
    }

    // ---------------------------------------------------------- navigation
    function applyNav() {
      var showButtons = navMode !== 'gestures';
      navEl.style.display = showButtons ? 'flex' : 'none';
      pillEl.style.display = navMode === 'buttons' ? 'none' : 'block';
      document.documentElement.style.setProperty('--nav-h', showButtons ? '60px' : '0px');
    }

    function setNav(mode) {
      navMode = mode === 'gestures' || mode === 'buttons' ? mode : 'both';
      applyNav();
    }

    // ---------------------------------------------------------- gestures
    function hint(text) {
      hintEl.innerHTML = AT.esc(text);
      hintEl.classList.add('show');
    }

    function hideHint() {
      hintEl.classList.remove('show');
    }

    function flashEdge(side, on) {
      var el = side === 'left' ? edgeLeft : edgeRight;
      if (!el) return;
      el.classList.toggle('show', !!on);
    }

    function pillActive(on) {
      if (pillEl) pillEl.classList.toggle('active', !!on);
    }

    function gesturesEnabled() {
      return navMode !== 'buttons';
    }

    function onTouchStart(ev) {
      if (disposed || !gesturesEnabled()) return;
      if (document.querySelector('.modal-backdrop')) return;
      if (ev.touches.length !== 1) return;
      var touch = ev.touches[0];
      var rect = phoneEl.getBoundingClientRect();
      var x = touch.clientX - rect.left;
      var y = touch.clientY - rect.top;
      var width = rect.width;
      var height = rect.height;
      var now = Date.now();
      sym = null;
      if (x <= 22) {
        sym = { kind: 'edge', side: 'left', x0: x, y0: y, t0: now, lastMove: now, armed: false, width: width };
      } else if (x >= width - 22) {
        sym = { kind: 'edge', side: 'right', x0: x, y0: y, t0: now, lastMove: now, armed: false, width: width };
      } else if (y >= height - 30) {
        sym = { kind: 'bottom', x0: x, y0: y, t0: now, lastMove: now, armed: false, width: width };
      }
    }

    function onTouchMove(ev) {
      if (!sym || disposed) return;
      var touch = ev.touches[0];
      if (!touch) return;
      var rect = phoneEl.getBoundingClientRect();
      var x = touch.clientX - rect.left;
      var y = touch.clientY - rect.top;
      var dx = x - sym.x0;
      var dy = y - sym.y0;
      var sinceLastMove = Date.now() - sym.lastMove;
      sym.lastMove = Date.now();

      if (sym.kind === 'edge') {
        var outward = sym.side === 'left' ? dx : -dx;
        if (!sym.armed && outward > 22 && Math.abs(dy) < 64) {
          sym.armed = true;
          flashEdge(sym.side, true);
          hint('\u25c1 Back');
          pillActive(false);
        }
        if (sym.armed) {
          if (ev.cancelable) ev.preventDefault();
          if (outward < 8) { sym.armed = false; flashEdge(sym.side, false); hideHint(); }
        }
      } else if (sym.kind === 'bottom') {
        if (!sym.armed && dy < -16) {
          sym.armed = true;
          pillActive(true);
          hint('\u25cb Home');
        }
        if (sym.armed) {
          if (ev.cancelable) ev.preventDefault();
          var center = sym.x0;
          var middle = center > sym.width * 0.28 && center < sym.width * 0.72;
          var paused = Date.now() - sym.lastMove > 140;
          hint(dy < -110 || middle || paused ? '\u25a1 Recents' : '\u25cb Home');
        }
      }
    }

    function finishGesture(ev) {
      if (!sym) return;
      var current = sym;
      sym = null;
      var point = (ev.changedTouches && ev.changedTouches[0]) || null;
      var rect = phoneEl.getBoundingClientRect();
      var x = point ? point.clientX - rect.left : current.x0;
      var y = point ? point.clientY - rect.top : current.y0;
      var dx = x - current.x0;
      var dy = y - current.y0;
      var duration = Date.now() - current.t0;
      var held = Date.now() - current.lastMove;

      hideHint();
      pillActive(false);
      flashEdge('left', false);
      flashEdge('right', false);

      if (!current.armed) {
        // quick tap on the bottom strip still behaves like a tap (e.g. nav buttons)
        return;
      }

      if (current.kind === 'edge') {
        var outward = current.side === 'left' ? dx : -dx;
        if (outward > 70 && duration < 700) back();
        return;
      }

      if (current.kind === 'bottom') {
        if (dy > -60) return;
        var middle = current.x0 > current.width * 0.28 && current.x0 < current.width * 0.72;
        var longPause = held > 180;
        if (middle || longPause || dy < -170) openRecents();
        else if (stack.length) goHome();
        else openRecents();
      }
    }

    // ------------------------------------------------------------- events
    var unbindHomeGrid = AT.on(gridEl, 'click', '[data-app]', function (ev, btn) {
      openApp(btn.getAttribute('data-app'));
    });

    var unbindNav = AT.on(navEl, 'click', '[data-nav]', function (ev, btn) {
      var action = btn.getAttribute('data-nav');
      if (action === 'back') back();
      else if (action === 'home') goHome();
      else if (action === 'recents') toggleRecents();
    });

    var unbindScreen = AT.on(screenSlot, 'click', '[data-role="back"]', function () { back(); });

    var unbindRecents = AT.on(recentsSlot, 'click', '[data-close]', function (ev, btn) {
      var id = btn.getAttribute('data-close');
      var index = recents.indexOf(id);
      if (index >= 0) recents.splice(index, 1);
      if (stack[stack.length - 1] === id) {
        stack = stack.filter(function (item) { return item !== id; });
        renderScreen();
      }
      if (recents.length) renderRecents(); else closeRecents();
    });

    var unbindRecentsOpen = AT.on(recentsSlot, 'click', '.recents-card', function (ev, card) {
      if (ev.target && ev.target.closest('[data-close]')) return;
      openApp(card.getAttribute('data-app'));
    });

    var unbindRecentsClear = AT.on(recentsSlot, 'click', '[data-role="clear-recents"]', function () {
      recents = [];
      closeRecents();
    });

    var unbindMode = AT.on(rootEl, 'click', '[data-role="mode-switch"]', function () {
      if (typeof AT.setMode === 'function') AT.setMode('desktop', { animate: true });
    });

    phoneEl.addEventListener('touchstart', onTouchStart, { passive: true });
    phoneEl.addEventListener('touchmove', onTouchMove, { passive: false });
    phoneEl.addEventListener('touchend', finishGesture, { passive: true });
    phoneEl.addEventListener('touchcancel', function () {
      sym = null;
      hideHint();
      pillActive(false);
      flashEdge('left', false);
      flashEdge('right', false);
    }, { passive: true });

    // ------------------------------------------------------------- timers
    function startTimers() {
      tickClock();
      timers.push(setInterval(tickClock, 5000));
      timers.push(setInterval(function () {
        if (!recentsOpen) renderChips();
      }, 4000));
    }

    var offRepoChange = AT.repo.on('change', renderChips);
    var offInstalled = AT.repo.on('installed', renderChips);

    renderGrid();
    renderChips();
    applyNav();
    startTimers();
    showHome();

    // ---------------------------------------------------------------- api
    var api = {
      mode: 'phone',
      openApp: openApp,
      goHome: goHome,
      back: back,
      openRecents: openRecents,
      closeRecents: closeRecents,
      setNav: setNav,
      refreshHome: function () { renderChips(); renderGrid(); tickClock(); },
      currentApp: function () { return stack[stack.length - 1] || null; },
      destroy: function () {
        disposed = true;
        disposeCurrent();
        unbindHomeGrid(); unbindNav(); unbindScreen(); unbindRecents();
        unbindRecentsOpen(); unbindRecentsClear(); unbindMode();
        offRepoChange(); offInstalled();
        timers.forEach(clearInterval);
        timers = [];
        document.documentElement.style.setProperty('--nav-h', '0px');
        rootEl.innerHTML = '';
      }
    };

    return api;
  };

})(typeof window !== 'undefined' ? window : globalThis);
