/* =====================================================================
   Aether Linux for Android - main.js
   Boot flow: launch screen (Phone / Desktop chooser) -> shell mount,
   mode switching (including the Android orientation request), the global
   hardware back handler and first-run repository loading.
   ===================================================================== */
(function (root) {
  'use strict';

  var AT = root.AT;
  if (!AT) return;

  // Launcher order shared by both shells.
  AT.appOrder = ['repo', 'terminal', 'files', 'notes', 'calc', 'settings', 'about'];

  AT.activeShell = null;
  var appEl = null;
  var splashUnbind = null;

  // ------------------------------------------------------------- splash
  function renderSplash() {
    if (splashUnbind) { splashUnbind(); splashUnbind = null; }
    appEl.className = 'app-root mode-splash';
    appEl.innerHTML = '';

    var splash = AT.h(
      '<div class="splash dotgrid aurora">' +
        '<div class="splash-inner">' +
          '<div class="logo-mark">' +
            '<div class="logo-ring"></div>' +
            '<div class="logo-ring"></div>' +
            '<div class="logo-core">A</div>' +
          '</div>' +
          '<div class="splash-title">Aether</div>' +
          '<div class="splash-sub">Linux for Android \u00b7 Aurora ' + AT.VERSION + ' \u00b7 "' + AT.CODENAME + '"</div>' +
          '<div class="splash-actions">' +
            '<button class="mode-btn phone" data-mode="phone">' +
              '<span class="mode-ico">' + AT.icon('phone', 26) + '</span>' +
              '<span class="mode-name">Phone</span>' +
              '<span class="mode-desc">Portrait shell with gestures and 3-button navigation</span>' +
            '</button>' +
            '<button class="mode-btn desktop" data-mode="desktop">' +
              '<span class="mode-ico">' + AT.icon('monitor', 26) + '</span>' +
              '<span class="mode-name">Desktop</span>' +
              '<span class="mode-desc">Landscape Aurora desktop with taskbar and windows</span>' +
            '</button>' +
          '</div>' +
        '</div>' +
        '<div class="splash-foot">Version ' + AT.VERSION + ' \u00b7 build ' + AT.BUILD +
          ' \u00b7 com.aether.linux \u00b7 package sources: GitHub / Gitee</div>' +
      '</div>'
    );
    appEl.appendChild(splash);

    splashUnbind = AT.on(splash, 'click', '[data-mode]', function (ev, btn) {
      AT.setMode(btn.getAttribute('data-mode'), { animate: false, silent: true });
    });
  }

  // -------------------------------------------------------------- shells
  function destroyShell() {
    if (AT.activeShell && typeof AT.activeShell.destroy === 'function') {
      try { AT.activeShell.destroy(); } catch (e) { /* ignore */ }
    }
    AT.activeShell = null;
  }

  function mountShell(mode) {
    destroyShell();
    if (splashUnbind) { splashUnbind(); splashUnbind = null; }
    appEl.className = 'app-root mode-' + mode;
    appEl.innerHTML = '';
    document.documentElement.style.setProperty('--nav-h', mode === 'phone' ? '60px' : '0px');
    if (mode === 'desktop') {
      AT.activeShell = AT.DesktopShell(appEl);
    } else {
      AT.activeShell = AT.PhoneShell(appEl);
    }
    // Phone -> portrait, Desktop -> landscape (MainActivity.setRequestedOrientation)
    AT.bridge.setOrientation(mode);
  }

  /**
   * Switch shell mode. Persists the choice and asks Android to rotate.
   */
  AT.setMode = function (mode, options) {
    if (mode !== 'phone' && mode !== 'desktop') return;
    var opts = options || {};
    var previous = AT.store.get('aether.mode', null);
    if (previous === mode && AT.activeShell) return;
    AT.store.set('aether.mode', mode);
    mountShell(mode);
    if (!opts.silent) {
      AT.toast(mode === 'desktop' ? 'Desktop mode \u00b7 landscape' : 'Phone mode \u00b7 portrait', 'info', 1700);
    }
  };

  AT.showSplash = function () {
    destroyShell();
    AT.bridge.setOrientation('auto');
    document.documentElement.style.setProperty('--nav-h', '0px');
    renderSplash();
  };

  // --------------------------------------------------------- hardware back
  root.aetherBack = function () {
    try {
      if (AT.activeShell && typeof AT.activeShell.back === 'function') {
        return AT.activeShell.back() ? true : false;
      }
    } catch (e) {
      return false;
    }
    return false;
  };

  // --------------------------------------------------------------- boot
  function boot() {
    appEl = document.getElementById('app');
    if (!appEl) return;

    // Global safety net: keep the UI alive and tell the user what broke.
    root.addEventListener('error', function (event) {
      var message = event && event.message ? event.message : 'unknown error';
      AT.toast('UI error: ' + message, 'err', 3200);
    });

    // localStorage registry must mirror what is really in files/pkgs
    try { AT.repo.reconcile(); } catch (e) { /* ignore */ }

    // Load both indexes in the background: GitHub raw -> Gitee -> offline list.
    AT.repo.loadAll().catch(function () { /* the engine never rejects, but be safe */ });

    var stored = AT.store.get('aether.mode', null);
    if (stored === 'phone' || stored === 'desktop') {
      mountShell(stored);
    } else {
      AT.bridge.setOrientation('auto');
      renderSplash();
    }

    // WebView can drop the requested orientation after backgrounding.
    document.addEventListener('visibilitychange', function () {
      if (!document.hidden && AT.activeShell && AT.activeShell.mode) {
        AT.bridge.setOrientation(AT.activeShell.mode);
      }
    });
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', boot);
  } else {
    boot();
  }

})(typeof window !== 'undefined' ? window : globalThis);
