/* =====================================================================
   Aether Linux for Android - net.js
   Remote index sources, the offline fallback list, index parsing and the
   whole "install / verify / uninstall" engine.

   All network + file IO runs in Java (window.Aether bridge) because a page
   loaded from file:///android_asset/ has an opaque origin: fetch() to https
   is blocked by CORS and a WebView cannot write blob downloads to the app's
   private files dir. AT.net.* hides that behind promises.
   ===================================================================== */
(function (root) {
  'use strict';

  var AT = root.AT = root.AT || {};

  var INSTALLED_KEY = 'aether.installed';

  // ------------------------------------------------------- remote sources
  // Each source lists its index URLs in priority order (GitHub raw first,
  // Gitee mirror second). bases[i] is the matching download base URL.
  AT.sources = {
    official: {
      id: 'official',
      label: 'Official',
      blurb: 'Maintained by the Aether Linux team',
      index: [
        'https://raw.githubusercontent.com/a737812/aether-linux-repo/main/index.txt',
        'https://gitee.com/geeksy/aether-linux-repo/raw/master/index.txt'
      ],
      bases: [
        'https://raw.githubusercontent.com/a737812/aether-linux-repo/main',
        'https://gitee.com/geeksy/aether-linux-repo/raw/master'
      ],
      mirrorNames: ['GitHub', 'Gitee'],
      // Shipped copy of index.txt, used when both mirrors are unreachable.
      offline: [
        'hello|application|1.0.0|Hello from Aether bytecode (bytecode app)|hello.axp|089ab69b27b34035314e26efb07b8800edfdebdcea44c8f60dd1988a1edcc4e0',
        'fib|application|1.0.0|Fibonacci numbers via AetherRT bytecode|fib.axp|71cf62f1fdb695ec989ac365f1044476e04c3d5613a0b53cf059e664cb48906d',
        'native-hello|application|1.0.0|Native ELF application with AGP window|native-hello.axp|d03f6c9afa452e0b26033f5a4117eca8d2bb11864b532cd22caa247fee0a6263',
        'aether-welcome|software|1.0.0|Aether Linux welcome command-line tool|aether-welcome.asp|4a5dec0687116e99e970237436c5258f1263b69a7274ca768e13f4849b644d1b'
      ]
    },
    community: {
      id: 'community',
      label: 'Community',
      blurb: 'Uploaded by third-party Aether users',
      index: [
        'https://raw.githubusercontent.com/a737812/aether-linux-community/dist/index.txt',
        'https://gitee.com/geeksy/aether-linux-community/raw/master/index.txt'
      ],
      bases: [
        'https://raw.githubusercontent.com/a737812/aether-linux-community/dist',
        'https://gitee.com/geeksy/aether-linux-community/raw/master'
      ],
      mirrorNames: ['GitHub', 'Gitee'],
      offline: [
        'geek-clock|application|1.0.0|Seconds-since-open ticker (community bytecode app)|geek-clock.axp|610a8610de9e7e3261bd74a0afb38bd30009427f9590202aefa9d47d8c29926a',
        'geek-paint|application|1.0.0|Draw on an Aurora window with the mouse (community bytecode app)|geek-paint.axp|20c9eae705513b6773e2b510df7eacc9cf32488b03be16af731f4a16435829a4'
      ]
    }
  };

  AT.SOURCE_IDS = ['official', 'community'];

  AT.COMMUNITY_WARNING = 'Community packages may contain malware. Please review carefully before installing.';

  // ------------------------------------------------------------ index parse
  /**
   * index.txt format (6 columns, pipe separated):
   *   name|kind|version|description|filename|sha256
   * Blank lines, comments (#) and stray markdown fences are ignored, and any
   * unknown kind value is kept verbatim so the repo can grow new kinds.
   */
  AT.parseIndex = function (text) {
    var out = [];
    if (!text) return out;
    var lines = String(text).replace(/\r/g, '').split('\n');
    for (var i = 0; i < lines.length; i++) {
      var line = lines[i].trim();
      if (!line || line.charAt(0) === '#') continue;
      if (line.indexOf('|') < 0) continue;
      while (line.charAt(0) === '`') line = line.slice(1);
      while (line.charAt(line.length - 1) === '`') line = line.slice(0, -1);
      var cols = line.split('|');
      if (cols.length < 5) continue;
      var name = (cols[0] || '').trim();
      var filename = (cols[4] || '').trim();
      if (!name || !filename) continue;
      out.push({
        name: name,
        kind: (cols[1] || 'package').trim(),
        version: (cols[2] || '0.0.0').trim(),
        description: (cols[3] || '').trim(),
        filename: filename,
        sha256: (cols[5] || '').trim().toLowerCase()
      });
    }
    return out;
  };

  function joinUrl(base, filename) {
    return String(base || '').replace(/\/+$/, '') + '/' + String(filename || '').replace(/^\/+/, '');
  }

  // ------------------------------------------------------- transport layer
  AT.net = {
    /**
     * Fetch a text resource. Native bridge first, browser fetch() as a dev
     * fallback. Always resolves: { ok, text, status, via } | { ok:false, error }.
     */
    fetchText: function (url, timeoutSec) {
      var limit = (timeoutSec || 6) * 1000;
      if (AT.bridge.available) {
        return AT.bridge.fetchText(url, timeoutSec || 6).then(function (res) {
          if (res && res.ok) {
            return { ok: true, text: res.text, status: res.status, via: 'native' };
          }
          return { ok: false, error: (res && res.error) || 'request failed', status: res && res.status, via: 'native' };
        });
      }
      if (typeof root.fetch !== 'function') {
        return Promise.resolve({ ok: false, error: 'no network transport available' });
      }
      var controller = null;
      var timer = null;
      try {
        controller = typeof root.AbortController === 'function' ? new root.AbortController() : null;
      } catch (e) { controller = null; }
      var options = { method: 'GET', cache: 'no-store' };
      if (controller) options.signal = controller.signal;
      var abortPromise = new Promise(function (resolve) {
        timer = setTimeout(function () {
          if (controller) { try { controller.abort(); } catch (e) { /* ignore */ } }
          resolve({ ok: false, error: 'timeout after ' + (timeoutSec || 6) + 's' });
        }, limit);
      });
      var fetchPromise = root.fetch(url, options).then(function (response) {
        clearTimeout(timer);
        if (!response.ok) return { ok: false, error: 'HTTP ' + response.status, status: response.status };
        return response.text().then(function (text) {
          return { ok: true, text: text, status: response.status, via: 'browser' };
        });
      }).catch(function (error) {
        clearTimeout(timer);
        return { ok: false, error: String(error && error.message ? error.message : error) };
      });
      return Promise.race([fetchPromise, abortPromise]);
    },

    /**
     * Download url into app storage as `filename`.
     * Native: Java streams it to files/pkgs and returns the SHA-256 it computed.
     * Browser fallback (dev only): fetch -> base64 -> savePackage().
     */
    download: function (url, filename, timeoutSec) {
      if (AT.bridge.available) {
        return AT.bridge.downloadToFile(url, filename, timeoutSec || 60).then(function (res) {
          if (res && res.ok) {
            return {
              ok: true,
              name: res.name || filename,
              size: res.size || 0,
              sha256: (res.sha256 || '').toLowerCase(),
              path: res.path || '',
              via: 'native'
            };
          }
          return { ok: false, error: (res && res.error) || 'download failed', status: res && res.status };
        });
      }
      if (typeof root.fetch !== 'function') {
        return Promise.resolve({ ok: false, error: 'no network transport available' });
      }
      return root.fetch(url, { method: 'GET', cache: 'no-store' }).then(function (response) {
        if (!response.ok) return { ok: false, error: 'HTTP ' + response.status, status: response.status };
        return response.arrayBuffer().then(function (buffer) {
          var bytes = new Uint8Array(buffer);
          return AT.sha256Hex(bytes).then(function (hex) {
            var saved = AT.bridge.savePackage(filename, AT.bytesToBase64(bytes));
            if (saved && saved.ok) {
              return { ok: true, name: filename, size: bytes.length, sha256: hex || (saved.sha256 || ''), path: saved.path || '', via: 'browser' };
            }
            return { ok: false, error: (saved && saved.error) || 'savePackage unavailable' };
          });
        });
      }).catch(function (error) {
        return { ok: false, error: String(error && error.message ? error.message : error) };
      });
    },

    /** Delete an installed package from app storage. */
    remove: function (filename) {
      if (AT.bridge.available) {
        var res = AT.bridge.deletePackage(filename);
        return Promise.resolve({
          ok: !!(res && res.ok),
          existed: !!(res && res.existed),
          error: (res && res.error) || ''
        });
      }
      return Promise.resolve({ ok: true, existed: false, error: '' });
    },

    /**
     * Verify a downloaded file against the checksum published in index.txt.
     * WebCrypto (crypto.subtle) is the preferred path and re-hashes the bytes
     * read back out of the package file; the digest computed by Java is used
     * when crypto.subtle is missing or the file is too large to read back.
     */
    verify: function (pkg, downloaded) {
      var expected = String(pkg.sha256 || '').toLowerCase();
      var nativeHash = String(downloaded.sha256 || '').toLowerCase();
      if (!expected) {
        return Promise.resolve({ result: 'skipped', engine: 'none', sha256: nativeHash, reason: 'no checksum published' });
      }
      var readLimit = 16 * 1024 * 1024;

      if (AT.bridge.available && AT.hasWebCrypto() && downloaded.size <= readLimit) {
        return AT.bridge.readBase64(pkg.filename).then(function (res) {
          if (!res || !res.ok || !res.base64) {
            if (!nativeHash) return { result: 'skipped', engine: 'none', sha256: '', reason: 'package unreadable' };
            return { result: nativeHash === expected ? 'native' : 'mismatch', engine: 'native', sha256: nativeHash };
          }
          var bytes;
          try {
            bytes = AT.base64ToBytes(res.base64);
          } catch (e) {
            return { result: nativeHash === expected ? 'native' : 'mismatch', engine: 'native', sha256: nativeHash };
          }
          return AT.sha256Hex(bytes).then(function (hex) {
            if (!hex) {
              if (!nativeHash) return { result: 'skipped', engine: 'none', sha256: '', reason: 'crypto.subtle failed' };
              return { result: nativeHash === expected ? 'native' : 'mismatch', engine: 'native', sha256: nativeHash };
            }
            return { result: hex === expected ? 'webcrypto' : 'mismatch', engine: 'WebCrypto', sha256: hex };
          });
        });
      }

      if (nativeHash) {
        return Promise.resolve({
          result: nativeHash === expected ? 'native' : 'mismatch',
          engine: 'native',
          sha256: nativeHash
        });
      }
      return Promise.resolve({ result: 'skipped', engine: 'none', sha256: '', reason: 'crypto.subtle unavailable' });
    }
  };

  // ------------------------------------------------------------ repo engine
  function freshState() {
    return {
      status: 'idle',      // idle | loading | ready | offline
      origin: null,        // github | gitee | offline
      base: '',            // base URL used to build package URLs
      packages: [],
      error: null,
      loadedAt: 0,
      promise: null
    };
  }

  AT.repo = {
    state: {
      official: freshState(),
      community: freshState()
    },

    _listeners: {},

    on: function (event, handler) {
      var list = AT.repo._listeners[event] || (AT.repo._listeners[event] = []);
      list.push(handler);
      return function () {
        var index = list.indexOf(handler);
        if (index >= 0) list.splice(index, 1);
      };
    },

    emit: function (event, payload) {
      var list = AT.repo._listeners[event] || [];
      for (var i = 0; i < list.length; i++) {
        try { list[i](payload); } catch (e) { /* listener errors must not break the engine */ }
      }
    },

    /**
     * Load index.txt for one source: GitHub raw -> Gitee raw -> embedded list.
     * Resolves with the (mutated) source state.
     */
    load: function (sourceId, options) {
      var opts = options || {};
      var source = AT.sources[sourceId];
      var state = AT.repo.state[sourceId];
      if (!source || !state) return Promise.resolve(null);
      if (state.status === 'loading' && state.promise) return state.promise;
      if (!opts.force && state.status === 'ready' && state.packages.length) {
        return Promise.resolve(state);
      }

      state.status = 'loading';
      state.error = null;
      AT.repo.emit('change', sourceId);

      var chain = Promise.resolve(null);
      source.index.forEach(function (url, idx) {
        chain = chain.then(function (found) {
          if (found) return found;
          return AT.net.fetchText(url, 6).then(function (res) {
            if (!res || !res.ok) return null;
            var packages = AT.parseIndex(res.text);
            if (!packages.length) return null;
            return {
              packages: packages,
              origin: idx === 0 ? 'github' : 'gitee',
              base: source.bases[idx] || source.bases[0]
            };
          });
        });
      });

      state.promise = chain.then(function (found) {
        if (found) {
          state.packages = found.packages;
          state.origin = found.origin;
          state.base = found.base;
          state.status = 'ready';
          state.error = null;
        } else {
          state.packages = AT.parseIndex(source.offline.join('\n'));
          state.origin = 'offline';
          state.base = source.bases[0];
          state.status = 'offline';
          state.error = 'index unreachable';
        }
        state.loadedAt = Date.now();
        state.promise = null;
        AT.repo.emit('change', sourceId);
        return state;
      });

      return state.promise;
    },

    loadAll: function (options) {
      return Promise.all(AT.SOURCE_IDS.map(function (id) {
        return AT.repo.load(id, options);
      }));
    },

    packageUrl: function (sourceId, pkg) {
      var state = AT.repo.state[sourceId];
      var source = AT.sources[sourceId];
      var base = (state && state.base) || (source && source.bases[0]) || '';
      return joinUrl(base, pkg.filename);
    },

    // ---------------------------------------------------- installed registry
    installedMap: function () {
      var map = AT.store.get(INSTALLED_KEY, {});
      return map && typeof map === 'object' ? map : {};
    },

    record: function (filename) {
      return AT.repo.installedMap()[filename] || null;
    },

    isInstalled: function (filename) {
      return !!AT.repo.installedMap()[filename];
    },

    markInstalled: function (record) {
      var map = AT.repo.installedMap();
      map[record.filename] = record;
      AT.store.set(INSTALLED_KEY, map);
      AT.repo.emit('installed', record);
      return record;
    },

    markRemoved: function (filename) {
      var map = AT.repo.installedMap();
      if (map[filename]) {
        delete map[filename];
        AT.store.set(INSTALLED_KEY, map);
      }
      AT.repo.emit('installed', { filename: filename, removed: true });
    },

    /**
     * Drop records whose file is gone from app storage. Called at boot so the
     * localStorage registry always matches what is really on disk.
     */
    reconcile: function () {
      if (!AT.bridge.available) return AT.repo.installedMap();
      var onDisk = {};
      AT.bridge.listPackages().forEach(function (item) { onDisk[item.name] = item; });
      var map = AT.repo.installedMap();
      var changed = false;
      Object.keys(map).forEach(function (filename) {
        if (!onDisk[filename]) {
          delete map[filename];
          changed = true;
        }
      });
      if (changed) AT.store.set(INSTALLED_KEY, map);
      return map;
    },

    // --------------------------------------------------------------- actions
    /**
     * One-tap install: download -> verify sha256 -> save -> mark Installed.
     * onProgress(phase, percent, note) with phase in
     * download | verify | save | done.
     */
    install: function (sourceId, pkg, onProgress) {
      var report = function (phase, percent, note) {
        if (typeof onProgress === 'function') {
          try { onProgress(phase, percent, note || ''); } catch (e) { /* ignore */ }
        }
      };
      var url = AT.repo.packageUrl(sourceId, pkg);

      report('download', 10, 'Downloading ' + pkg.filename);
      return AT.net.download(url, pkg.filename, 60).then(function (downloaded) {
        if (!downloaded || !downloaded.ok) {
          throw new Error((downloaded && downloaded.error) || 'download failed');
        }
        report('verify', 62, 'Downloaded ' + AT.fmtBytes(downloaded.size) + ' \u00b7 checking sha256');
        return AT.net.verify(pkg, downloaded).then(function (verification) {
          report('save', 88, 'Checksum: ' + (verification.result === 'mismatch' ? 'MISMATCH' : verification.engine));
          if (verification.result === 'mismatch') {
            return AT.net.remove(pkg.filename).then(function () {
              throw new Error('SHA-256 mismatch (expected ' + AT.shortHash(pkg.sha256) +
                ', got ' + AT.shortHash(verification.sha256) + ')');
            });
          }
          var record = {
            name: pkg.name,
            filename: pkg.filename,
            version: pkg.version,
            kind: pkg.kind,
            description: pkg.description,
            source: sourceId,
            sha256: pkg.sha256,
            size: downloaded.size,
            url: url,
            verified: verification.result,
            verifiedBy: verification.engine,
            installedAt: Date.now()
          };
          AT.repo.markInstalled(record);
          report('done', 100, 'Installed \u00b7 ' + AT.fmtBytes(downloaded.size));
          return record;
        });
      });
    },

    uninstall: function (pkg) {
      return AT.net.remove(pkg.filename).then(function (res) {
        if (!res.ok) throw new Error(res.error || 'could not delete ' + pkg.filename);
        AT.repo.markRemoved(pkg.filename);
        return true;
      });
    },

    findPackage: function (sourceId, name) {
      var state = AT.repo.state[sourceId];
      if (!state) return null;
      for (var i = 0; i < state.packages.length; i++) {
        if (state.packages[i].name === name) return state.packages[i];
      }
      return null;
    },

    /** Look a package up by name in any source (loads indexes lazily). */
    installByName: function (name, onProgress) {
      var search = function () {
        for (var i = 0; i < AT.SOURCE_IDS.length; i++) {
          var sourceId = AT.SOURCE_IDS[i];
          var pkg = AT.repo.findPackage(sourceId, name);
          if (pkg) return { sourceId: sourceId, pkg: pkg };
        }
        return null;
      };
      var hit = search();
      if (hit) return AT.repo.install(hit.sourceId, hit.pkg, onProgress).then(function (record) {
        return { sourceId: hit.sourceId, record: record };
      });
      return AT.repo.loadAll().then(function () {
        var again = search();
        if (!again) throw new Error('package not found: ' + name);
        return AT.repo.install(again.sourceId, again.pkg, onProgress).then(function (record) {
          return { sourceId: again.sourceId, record: record };
        });
      });
    }
  };

})(typeof window !== 'undefined' ? window : globalThis);
