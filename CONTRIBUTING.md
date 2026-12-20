# Contributing to Aether Linux

Thanks for wanting to help! Aether Linux is a from-scratch Linux distribution: init, package manager,
runtime (AetherRT), desktop environment (Aurora Desktop), apps and browser are all written in this repo.

## Ways to help

- **Try it**: download the latest ISO / APK from [Releases](../../releases), boot it in QEMU, report bugs.
- **Report bugs**: open an issue with what you ran, what you expected, what happened (attach serial log if possible).
- **Send packages**: build an `.axp` app with `aet init myapp`, share it in the community repo.
- **Write code**: pick an item from [`docs/ROADMAP.md`](docs/ROADMAP.md) (the `1.x 规划` list) or `docs/GAPS.md`.
- **Docs / translations**: README and docs improvements are welcome.

## Building locally

```bash
# everything is built by GitHub Actions (.github/workflows/build.yml), but you can compile userland:
cd system && make BUILD=out
# rootfs + ISO need busybox/tcc/kernel artifacts — see scripts/mkrootfs.sh, scripts/mkiso.sh
```

## Code rules

- Userland is **C (gnu17)** with no external libraries except `zlib` (for `aet`) and `-lm`; keep it small and static-friendly.
- Keep the UI **English, bitmap-font** (8x16) — that is the project's design language.
- Bump the version in all places when releasing (see `tools/bump*.py` for the list).
- Test with `scripts/ui-test.sh` (host-side rendering) and `scripts/chroot-test.sh`.

## Commit / PR

- Small, focused commits; describe *what* and *why*.
- One feature or fix per PR. Fill in the PR template.
- By contributing you agree your changes are licensed under **Apache-2.0**.
