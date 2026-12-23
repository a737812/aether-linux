#!/usr/bin/env python3
"""Static least-privilege assertions on the generated SELinux policy.

Run after tools/gen_selinux_policy.py.  The boot smoke test proves the policy
loads and runs cleanly; these checks prove the policy is not simply "allow
everything" (a policy that allows every access also produces zero AVCs).
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CONF = os.path.join(ROOT, "rootfs/etc/selinux/policy.conf")
POL = os.path.join(ROOT, "rootfs/etc/selinux/policy")

fail = 0
def check(cond, msg):
    global fail
    if cond:
        print("  ok: " + msg)
    else:
        print("FAIL: " + msg)
        fail = 1

text = open(CONF).read().splitlines()
rules = []   # (src, tgt, cls, set(perms))
for line in text:
    m = re.match(r"^allow\s+(\S+)\s+(\S+):(\S+)\s*\{\s*([^}]*)\};", line)
    if m:
        rules.append((m.group(1), m.group(2), m.group(3), set(m.group(4).split())))
print("policy.conf: %d allow rules" % len(rules))

WRITE_PERMS = {"write", "create", "unlink", "link", "rename", "setattr", "append",
               "add_name", "remove_name", "rmdir", "relabelfrom", "relabelto", "truncate"}
FILE_CLASSES = {"file", "dir", "lnk_file", "chr_file", "blk_file", "sock_file", "fifo_file"}

def perms_of(src, tgt, cls):
    out = set()
    for s, t, c, p in rules:
        if s == src and t == tgt and c == cls:
            out |= p
    return out

# 1) unprivileged domains must not be able to write files of other domains
for dom in ("app_t", "shell_t", "desktop_t"):
    for tgt in ("init_t", "desktop_t", "shell_t", "app_t", "kernel_t"):
        if tgt == dom:
            continue
        for cls in FILE_CLASSES:
            bad = perms_of(dom, tgt, cls) & WRITE_PERMS
            if bad:
                check(False, "%s cannot write %s:%s (found %s)" % (dom, tgt, cls, " ".join(sorted(bad))))
check(all(not (perms_of(d, t, c) & WRITE_PERMS)
          for d in ("app_t", "shell_t", "desktop_t")
          for t in ("init_t", "desktop_t", "shell_t", "app_t", "kernel_t") if t != d
          for c in FILE_CLASSES),
      "unprivileged domains cannot write files of other domains")
check(not perms_of("app_t", "shell_t", "file") & {"write", "create", "unlink", "rename", "setattr", "relabelfrom", "relabelto"},
      "app_t -> shell_t:file is read/execute/entrypoint only")
check(not perms_of("app_t", "init_t", "file") & WRITE_PERMS,
      "app_t cannot modify init_t executables")
check(not (perms_of("app_t", "shell_t", "process") & {"transition", "dyntransition"}),
      "app_t cannot transition into shell_t")
check(not (perms_of("app_t", "desktop_t", "process") & {"transition", "dyntransition"}),
      "app_t cannot transition into desktop_t")

# 2) the old blanket "ALL_TYPES x ALL classes" block must stay gone
broad_hits = 0
ALLOW_CROSS = {"fd", "process", "process2", "unix_stream_socket", "unix_dgram_socket",
               "tcp_socket", "udp_socket", "dccp_socket", "sctp_socket", "rawip_socket",
               "packet_socket", "key_socket", "socket", "netlink_socket", "node", "netif",
               "netmsg", "system"}
for s, t, c, p in rules:
    if s in ("desktop_t", "shell_t", "app_t") and t != s and t in ("init_t", "desktop_t", "shell_t", "app_t", "unconfined_t", "kernel_t"):
        if c not in ALLOW_CROSS and len(p) > 8:
            broad_hits += 1
check(broad_hits == 0, "no coarse allow-all rules against other domains (%d found)" % broad_hits)

# 3) initial SIDs must match Linux 6.6 initial_sid_to_string (devnull = 27)
sids = [l.split()[1] for l in text if l.startswith("sid ") and len(l.split()) == 2]
check(len(sids) == 27 and sids[-1] == "devnull",
      "27 initial SIDs declared and devnull is #27 (Linux 6.6 table)")
check(all(("sid %s system_u:" % s) in "\n".join(text) or ("sid %s " % s) in "\n".join(text) for s in sids),
      "every declared SID has an isid context")

# 4) filesystems use xattr labelling with explicit superblock SIDs
fsx = [l for l in text if l.startswith("fs_use_xattr ")]
check(len(fsx) == 3 and all(any(fs in l for l in fsx) for fs in ("rootfs", "tmpfs", "ext4")),
      "fs_use_xattr declared for rootfs/tmpfs/ext4")

# 5) no wildcard type rules or permissive domains
check(not any(l.startswith("permissive ") for l in text), "no permissive domains in the policy")
check(not any(" * " in l for l in text if l.startswith("allow ")), "no wildcard allow rules")

# 6) the compiled binary policy exists and is reasonably fresh
check(os.path.exists(POL) and os.path.getsize(POL) > 10000,
      "compiled binary policy present (%d bytes)" % (os.path.getsize(POL) if os.path.exists(POL) else 0))

if fail:
    print("selinux policy checks FAILED")
    sys.exit(1)
print("selinux policy checks passed")
