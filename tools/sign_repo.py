#!/usr/bin/env python3
"""Sign a repository index with the RSA-2048 private key (asymmetric repo signature).
Usage: python3 tools/sign_repo.py <file> [private.pem]
Writes <file>.sig (512 hex chars). Install the matching modulus in /etc/aether/repo.pub
(or it must equal the built-in DEFAULT_RSA_N in system/aet/aet.c)."""
import subprocess, sys, os, tempfile
f = sys.argv[1]
key = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(__file__), "repo_private.pem")
sig = subprocess.check_output(["openssl", "dgst", "-sha256", "-sign", key, f])
assert len(sig) == 256, len(sig)
open(f + ".sig", "w").write(sig.hex() + "\n")
print("signed", f, "->", f + ".sig")
