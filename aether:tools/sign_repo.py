#!/usr/bin/env python3
"""Sign a repository index with the RSA-2048 private key (asymmetric repo signature).
Usage: python3 tools/sign_repo.py <file> <private.pem>
       (or set AETHER_REPO_PRIVATE=/path/to/private.pem in the environment)
Writes <file>.sig (512 hex chars). Install the matching modulus in /etc/aether/repo.pub
(or it must equal the built-in DEFAULT_RSA_N in system/aet/aet.c).
SECURITY: the private key is NEVER stored in this repository (the old
tools/repo_private.pem was rotated/revoked in 2.6.1). Keep it outside the tree
or in a CI secret; the CI workflows read AETHER_REPO_PRIVATE_PEM from secrets."""
import subprocess, sys, os
if len(sys.argv) < 2:
    sys.exit("usage: sign_repo.py <file> <private.pem>  (or AETHER_REPO_PRIVATE)")
f = sys.argv[1]
key = sys.argv[2] if len(sys.argv) > 2 else os.environ.get("AETHER_REPO_PRIVATE", "")
if not key:
    sys.exit("sign_repo.py: no private key given (arg or AETHER_REPO_PRIVATE); "
             "the private key is intentionally not kept in the repo")
if not os.path.isfile(key):
    sys.exit("sign_repo.py: private key not found: " + key)
sig = subprocess.check_output(["openssl", "dgst", "-sha256", "-sign", key, f])
assert len(sig) == 256, len(sig)
open(f + ".sig", "w").write(sig.hex() + "\n")
print("signed", f, "->", f + ".sig")
