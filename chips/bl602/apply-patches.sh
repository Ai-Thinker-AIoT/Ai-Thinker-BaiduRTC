#!/usr/bin/env bash
# sdk-readonly: idempotent patch applier (patches/*.patch -> sdk/, apply once)
set -u
cd "$(dirname "$0")" || exit 1
cd sdk || exit 1
fail=0
for p in ../patches/*.patch; do
    [ -f "$p" ] || continue
    if git apply --check "$p" 2>/dev/null; then
        git apply "$p" && echo "APPLIED  $p"
    elif git apply -R --check "$p" 2>/dev/null; then
        echo "SKIPPED  $p (already applied)"
    else
        echo "FAILED   $p"
        fail=1
    fi
done
# toolchain exec bits (idempotent)
if [ -f toolchain/riscv/Linux/chmod755.sh ]; then
    (cd toolchain/riscv/Linux && bash chmod755.sh) && echo "TOOLCHAIN chmod755 OK"
fi
exit $fail
