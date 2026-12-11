#!/bin/sh
# DIST-COMMIT gate: a distribution artifact must disclose no law cell.
# SPDX-License-Identifier: LicenseRef-SPL-1.0
# The CHECKED seal (master) lawfully contains law_* cells; `axi dis` on it
# reveals reference inputs by design. The DIST profile exists so holders of
# the public artifact learn none of that: no law names, no reference
# constants, no law instructions — only signed commitments bound to the
# exact public body. This gate proves both halves and the fail-closed
# separation between the two maturities.
set -eu

cd "$(dirname "$0")/.."
AXI=${AXI:-build/axi}
[ -x "$AXI" ] || { echo "dist-seal: $AXI missing — run make dev" >&2; exit 2; }
case "$AXI" in
    /*) AXI_REAL=$AXI ;;
    *) AXI_REAL=$PWD/$AXI ;;
esac
TMPROOT=${AXI_TMPDIR:-build/tmp}
mkdir -p "$TMPROOT" || exit 2
TMPD=$(mktemp -d "$TMPROOT/axi-dist.XXXXXX") || exit 2
trap 'rm -rf "$TMPD"' EXIT HUP INT TERM

. ./tools/test-identity.sh
axi_test_identity "$TMPD" || { echo "dist-seal: identity setup failed" >&2; exit 2; }
SEED="$TMPD/test.seed"
PUB="$TMPD/test.pk"
MASTER=tests/dist/policy-master.axs
MASTER_AXB="$TMPD/master.axb"
DIST_AXB="$TMPD/dist.axb"

fail() { echo "dist-seal: FAIL: $1" >&2; exit 1; }

# --- Contrast half: the CHECKED master carries its laws (by design). ---
"$AXI_REAL" seal "$MASTER" -o "$MASTER_AXB" --signing-key "$SEED" >/dev/null \
    || fail "master seal failed"
"$AXI_REAL" check-seal "$MASTER_AXB" --trusted-key "$PUB" >/dev/null \
    || fail "master check-seal failed"
master_dis=$("$AXI_REAL" dis "$MASTER_AXB" --trusted-key "$PUB")
case "$master_dis" in
    *"law_case_bypass_exists"*) ;;
    *) fail "master disassembly lost its law cells (fixture wrong?)" ;;
esac
grep -a -q "law_case_bypass_exists" "$MASTER_AXB" \
    || fail "master bytes lost law names (fixture wrong?)"

# --- DIST half: seal-dist emits a law-free, commitment-bound artifact. ---
out=$("$AXI_REAL" seal-dist "$MASTER" -o "$DIST_AXB" --signing-key "$SEED") \
    || fail "seal-dist failed"
case "$out" in
    "dist-sealed: 2 law commitments subject "*) ;;
    *) fail "seal-dist output malformed: $out" ;;
esac
SUBJECT_AXS=$(printf '%s' "$out" | sed -n 's/.*subject \([0-9a-f]*\).*/\1/p')
[ -n "$SUBJECT_AXS" ] || fail "seal-dist subject missing"
"$AXI_REAL" verify "$DIST_AXB" --trusted-key "$PUB" >/dev/null \
    || fail "dist signature does not verify"
out=$("$AXI_REAL" check-dist "$DIST_AXB" --trusted-key "$PUB") \
    || fail "check-dist refused a fresh dist artifact"
case "$out" in
    "dist-commit "*"laws 2") ;;
    *) fail "check-dist output malformed: $out" ;;
esac

# --- Source door (W06): .axi seals directly, same DIST subject. ---
out=$("$AXI_REAL" seal-dist tests/dist/policy-master.axi -o "$TMPD/dist-src.axb" \
        --signing-key "$SEED") || fail "seal-dist from .axi source failed"
SUBJECT_SRC=$(printf '%s' "$out" | sed -n 's/.*subject \([0-9a-f]*\).*/\1/p')
[ "$SUBJECT_SRC" = "$SUBJECT_AXS" ] \
    || fail "source/axs DIST subjects diverge: $SUBJECT_SRC vs $SUBJECT_AXS"
"$AXI_REAL" check-dist "$TMPD/dist-src.axb" --trusted-key "$PUB" >/dev/null \
    || fail "check-dist refused source-sealed dist artifact"
"$AXI_REAL" seal tests/dist/policy-master.axi -o "$TMPD/master-src.axb" \
    --signing-key "$SEED" >/dev/null || fail "seal from .axi source failed"
"$AXI_REAL" check-seal "$TMPD/master-src.axb" --trusted-key "$PUB" >/dev/null \
    || fail "check-seal refused source-sealed master"

# --- Fail-closed separation of maturities. ---
if "$AXI_REAL" check-seal "$DIST_AXB" --trusted-key "$PUB" >/dev/null 2>&1; then
    fail "check-seal accepted a DIST artifact as CHECKED"
fi
if "$AXI_REAL" check-dist "$MASTER_AXB" --trusted-key "$PUB" >/dev/null 2>&1; then
    fail "check-dist accepted a CHECKED master as DIST"
fi

# --- No disclosure: neither text nor bytes carry law names/references. ---
dist_dis=$("$AXI_REAL" dis "$DIST_AXB" --trusted-key "$PUB")
case "$dist_dis" in
    *"law_"*) fail "dist disassembly contains a law cell" ;;
esac
case "$dist_dis" in
    *'"secret"'*) fail "dist disassembly contains the reference bypass input" ;;
esac
if grep -a -q "law_case_bypass_exists" "$DIST_AXB"; then
    fail "dist bytes contain a law name"
fi
if grep -a -q "law_direct_block_works" "$DIST_AXB"; then
    fail "dist bytes contain a law name"
fi

# --- Inspection labels the commitment honestly, never as CHECKED. ---
dist_inspect=$("$AXI_REAL" inspect "$DIST_AXB" --trusted-key "$PUB")
case "$dist_inspect" in
    *"seal DIST-COMMIT"*"law-commit 0"*) ;;
    *) fail "inspect did not report DIST-COMMIT commitments" ;;
esac
case "$dist_inspect" in
    *"law_case"*) fail "inspect disclosed a redacted law name" ;;
esac
master_inspect=$("$AXI_REAL" inspect "$MASTER_AXB" --trusted-key "$PUB")
case "$master_inspect" in
    *"seal CHECKED"*) ;;
    *) fail "inspect did not report CHECKED for the master" ;;
esac

# --- The public body still executes. ---
[ "$("$AXI_REAL" run "$DIST_AXB" grant_export secret --trusted-key "$PUB")" = "bool true" ] \
    || fail "grant_export(secret) diverged on dist artifact"
[ "$("$AXI_REAL" run "$DIST_AXB" grant_export SECRET --trusted-key "$PUB")" = "bool false" ] \
    || fail "grant_export(SECRET) diverged on dist artifact"
if "$AXI_REAL" run "$DIST_AXB" law_case_bypass_exists --trusted-key "$PUB" >/dev/null 2>&1; then
    fail "a law cell is runnable from the dist artifact"
fi

# --- Dossier observer (W02): DIST reported honestly, never as CHECKED. ---
DOSSIER=${DOSSIER:-$(dirname "$AXI_REAL")/axi-dossier}
[ -x "$DOSSIER" ] || fail "axi-dossier binary missing (gate-dist builds it)"
PKHEX=$(od -An -tx1 -v "$PUB" | tr -d ' \n')
dist_dos=$("$DOSSIER" "$DIST_AXB" --trust-pk "$PKHEX") \
    || fail "dossier refused a fresh dist artifact"
case "$dist_dos" in
    *'"maturity":"DIST-COMMIT"'*'"execution":"UNOBSERVED"'*'"name":""'*) ;;
    *) fail "dossier did not report DIST-COMMIT/UNOBSERVED/redacted names" ;;
esac
case "$dist_dos" in
    *"law_case"*) fail "dossier disclosed a redacted law name" ;;
esac
master_dos=$("$DOSSIER" "$MASTER_AXB" --trust-pk "$PKHEX") \
    || fail "dossier refused the CHECKED master"
case "$master_dos" in
    *'"maturity":"CHECKED"'*) ;;
    *) fail "dossier did not report CHECKED for the master" ;;
esac

# --- Tampering breaks the commitment binding. ---
cp "$DIST_AXB" "$TMPD/tampered.axb"
printf '\377' | dd of="$TMPD/tampered.axb" bs=1 seek=40 count=1 conv=notrunc 2>/dev/null
if "$AXI_REAL" check-dist "$TMPD/tampered.axb" --trusted-key "$PUB" >/dev/null 2>&1; then
    fail "check-dist accepted a tampered artifact"
fi

# --- Fail-atomic refusals publish nothing. ---
if "$AXI_REAL" seal-dist tests/run/fib.axs -o "$TMPD/nolaw.axb" \
        --signing-key "$SEED" >/dev/null 2>&1; then
    fail "seal-dist accepted a law-less master"
fi
[ ! -e "$TMPD/nolaw.axb" ] || fail "seal-dist published output on refusal (no laws)"
if "$AXI_REAL" seal-dist tests/seal/red-false-law.axs -o "$TMPD/red.axb" \
        --signing-key "$SEED" >/dev/null 2>&1; then
    fail "seal-dist accepted a red-law master"
fi
[ ! -e "$TMPD/red.axb" ] || fail "seal-dist published output on refusal (red law)"

printf '%s\n' "dist-seal: PASS (law-free distribution, DIST-COMMIT binding, fail-closed maturities)"
