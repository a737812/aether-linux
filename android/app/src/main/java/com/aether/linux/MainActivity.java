package com.aether.linux;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.content.pm.ActivityInfo;
import android.os.Build;
import android.os.Bundle;
import android.util.Base64;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.View;
import android.webkit.JavascriptInterface;
import android.webkit.ValueCallback;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;
import java.util.Arrays;
import java.util.Comparator;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Aether Linux for Android - single activity shell.
 *
 * The whole UI (launcher, repo, terminal, files, settings, about, ...) is plain
 * HTML/CSS/JS shipped in assets/www. This activity only:
 *   - hosts a fullscreen, immersive WebView,
 *   - exposes the "Aether" JavaScript bridge (network + file system + orientation),
 *   - routes the hardware back key to the web UI.
 *
 * Network + file work is done in Java on purpose: a page loaded from
 * file:///android_asset/ has an opaque origin, so fetch() to https endpoints is
 * blocked by CORS and blob downloads cannot be written to the private files dir.
 */
public class MainActivity extends Activity {

    private static final String TAG = "Aether";
    private static final String START_URL = "file:///android_asset/www/index.html";
    private static final String PKG_DIR_NAME = "pkgs";
    private static final long MAX_DOWNLOAD_BYTES = 64L * 1024L * 1024L;
    private static final int MAX_TEXT_BYTES = 4 * 1024 * 1024;
    private static final int MAX_BASE64_BYTES = 24 * 1024 * 1024;
    private static final int MAX_REDIRECTS = 5;
    private static final String USER_AGENT = "AetherLinuxApp/0.3.0 (Android)";

    private WebView webView;
    private ExecutorService ioPool;
    private volatile String requestedMode = "";

    // ------------------------------------------------------------------
    // Lifecycle
    // ------------------------------------------------------------------

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        ioPool = Executors.newFixedThreadPool(3);

        webView = new WebView(this);
        webView.setBackgroundColor(0xFF0B1026);
        configureWebView();

        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(0xFF0B1026);
        root.addView(webView, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));
        setContentView(root);

        webView.setWebViewClient(new AetherWebViewClient());
        webView.setWebChromeClient(new WebChromeClient());
        webView.addJavascriptInterface(new AetherBridge(), "Aether");

        // Restore the portrait/landscape request that the web UI last used.
        String savedMode = getSharedPreferences("aether", MODE_PRIVATE).getString("mode", "");
        if ("desktop".equals(savedMode) || "phone".equals(savedMode)) {
            requestedMode = savedMode;
            applyOrientation(savedMode);
        }

        applyImmersive();
        webView.loadUrl(START_URL);
    }

    @Override
    protected void onStart() {
        super.onStart();
        applyImmersive();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            applyImmersive();
        }
    }

    @Override
    protected void onDestroy() {
        if (webView != null) {
            try {
                webView.removeJavascriptInterface("Aether");
                webView.loadUrl("about:blank");
                webView.destroy();
            } catch (Throwable ignored) {
                // nothing useful to do while tearing down
            }
            webView = null;
        }
        if (ioPool != null) {
            ioPool.shutdownNow();
        }
        super.onDestroy();
    }

    /** Back key -> let the web UI pop its own screen stack, otherwise finish. */
    @Override
    public void onBackPressed() {
        final WebView view = webView;
        if (view == null) {
            super.onBackPressed();
            return;
        }
        String js = "(function(){try{return (window.aetherBack && window.aetherBack())?1:0;}catch(e){return 0;}})()";
        try {
            view.evaluateJavascript(js, new ValueCallback<String>() {
                @Override
                public void onReceiveValue(String value) {
                    boolean handled = value != null && value.contains("1");
                    if (!handled) {
                        MainActivity.super.onBackPressed();
                    }
                }
            });
        } catch (Throwable t) {
            super.onBackPressed();
        }
    }

    // ------------------------------------------------------------------
    // WebView setup
    // ------------------------------------------------------------------

    @SuppressLint({"SetJavaScriptEnabled", "AddJavascriptInterface"})
    private void configureWebView() {
        WebSettings s = webView.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setDatabaseEnabled(true);
        s.setAllowFileAccess(true);
        s.setAllowContentAccess(false);
        s.setAllowFileAccessFromFileURLs(false);
        s.setAllowUniversalAccessFromFileURLs(false);
        s.setLoadsImagesAutomatically(true);
        s.setSupportZoom(false);
        s.setBuiltInZoomControls(false);
        s.setDisplayZoomControls(false);
        s.setTextZoom(100);
        s.setMediaPlaybackRequiresUserGesture(true);
        s.setCacheMode(WebSettings.LOAD_DEFAULT);
        s.setUseWideViewPort(true);
        s.setLoadWithOverviewMode(false);
        s.setMixedContentMode(WebSettings.MIXED_CONTENT_NEVER_ALLOW);

        webView.setVerticalScrollBarEnabled(false);
        webView.setHorizontalScrollBarEnabled(false);
        webView.setOverScrollMode(View.OVER_SCROLL_NEVER);
        webView.setLongClickable(false);
        webView.setHapticFeedbackEnabled(false);
        webView.setBackgroundColor(0xFF0B1026);

        if (isDebuggable()) {
            try {
                WebView.setWebContentsDebuggingEnabled(true);
            } catch (Throwable ignored) {
                // ignore on old devices
            }
        }
    }

    private boolean isDebuggable() {
        try {
            return (getApplicationInfo().flags
                    & android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        } catch (Throwable t) {
            return false;
        }
    }

    /** Only the bundled asset page may be navigated to; everything else is dropped. */
    private boolean blockNavigation(String url) {
        if (url == null) {
            return false;
        }
        if (url.startsWith("file:///android_asset/") || url.startsWith("about:")) {
            return false;
        }
        Log.i(TAG, "blocked navigation: " + url);
        return true;
    }

    private class AetherWebViewClient extends WebViewClient {
        @Override
        public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
            return blockNavigation(request != null && request.getUrl() != null
                    ? request.getUrl().toString() : null);
        }

        @Override
        public boolean shouldOverrideUrlLoading(WebView view, String url) {
            return blockNavigation(url);
        }
    }

    // ------------------------------------------------------------------
    // Fullscreen / immersive / orientation
    // ------------------------------------------------------------------

    @SuppressWarnings("deprecation")
    private void applyImmersive() {
        try {
            View decor = getWindow().getDecorView();
            decor.setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        } catch (Throwable t) {
            Log.w(TAG, "immersive failed", t);
        }
    }

    private void applyOrientation(String mode) {
        int value;
        if ("desktop".equals(mode) || "landscape".equals(mode)) {
            // Sensor landscape keeps auto-rotate working in desktop mode.
            value = ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE;
        } else if ("phone".equals(mode) || "portrait".equals(mode)) {
            value = ActivityInfo.SCREEN_ORIENTATION_PORTRAIT;
        } else {
            value = ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED;
        }
        try {
            setRequestedOrientation(value);
        } catch (Throwable t) {
            Log.w(TAG, "setRequestedOrientation failed", t);
        }
    }

    // ------------------------------------------------------------------
    // Bridge helpers
    // ------------------------------------------------------------------

    private File pkgsDir() {
        File dir = new File(getFilesDir(), PKG_DIR_NAME);
        if (!dir.exists() && !dir.mkdirs()) {
            Log.w(TAG, "cannot create " + dir.getAbsolutePath());
        }
        return dir;
    }

    /** Whitelist file names so the web layer can never escape files/pkgs. */
    private static String sanitizeName(String name) {
        if (name == null) {
            return "";
        }
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < name.length() && sb.length() < 96; i++) {
            char c = name.charAt(i);
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                    || c == '.' || c == '_' || c == '-') {
                sb.append(c);
            }
        }
        String out = sb.toString();
        while (out.startsWith(".")) {
            out = out.substring(1);
        }
        return out;
    }

    private static String hex(byte[] data) {
        char[] digits = "0123456789abcdef".toCharArray();
        char[] out = new char[data.length * 2];
        for (int i = 0; i < data.length; i++) {
            int v = data[i] & 0xFF;
            out[i * 2] = digits[v >>> 4];
            out[i * 2 + 1] = digits[v & 0x0F];
        }
        return new String(out);
    }

    private static String sha256Hex(byte[] data) throws Exception {
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        return hex(md.digest(data));
    }

    private static JSONObject errorObj(String message) {
        JSONObject o = new JSONObject();
        try {
            o.put("ok", false);
            o.put("error", message == null ? "unknown error" : message);
        } catch (Throwable ignored) {
            // JSONObject.put never fails with a non-null key
        }
        return o;
    }

    private static JSONObject errorObj(Throwable t) {
        if (t == null) {
            return errorObj("unknown error");
        }
        String msg = t.getClass().getSimpleName() + ": " + String.valueOf(t.getMessage());
        return errorObj(msg);
    }

    private static byte[] readAll(File file) throws IOException {
        FileInputStream in = new FileInputStream(file);
        try {
            ByteArrayOutputStream bos = new ByteArrayOutputStream();
            byte[] buf = new byte[16384];
            int n;
            while ((n = in.read(buf)) > 0) {
                bos.write(buf, 0, n);
            }
            return bos.toByteArray();
        } finally {
            try {
                in.close();
            } catch (IOException ignored) {
                // ignore
            }
        }
    }

    private static void writeAtomic(File target, byte[] data) throws IOException {
        File tmp = new File(target.getParentFile(), target.getName() + ".tmp");
        FileOutputStream out = new FileOutputStream(tmp);
        try {
            out.write(data);
            out.flush();
        } finally {
            try {
                out.close();
            } catch (IOException ignored) {
                // ignore
            }
        }
        if (target.exists() && !target.delete()) {
            Log.w(TAG, "cannot delete old " + target.getAbsolutePath());
        }
        if (!tmp.renameTo(target)) {
            // fall back to a plain copy when rename is not supported
            FileInputStream in = new FileInputStream(tmp);
            FileOutputStream copy = new FileOutputStream(target);
            try {
                byte[] buf = new byte[16384];
                int n;
                while ((n = in.read(buf)) > 0) {
                    copy.write(buf, 0, n);
                }
                copy.flush();
            } finally {
                try {
                    in.close();
                } catch (IOException ignored) {
                    // ignore
                }
                try {
                    copy.close();
                } catch (IOException ignored) {
                    // ignore
                }
            }
            //noinspection ResultOfMethodCallIgnored
            tmp.delete();
        }
    }

    private void deliver(String callbackId, JSONObject payload) {
        if (callbackId == null || payload == null) {
            return;
        }
        final String script = "window.__aetherNativeCb&&window.__aetherNativeCb("
                + JSONObject.quote(callbackId) + ","
                + JSONObject.quote(payload.toString()) + ");";
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                WebView view = webView;
                if (view != null) {
                    try {
                        view.evaluateJavascript(script, null);
                    } catch (Throwable t) {
                        Log.w(TAG, "evaluateJavascript failed", t);
                    }
                }
            }
        });
    }

    // ------------------------------------------------------------------
    // HTTP (runs off the JS thread)
    // ------------------------------------------------------------------

    private HttpURLConnection openConnection(String urlString, int timeoutSeconds) throws IOException {
        String current = urlString;
        int timeoutMs = Math.max(1000, timeoutSeconds * 1000);
        for (int hop = 0; hop <= MAX_REDIRECTS; hop++) {
            URL url = new URL(current);
            String protocol = url.getProtocol();
            if (!"http".equalsIgnoreCase(protocol) && !"https".equalsIgnoreCase(protocol)) {
                throw new IOException("unsupported protocol: " + protocol);
            }
            HttpURLConnection conn = (HttpURLConnection) url.openConnection();
            conn.setInstanceFollowRedirects(false);
            conn.setConnectTimeout(timeoutMs);
            conn.setReadTimeout(timeoutMs);
            conn.setRequestMethod("GET");
            conn.setRequestProperty("User-Agent", USER_AGENT);
            conn.setRequestProperty("Accept", "*/*");
            conn.setRequestProperty("Cache-Control", "no-cache");
            conn.setUseCaches(false);

            int code = conn.getResponseCode();
            if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
                String location = conn.getHeaderField("Location");
                conn.disconnect();
                if (location == null || location.length() == 0) {
                    throw new IOException("redirect without Location header");
                }
                if (location.startsWith("/")) {
                    URL base = new URL(current);
                    int port = base.getPort();
                    StringBuilder sb = new StringBuilder();
                    sb.append(base.getProtocol()).append("://").append(base.getHost());
                    if (port > 0) {
                        sb.append(':').append(port);
                    }
                    sb.append(location);
                    location = sb.toString();
                }
                current = location;
                continue;
            }
            return conn;
        }
        throw new IOException("too many redirects");
    }

    private JSONObject doFetchText(String urlString, int timeoutSeconds) {
        HttpURLConnection conn = null;
        try {
            conn = openConnection(urlString, timeoutSeconds);
            int code = conn.getResponseCode();
            if (code != 200) {
                JSONObject o = errorObj("HTTP " + code);
                o.put("status", code);
                return o;
            }
            InputStream in = conn.getInputStream();
            ByteArrayOutputStream bos = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            int total = 0;
            while ((n = in.read(buf)) > 0) {
                bos.write(buf, 0, n);
                total += n;
                if (total > MAX_TEXT_BYTES) {
                    in.close();
                    throw new IOException("response too large");
                }
            }
            in.close();
            JSONObject o = new JSONObject();
            o.put("ok", true);
            o.put("status", code);
            o.put("bytes", total);
            o.put("text", new String(bos.toByteArray(), "UTF-8"));
            o.put("url", conn.getURL().toString());
            return o;
        } catch (Throwable t) {
            return errorObj(t);
        } finally {
            if (conn != null) {
                conn.disconnect();
            }
        }
    }

    private JSONObject doDownload(String urlString, String name, int timeoutSeconds) {
        HttpURLConnection conn = null;
        File tmp = null;
        try {
            String safe = sanitizeName(name);
            if (safe.length() == 0) {
                return errorObj("invalid file name");
            }
            conn = openConnection(urlString, timeoutSeconds);
            int code = conn.getResponseCode();
            if (code != 200) {
                JSONObject o = errorObj("HTTP " + code);
                o.put("status", code);
                return o;
            }
            File dir = pkgsDir();
            File target = new File(dir, safe);
            tmp = new File(dir, safe + ".part");
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            InputStream in = conn.getInputStream();
            OutputStream out = new FileOutputStream(tmp);
            long total = 0L;
            try {
                byte[] buf = new byte[16384];
                int n;
                while ((n = in.read(buf)) > 0) {
                    out.write(buf, 0, n);
                    digest.update(buf, 0, n);
                    total += n;
                    if (total > MAX_DOWNLOAD_BYTES) {
                        throw new IOException("download too large");
                    }
                }
                out.flush();
            } finally {
                try {
                    out.close();
                } catch (IOException ignored) {
                    // ignore
                }
                try {
                    in.close();
                } catch (IOException ignored) {
                    // ignore
                }
            }
            if (target.exists() && !target.delete()) {
                Log.w(TAG, "cannot replace " + target.getAbsolutePath());
            }
            if (!tmp.renameTo(target)) {
                writeAtomic(target, readAll(tmp));
                //noinspection ResultOfMethodCallIgnored
                tmp.delete();
            }
            JSONObject o = new JSONObject();
            o.put("ok", true);
            o.put("status", code);
            o.put("name", target.getName());
            o.put("size", total);
            o.put("sha256", hex(digest.digest()));
            o.put("path", target.getAbsolutePath());
            o.put("url", conn.getURL().toString());
            return o;
        } catch (Throwable t) {
            return errorObj(t);
        } finally {
            if (conn != null) {
                conn.disconnect();
            }
            if (tmp != null && tmp.exists()) {
                //noinspection ResultOfMethodCallIgnored
                tmp.delete();
            }
        }
    }

    // ------------------------------------------------------------------
    // JS bridge
    // ------------------------------------------------------------------

    /**
     * Exposed to the web layer as window.Aether.
     *
     * Async methods take a trailing callbackId and answer through
     * window.__aetherNativeCb(callbackId, jsonString).
     */
    private class AetherBridge {

        // ---- device / app info (sync) ----

        @JavascriptInterface
        public String deviceInfo() {
            JSONObject o = new JSONObject();
            try {
                o.put("ok", true);
                o.put("native", true);
                o.put("model", Build.MODEL);
                o.put("manufacturer", Build.MANUFACTURER);
                o.put("device", Build.DEVICE);
                o.put("release", Build.VERSION.RELEASE);
                o.put("sdkInt", Build.VERSION.SDK_INT);
                o.put("packageName", getPackageName());
                o.put("appVersion", versionName());
                o.put("appVersionCode", versionCode());
                o.put("filesPath", getFilesDir().getAbsolutePath());
                o.put("pkgsPath", pkgsDir().getAbsolutePath());
                o.put("orientation", requestedMode);
                DisplayMetrics dm = getResources().getDisplayMetrics();
                o.put("widthPx", dm.widthPixels);
                o.put("heightPx", dm.heightPixels);
                o.put("density", (double) dm.density);
                o.put("widthDp", Math.round(dm.widthPixels / dm.density));
                o.put("heightDp", Math.round(dm.heightPixels / dm.density));
            } catch (Throwable t) {
                return errorObj(t).toString();
            }
            return o.toString();
        }

        @JavascriptInterface
        public String getFilesPath() {
            try {
                return pkgsDir().getAbsolutePath();
            } catch (Throwable t) {
                return "";
            }
        }

        @JavascriptInterface
        public String getVersionName() {
            return versionName();
        }

        // ---- orientation (sync) ----

        @JavascriptInterface
        public void setOrientation(final String mode) {
            final String m = mode == null ? "" : mode.trim().toLowerCase();
            requestedMode = m;
            try {
                getSharedPreferences("aether", MODE_PRIVATE).edit().putString("mode", m).apply();
            } catch (Throwable ignored) {
                // prefs are a best-effort convenience only
            }
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    applyOrientation(m);
                }
            });
        }

        // ---- package storage (sync, small payloads) ----

        @JavascriptInterface
        public String listPackages() {
            JSONArray arr = new JSONArray();
            try {
                File dir = pkgsDir();
                File[] files = dir.listFiles();
                if (files != null) {
                    Arrays.sort(files, new Comparator<File>() {
                        @Override
                        public int compare(File a, File b) {
                            return a.getName().compareToIgnoreCase(b.getName());
                        }
                    });
                    for (int i = 0; i < files.length; i++) {
                        File f = files[i];
                        if (!f.isFile() || f.getName().endsWith(".part") || f.getName().endsWith(".tmp")) {
                            continue;
                        }
                        JSONObject item = new JSONObject();
                        item.put("name", f.getName());
                        item.put("size", f.length());
                        item.put("mtime", f.lastModified());
                        item.put("path", f.getAbsolutePath());
                        arr.put(item);
                    }
                }
            } catch (Throwable t) {
                return errorObj(t).toString();
            }
            return arr.toString();
        }

        @JavascriptInterface
        public String deletePackage(String name) {
            JSONObject o = new JSONObject();
            try {
                String safe = sanitizeName(name);
                if (safe.length() == 0) {
                    return errorObj("invalid file name").toString();
                }
                File f = new File(pkgsDir(), safe);
                boolean existed = f.exists();
                boolean deleted = !existed || f.delete();
                o.put("ok", deleted);
                o.put("name", safe);
                o.put("existed", existed);
                if (!deleted) {
                    o.put("error", "could not delete " + safe);
                }
            } catch (Throwable t) {
                return errorObj(t).toString();
            }
            return o.toString();
        }

        @JavascriptInterface
        public String savePackage(String name, String base64) {
            JSONObject o = new JSONObject();
            try {
                String safe = sanitizeName(name);
                if (safe.length() == 0) {
                    return errorObj("invalid file name").toString();
                }
                if (base64 == null) {
                    return errorObj("empty payload").toString();
                }
                byte[] data = Base64.decode(base64, Base64.DEFAULT);
                File target = new File(pkgsDir(), safe);
                writeAtomic(target, data);
                o.put("ok", true);
                o.put("name", target.getName());
                o.put("size", data.length);
                o.put("sha256", sha256Hex(data));
                o.put("path", target.getAbsolutePath());
            } catch (Throwable t) {
                return errorObj(t).toString();
            }
            return o.toString();
        }

        // ---- async network / file reads ----

        @JavascriptInterface
        public void fetchText(final String url, final int timeoutSeconds, final String callbackId) {
            if (ioPool == null) {
                deliver(callbackId, errorObj("service unavailable"));
                return;
            }
            ioPool.execute(new Runnable() {
                @Override
                public void run() {
                    deliver(callbackId, doFetchText(url, timeoutSeconds));
                }
            });
        }

        @JavascriptInterface
        public void downloadToFile(final String url, final String name,
                                   final int timeoutSeconds, final String callbackId) {
            if (ioPool == null) {
                deliver(callbackId, errorObj("service unavailable"));
                return;
            }
            ioPool.execute(new Runnable() {
                @Override
                public void run() {
                    deliver(callbackId, doDownload(url, name, timeoutSeconds));
                }
            });
        }

        @JavascriptInterface
        public void readBase64(final String name, final String callbackId) {
            if (ioPool == null) {
                deliver(callbackId, errorObj("service unavailable"));
                return;
            }
            ioPool.execute(new Runnable() {
                @Override
                public void run() {
                    JSONObject o;
                    try {
                        String safe = sanitizeName(name);
                        File f = new File(pkgsDir(), safe);
                        if (safe.length() == 0 || !f.exists()) {
                            o = errorObj("not found");
                        } else if (f.length() > MAX_BASE64_BYTES) {
                            o = errorObj("file too large to verify in WebCrypto");
                        } else {
                            byte[] data = readAll(f);
                            o = new JSONObject();
                            o.put("ok", true);
                            o.put("name", safe);
                            o.put("size", data.length);
                            o.put("sha256", sha256Hex(data));
                            o.put("base64", Base64.encodeToString(data, Base64.NO_WRAP));
                        }
                    } catch (Throwable t) {
                        o = errorObj(t);
                    }
                    deliver(callbackId, o);
                }
            });
        }

        /**
         * Blocking variant of fetchText, kept as a fallback for callers that
         * cannot use callbacks. Blocks the WebView JS thread for up to
         * timeoutSeconds, so the web UI prefers fetchText(...).
         */
        @JavascriptInterface
        public String httpFetchText(String url, int timeoutSeconds) {
            return doFetchText(url, timeoutSeconds).toString();
        }
    }

    // ------------------------------------------------------------------
    // Version helpers
    // ------------------------------------------------------------------

    @SuppressWarnings("deprecation")
    private String versionName() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Throwable t) {
            return "0.3.0";
        }
    }

    @SuppressWarnings("deprecation")
    private int versionCode() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionCode;
        } catch (Throwable t) {
            return 3;
        }
    }
}
