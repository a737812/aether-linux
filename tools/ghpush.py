#!/usr/bin/env python3
"""Push a local directory to a GitHub repository as one commit using the Git Data API.
Useful when git-over-https is unavailable but REST API works.

usage: GITHUB_TOKEN=... python3 tools/ghpush.py <owner/repo> <dir> <message> [branch]
"""
import base64, json, os, sys, urllib.request, urllib.error

API = "https://api.github.com"

def req(method, path, token, data=None):
    url = API + path
    body = json.dumps(data).encode() if data is not None else None
    r = urllib.request.Request(url, data=body, method=method, headers={
        "Authorization": f"Bearer {token}",
        "Accept": "application/vnd.github+json",
        "User-Agent": "aether-ghpush",
        "Content-Type": "application/json",
    })
    import time
    last = None
    for attempt in range(5):
        try:
            with urllib.request.urlopen(r, timeout=90) as resp:
                raw = resp.read()
                return resp.status, (json.loads(raw) if raw else None)
        except urllib.error.HTTPError as e:
            raw = e.read()
            try:
                j = json.loads(raw)
            except Exception:
                j = {"message": raw.decode(errors="replace")[:300]}
            return e.code, j
        except Exception as e:
            last = e
            time.sleep(2 + attempt * 2)
    raise last

def main():
    if len(sys.argv) < 4:
        print(__doc__); sys.exit(2)
    repo, root, msg = sys.argv[1], sys.argv[2], sys.argv[3]
    branch = sys.argv[4] if len(sys.argv) > 4 else "main"
    token = os.environ.get("GITHUB_TOKEN")
    if not token:
        print("GITHUB_TOKEN not set"); sys.exit(1)

    # ensure default branch is `branch`
    st, info = req("GET", f"/repos/{repo}", token)
    if st == 200 and info.get("default_branch") != branch:
        req("PATCH", f"/repos/{repo}", token, {"default_branch": branch})

    skip_dirs = {".git", "work", "node_modules", "__pycache__", ".cache", ".tools", ".build"}
    files = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = sorted(d for d in dirnames if d not in skip_dirs)
        for fn in sorted(filenames):
            if fn.endswith((".pyc", ".o", ".ppm")): continue
            full = os.path.join(dirpath, fn)
            if os.path.islink(full): continue
            rel = os.path.relpath(full, root).replace(os.sep, "/")
            files.append((rel, full))
    print(f"pushing {len(files)} files to {repo}@{branch} ...")

    # Empty repositories cannot use the Git Data API until an initial commit exists.
    st0, _ = req("GET", f"/repos/{repo}/git/ref/heads/{branch}", token)
    if st0 != 200:
        init_content = base64.b64encode(b"# initializing\n").decode()
        st_i, res_i = req("PUT", f"/repos/{repo}/contents/README.md", token, {
            "message": "initialize repository", "content": init_content})
        if st_i not in (200, 201):
            print("init commit failed", st_i, res_i); sys.exit(1)
        print("created initial commit on", branch)

    tree = []
    for rel, full in files:
        data = open(full, "rb").read()
        st, res = req("POST", f"/repos/{repo}/git/blobs", token, {
            "content": base64.b64encode(data).decode(), "encoding": "base64"})
        if st != 201:
            print("blob failed", rel, st, res); sys.exit(1)
        mode = "100755" if (rel.endswith(".sh") or full.endswith(".py") or rel.startswith("scripts/")) else "100644"
        tree.append({"path": rel, "mode": mode, "type": "blob", "sha": res["sha"]})

    # current branch head?
    st, ref = req("GET", f"/repos/{repo}/git/ref/heads/{branch}", token)
    parent = None
    base_tree = None
    if st == 200 and ref and ref.get("object"):
        parent = ref["object"]["sha"]
        st, commit = req("GET", f"/repos/{repo}/git/commits/{parent}", token)
        if st == 200:
            base_tree = commit.get("tree", {}).get("sha")
    tree_payload = {"tree": tree}
    if base_tree:
        tree_payload["base_tree"] = base_tree
    st, newtree = req("POST", f"/repos/{repo}/git/trees", token, tree_payload)
    if st != 201:
        print("tree failed", st, newtree); sys.exit(1)
    commit_payload = {"message": msg, "tree": newtree["sha"]}
    if parent:
        commit_payload["parents"] = [parent]
    st, commit = req("POST", f"/repos/{repo}/git/commits", token, commit_payload)
    if st != 201:
        print("commit failed", st, commit); sys.exit(1)
    if parent:
        st, res = req("PATCH", f"/repos/{repo}/git/refs/heads/{branch}", token,
                      {"sha": commit["sha"], "force": False})
    else:
        st, res = req("POST", f"/repos/{repo}/git/refs", token,
                      {"ref": f"refs/heads/{branch}", "sha": commit["sha"]})
    if st not in (200, 201):
        print("ref update failed", st, res); sys.exit(1)
    print("pushed commit", commit["sha"], "->", f"https://github.com/{repo}/commit/{commit['sha']}")

if __name__ == "__main__":
    main()
