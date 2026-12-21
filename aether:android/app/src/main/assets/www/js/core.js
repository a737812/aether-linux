/* =====================================================================
   Aether Linux for Android - core.js
   Utilities, persistent store, toasts, modal, SVG icon set and the
   wrapper around the Java side (window.Aether -> AT.bridge).
   Aether Linux 2.6.0 "Nebula" edition.
   ===================================================================== */
(function (root) {
  'use strict';

  var AT = root.AT = root.AT || {};

  AT.VERSION = '2.6.0';
  AT.CODENAME = 'Nebula';
  AT.BUILD = 3;

  // ------------------------------------------------- tiny ES5-safe polyfills
  // Old Android System WebViews (Chrome 37 on Android 5) lack these.
  if (typeof Element !== 'undefined' && !Element.prototype.closest) {
    Element.prototype.closest = function (selector) {
      var node = this;
      while (node && node.nodeType === 1) {
        if ((node.matches || node.webkitMatchesSelector || node.msMatchesSelector ||
             function (s) { return Array.prototype.indexOf.call(document.querySelectorAll(s), node) >= 0; }).call(node, selector)) {
          return node;
        }
        node = node.parentElement;
      }
      return null;
    };
  }
  if (typeof String.prototype.padStart !== 'function') {
    String.prototype.padStart = function (length, fill) {
      var text = String(this);
      var pad = fill === undefined ? ' ' : String(fill);
      while (text.length < length) text = pad + text;
      return text.slice(-Math.max(length, String(this).length));
    };
  }

  // ---------------------------------------------------------------- DOM
  AT.esc = function (value) {
    return String(value === null || value === undefined ? '' : value)
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;')
      .replace(/'/g, '&#39;');
  };

  AT.h = function (html) {
    var tpl = document.createElement('template');
    tpl.innerHTML = String(html).trim();
    return tpl.content.firstElementChild;
  };

  AT.frag = function (html) {
    var tpl = document.createElement('template');
    tpl.innerHTML = String(html).trim();
    return tpl.content;
  };

  AT.qs = function (scope, sel) { return scope ? scope.querySelector(sel) : null; };
  AT.qsa = function (scope, sel) {
    return scope ? Array.prototype.slice.call(scope.querySelectorAll(sel)) : [];
  };

  /** Delegated event binding. Returns an unbind function. */
  AT.on = function (scope, type, selector, handler, options) {
    if (!scope) return function () {};
    function listener(ev) {
      var target = ev.target;
      if (!target || typeof target.closest !== 'function') return;
      var hit = target.closest(selector);
      if (hit && scope.contains(hit)) handler(ev, hit);
    }
    scope.addEventListener(type, listener, options || false);
    return function () { scope.removeEventListener(type, listener, options || false); };
  };

  // ------------------------------------------------------------ formats
  AT.pad2 = function (n) { return (n < 10 ? '0' : '') + n; };

  AT.fmtClock = function (date) {
    var d = date || new Date();
    return AT.pad2(d.getHours()) + ':' + AT.pad2(d.getMinutes());
  };

  AT.fmtClockSec = function (date) {
    var d = date || new Date();
    return AT.fmtClock(d) + ':' + AT.pad2(d.getSeconds());
  };

  AT.fmtDate = function (date) {
    var d = date || new Date();
    var days = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];
    var months = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
    return days[d.getDay()] + ' ' + d.getDate() + ' ' + months[d.getMonth()];
  };

  AT.fmtDateTime = function (date) {
    var d = date || new Date();
    return AT.fmtDate(d) + ' ' + AT.fmtClock(d) + ':' + AT.pad2(d.getSeconds());
  };

  AT.fmtBytes = function (bytes) {
    var n = Number(bytes) || 0;
    if (n < 1024) return n + ' B';
    if (n < 1024 * 1024) return (n / 1024).toFixed(1) + ' KB';
    if (n < 1024 * 1024 * 1024) return (n / (1024 * 1024)).toFixed(1) + ' MB';
    return (n / (1024 * 1024 * 1024)).toFixed(2) + ' GB';
  };

  AT.fmtAgo = function (timestamp) {
    if (!timestamp) return '';
    var s = Math.max(0, Math.floor((Date.now() - timestamp) / 1000));
    if (s < 60) return s + 's ago';
    if (s < 3600) return Math.floor(s / 60) + 'm ago';
    if (s < 86400) return Math.floor(s / 3600) + 'h ago';
    return Math.floor(s / 86400) + 'd ago';
  };

  AT.shortHash = function (hash) {
    var h = String(hash || '');
    if (h.length <= 12) return h;
    return h.slice(0, 8) + '\u2026' + h.slice(-4);
  };

  AT.sleep = function (ms) {
    return new Promise(function (resolve) { setTimeout(resolve, ms || 0); });
  };

  // ------------------------------------------------------------ storage
  // localStorage can throw (private mode / quota). Fall back to memory.
  var memoryStore = {};

  AT.store = {
    get: function (key, fallback) {
      try {
        var raw = root.localStorage.getItem(key);
        if (raw === null || raw === undefined) {
          return Object.prototype.hasOwnProperty.call(memoryStore, key) ? memoryStore[key] : fallback;
        }
        return JSON.parse(raw);
      } catch (e) {
        return Object.prototype.hasOwnProperty.call(memoryStore, key) ? memoryStore[key] : fallback;
      }
    },
    set: function (key, value) {
      memoryStore[key] = value;
      try { root.localStorage.setItem(key, JSON.stringify(value)); } catch (e) { /* memory only */ }
      return value;
    },
    remove: function (key) {
      delete memoryStore[key];
      try { root.localStorage.removeItem(key); } catch (e) { /* ignore */ }
    }
  };

  // -------------------------------------------------------------- toast
  AT.toast = function (message, kind, ms) {
    var layer = document.getElementById('toast-layer');
    if (!layer) return;
    var el = document.createElement('div');
    el.className = 'toast toast-' + (kind || 'info');
    el.innerHTML = '<span class="toast-dot"></span><span class="toast-msg">' + AT.esc(message) + '</span>';
    layer.appendChild(el);
    while (layer.children.length > 3) {
      layer.removeChild(layer.firstElementChild);
    }
    setTimeout(function () {
      el.classList.add('toast-out');
      setTimeout(function () {
        if (el.parentNode) el.parentNode.removeChild(el);
      }, 320);
    }, ms || 2400);
  };

  // -------------------------------------------------------------- modal
  /**
   * AT.modal({ title, icon, html, checkbox, actions:[{label, kind, value}] })
   * resolves with { value, checked } or null when dismissed.
   */
  AT.modal = function (options) {
    return new Promise(function (resolve) {
      var opts = options || {};
      var backdrop = document.createElement('div');
      backdrop.className = 'modal-backdrop';

      var actionsHtml = '';
      (opts.actions || []).forEach(function (action, index) {
        actionsHtml += '<button class="btn ' + (action.kind || '') + '" data-action="' + index + '">' +
          AT.esc(action.label) + '</button>';
      });

      backdrop.innerHTML =
        '<div class="modal-card" role="dialog" aria-modal="true">' +
          (opts.title
            ? '<div class="modal-title">' + (opts.icon ? AT.icon(opts.icon, 18) : '') +
              '<span>' + AT.esc(opts.title) + '</span></div>'
            : '') +
          (opts.html || '') +
          (opts.checkbox
            ? '<label class="check"><input type="checkbox" id="aether-modal-check" />' +
              '<span class="box">' + AT.icon('check', 13) + '</span>' +
              '<span>' + AT.esc(opts.checkbox) + '</span></label>'
            : '') +
          '<div class="modal-actions">' + actionsHtml + '</div>' +
        '</div>';

      document.body.appendChild(backdrop);

      var settled = false;
      function close(result) {
        if (settled) return;
        settled = true;
        if (backdrop.parentNode) backdrop.parentNode.removeChild(backdrop);
        resolve(result);
      }

      backdrop.addEventListener('click', function (ev) {
        var button = ev.target && ev.target.closest ? ev.target.closest('[data-action]') : null;
        if (!button) {
          if (ev.target === backdrop && opts.dismissable !== false) close(null);
          return;
        }
        var index = parseInt(button.getAttribute('data-action'), 10);
        var action = (opts.actions || [])[index] || {};
        var box = backdrop.querySelector('#aether-modal-check');
        close({ value: action.value, checked: !!(box && box.checked) });
      });

      if (opts.onOpen) {
        try { opts.onOpen(backdrop); } catch (e) { /* ignore */ }
      }
    });
  };

  // -------------------------------------------------------------- icons
  var ICONS = {
    aether: '<path d="M12 3.6 L20.4 7.8 V16.2 L12 20.4 L3.6 16.2 V7.8 Z"/><path d="M12 8 L15.6 16 H13.4 L12 12.4 L10.6 16 H8.4 Z"/>',
    repo: '<path d="M12 3.2 L20.5 7.4 V16.6 L12 20.8 L3.5 16.6 V7.4 Z"/><path d="M12 12 L20.5 7.4 M12 12 L3.5 7.4 M12 12 V20.8"/>',
    terminal: '<rect x="3" y="5" width="18" height="14" rx="2.5"/><path d="M7 10 L10.2 12.2 L7 14.4"/><path d="M12.5 15 H17"/>',
    files: '<path d="M3.5 7.5 A2 2 0 0 1 5.5 5.5 H9.5 L11.5 8 H18.5 A2 2 0 0 1 20.5 10 V17 A2 2 0 0 1 18.5 19 H5.5 A2 2 0 0 1 3.5 17 Z"/>',
    settings: '<circle cx="12" cy="12" r="3.2"/><path d="M12 3 V6 M12 18 V21 M3 12 H6 M18 12 H21 M5.6 5.6 L7.8 7.8 M16.2 16.2 L18.4 18.4 M18.4 5.6 L16.2 7.8 M7.8 16.2 L5.6 18.4"/>',
    about: '<circle cx="12" cy="12" r="8.5"/><path d="M12 11 V16.5"/><path d="M12 7.8 V7.9"/>',
    calc: '<rect x="5" y="3" width="14" height="18" rx="2.5"/><path d="M8 7.5 H16"/><path d="M8.5 12 H10.8 M13.2 12 H15.5 M8.5 16.5 H10.8 M13.2 16.5 H15.5"/>',
    notes: '<path d="M4 20 L5.2 15.8 L16.2 4.8 L19.2 7.8 L8.2 18.8 Z"/><path d="M14.6 6.4 L17.6 9.4"/>',
    back: '<path d="M15 5 L8 12 L15 19"/>',
    forward: '<path d="M9 5 L16 12 L9 19"/>',
    close: '<path d="M6 6 L18 18 M18 6 L6 18"/>',
    minimize: '<path d="M5 12 H19"/>',
    maximize: '<rect x="5.5" y="5.5" width="13" height="13" rx="2"/>',
    restore: '<rect x="4.5" y="8.5" width="11" height="11" rx="2"/><path d="M8 8.5 V6.5 A2 2 0 0 1 10 4.5 H17.5 A2 2 0 0 1 19.5 6.5 V14 A2 2 0 0 1 17.5 16 H15.5"/>',
    home: '<path d="M4 11.5 L12 4.5 L20 11.5"/><path d="M6 11 V19.5 H18 V11"/><path d="M10 19.5 V14.5 H14 V19.5"/>',
    recents: '<rect x="4.5" y="4.5" width="15" height="15" rx="2.5"/>',
    refresh: '<path d="M20 12 A8 8 0 1 1 17.2 6"/><path d="M20 4.5 V9.5 H15"/>',
    search: '<circle cx="11" cy="11" r="6.5"/><path d="M15.8 15.8 L20.5 20.5"/>',
    download: '<path d="M12 4 V15"/><path d="M8 11.5 L12 15.5 L16 11.5"/><path d="M5 19.5 H19"/>',
    trash: '<path d="M4.5 7 H19.5"/><path d="M9.5 7 V4.8 H14.5 V7"/><path d="M6.8 7 L7.8 20 H16.2 L17.2 7"/>',
    check: '<path d="M5 12.5 L10 17.5 L19 7"/>',
    warn: '<path d="M12 4.2 L21 19.4 H3 Z"/><path d="M12 10 V14.2"/><path d="M12 16.6 V16.8"/>',
    shield: '<path d="M12 3.2 L19.2 6 V12 C19.2 16.2 16 19.4 12 20.8 C8 19.4 4.8 16.2 4.8 12 V6 Z"/>',
    globe: '<circle cx="12" cy="12" r="8.5"/><path d="M3.5 12 H20.5"/><path d="M12 3.5 C15.5 7 15.5 17 12 20.5 C8.5 17 8.5 7 12 3.5"/>',
    phone: '<rect x="6.5" y="2.5" width="11" height="19" rx="2.5"/><path d="M10.5 18.6 H13.5"/>',
    monitor: '<rect x="3" y="4.5" width="18" height="12" rx="2"/><path d="M9 20 H15"/><path d="M12 16.5 V20"/>',
    plus: '<path d="M12 5 V19 M5 12 H19"/>',
    power: '<path d="M12 3.5 V11"/><path d="M7 6.5 A8 8 0 1 0 17 6.5"/>',
    grid: '<rect x="4" y="4" width="6.5" height="6.5" rx="1.5"/><rect x="13.5" y="4" width="6.5" height="6.5" rx="1.5"/><rect x="4" y="13.5" width="6.5" height="6.5" rx="1.5"/><rect x="13.5" y="13.5" width="6.5" height="6.5" rx="1.5"/>',
    clock: '<circle cx="12" cy="12" r="8.5"/><path d="M12 7.5 V12 L15.5 14"/>',
    user: '<circle cx="12" cy="8.5" r="3.6"/><path d="M4.8 20 C5.6 15.8 8.4 14 12 14 C15.6 14 18.4 15.8 19.2 20"/>',
    chevronDown: '<path d="M6 9.5 L12 15.5 L18 9.5"/>',
    chevronRight: '<path d="M9.5 6 L15.5 12 L9.5 18"/>',
    link: '<path d="M10.5 13.5 A4 4 0 0 0 16.2 13.5 L18.8 10.9 A4 4 0 0 0 13.1 5.2 L11.9 6.4"/><path d="M13.5 10.5 A4 4 0 0 0 7.8 10.5 L5.2 13.1 A4 4 0 0 0 10.9 18.8 L12.1 17.6"/>'
  };

  AT.icon = function (name, size, extraClass) {
    var body = ICONS[name];
    if (!body) return '';
    var s = size || 20;
    return '<svg class="ico ' + (extraClass || '') + '" width="' + s + '" height="' + s +
      '" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.6"' +
      ' stroke-linecap="round" stroke-linejoin="round" aria-hidden="true" focusable="false">' +
      body + '</svg>';
  };

  AT.iconNames = Object.keys(ICONS);

  // ----------------------------------------------------- crypto helpers
  AT.hasWebCrypto = function () {
    return !!(root.crypto && root.crypto.subtle && root.crypto.subtle.digest &&
      typeof root.atob === 'function' && typeof Uint8Array !== 'undefined');
  };

  AT.bytesToHex = function (bytes) {
    var out = '';
    for (var i = 0; i < bytes.length; i++) {
      var v = bytes[i];
      out += (v < 16 ? '0' : '') + v.toString(16);
    }
    return out;
  };

  AT.base64ToBytes = function (base64) {
    var clean = String(base64 || '').replace(/\s+/g, '');
    var binary = root.atob(clean);
    var bytes = new Uint8Array(binary.length);
    for (var i = 0; i < binary.length; i++) {
      bytes[i] = binary.charCodeAt(i) & 0xff;
    }
    return bytes;
  };

  AT.bytesToBase64 = function (bytes) {
    var binary = '';
    var chunk = 0x8000;
    for (var i = 0; i < bytes.length; i += chunk) {
      binary += String.fromCharCode.apply(null, bytes.subarray(i, i + chunk));
    }
    return root.btoa(binary);
  };

  /** Resolves to a lowercase hex digest, or null when WebCrypto is missing. */
  AT.sha256Hex = function (bytes) {
    if (!AT.hasWebCrypto()) return Promise.resolve(null);
    try {
      return root.crypto.subtle.digest('SHA-256', bytes).then(function (buffer) {
        return AT.bytesToHex(new Uint8Array(buffer));
      }, function () {
        return null;
      });
    } catch (e) {
      return Promise.resolve(null);
    }
  };

  // ------------------------------------------------------------ bridge
  // window.Aether is injected by MainActivity (@JavascriptInterface).
  var nativeBridge = root.Aether || null;
  var pendingCalls = {};
  var callSeq = 0;

  root.__aetherNativeCb = function (id, json) {
    var entry = pendingCalls[id];
    if (!entry) return;
    delete pendingCalls[id];
    if (entry.timer) clearTimeout(entry.timer);
    var data;
    try {
      data = JSON.parse(json);
    } catch (e) {
      data = { ok: false, error: 'invalid bridge payload' };
    }
    entry.resolve(data);
  };

  function nativeAsync(method, args, timeoutMs) {
    return new Promise(function (resolve) {
      if (!nativeBridge || typeof nativeBridge[method] !== 'function') {
        resolve({ ok: false, error: 'native-unavailable' });
        return;
      }
      var id = 'c' + (++callSeq);
      var timer = setTimeout(function () {
        if (pendingCalls[id]) {
          delete pendingCalls[id];
          resolve({ ok: false, error: 'native-timeout' });
        }
      }, timeoutMs || 60000);
      pendingCalls[id] = { resolve: resolve, timer: timer };
      try {
        nativeBridge[method].apply(nativeBridge, args.concat([id]));
      } catch (e) {
        clearTimeout(timer);
        delete pendingCalls[id];
        resolve({ ok: false, error: 'bridge-error: ' + (e && e.message ? e.message : e) });
      }
    });
  }

  function parseJsonSafe(text, fallback) {
    try {
      var value = JSON.parse(text);
      return value === null || value === undefined ? fallback : value;
    } catch (e) {
      return fallback;
    }
  }

  AT.bridge = {
    available: !!nativeBridge,

    /** Static device / app facts. Returns null when running in a plain browser. */
    info: function () {
      if (!nativeBridge || typeof nativeBridge.deviceInfo !== 'function') return null;
      try {
        var parsed = parseJsonSafe(nativeBridge.deviceInfo(), null);
        return parsed && parsed.ok !== false ? parsed : null;
      } catch (e) {
        return null;
      }
    },

    filesPath: function () {
      if (!nativeBridge || typeof nativeBridge.getFilesPath !== 'function') return '';
      try { return String(nativeBridge.getFilesPath() || ''); } catch (e) { return ''; }
    },

    /** "phone" -> portrait, "desktop" -> landscape (Java side does the work). */
    setOrientation: function (mode) {
      if (!nativeBridge || typeof nativeBridge.setOrientation !== 'function') return false;
      try {
        nativeBridge.setOrientation(String(mode));
        return true;
      } catch (e) {
        return false;
      }
    },

    listPackages: function () {
      if (!nativeBridge || typeof nativeBridge.listPackages !== 'function') return [];
      try {
        var parsed = parseJsonSafe(nativeBridge.listPackages(), []);
        return Array.isArray(parsed) ? parsed : [];
      } catch (e) {
        return [];
      }
    },

    deletePackage: function (name) {
      if (!nativeBridge || typeof nativeBridge.deletePackage !== 'function') {
        return { ok: false, error: 'native-unavailable' };
      }
      try {
        var parsed = parseJsonSafe(nativeBridge.deletePackage(String(name)), null);
        return parsed || { ok: false, error: 'bad bridge response' };
      } catch (e) {
        return { ok: false, error: String(e) };
      }
    },

    savePackage: function (name, base64) {
      if (!nativeBridge || typeof nativeBridge.savePackage !== 'function') {
        return { ok: false, error: 'native-unavailable' };
      }
      try {
        var parsed = parseJsonSafe(nativeBridge.savePackage(String(name), String(base64)), null);
        return parsed || { ok: false, error: 'bad bridge response' };
      } catch (e) {
        return { ok: false, error: String(e) };
      }
    },

    fetchText: function (url, timeoutSec) {
      var t = timeoutSec || 6;
      return nativeAsync('fetchText', [String(url), t], (t + 10) * 1000);
    },

    downloadToFile: function (url, name, timeoutSec) {
      var t = timeoutSec || 60;
      return nativeAsync('downloadToFile', [String(url), String(name), t], (t + 15) * 1000);
    },

    readBase64: function (name) {
      return nativeAsync('readBase64', [String(name)], 60000);
    }
  };

})(typeof window !== 'undefined' ? window : globalThis);
