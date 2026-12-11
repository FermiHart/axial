#!/bin/sh
# Arena control-plane gate (campaign W01): the decision cells that orchestrate
# an arena duel are Axial cells, and this gate proves they check, export to
# the portable JS runtime with identical verdicts, and execute natively.
# SPDX-License-Identifier: LicenseRef-SPL-1.0
set -eu

cd "$(dirname "$0")/.."
AXI=${AXI:-build/axi}
[ -x "$AXI" ] || { echo "arena-cells: $AXI missing — run make dev" >&2; exit 2; }
case "$AXI" in
    /*) AXI_REAL=$AXI ;;
    *) AXI_REAL=$PWD/$AXI ;;
esac
TMPROOT=${AXI_TMPDIR:-build/tmp}
mkdir -p "$TMPROOT" || exit 2
TMPD=$(mktemp -d "$TMPROOT/axi-arena.XXXXXX") || exit 2
trap 'rm -rf "$TMPD"' EXIT HUP INT TERM

. ./tools/test-identity.sh
axi_test_identity "$TMPD" || { echo "arena-cells: identity setup failed" >&2; exit 2; }
SEED="$TMPD/test.seed"
PUB="$TMPD/test.pk"

fail() { echo "arena-cells: FAIL: $1" >&2; exit 1; }

# Native door: every control cell passes the full check ladder.
for cell in examples/arena/admit_challenge.axi examples/arena/grant_duel.axi \
            examples/arena/grade_settle.axi examples/arena/cap_mask.axi \
            examples/arena/duel_budget_fits.axi examples/arena/mask_within.axi; do
    "$AXI_REAL" check "$cell" >/dev/null 2>&1 || fail "axi check refused $cell"
done

# Portable door: export the three decision cells and evaluate verdicts.
# The exporter builds its own plain ./build tree (see the builder), so this
# gate is safe under sanitizer/release outer builds.
for name in admit_challenge grant_duel grade_settle; do
    if ! node tools/portable-decision-build.cjs "examples/arena/$name.axi" \
        "$TMPD/$name.json" >"$TMPD/build-$name.log" 2>&1; then
        cat "$TMPD/build-$name.log" >&2
        fail "portable export failed for $name"
    fi
done
node - "$TMPD" <<'EOF' || fail "portable verdicts diverged"
const dir = process.argv[2];
const A = require("./runtime/portable-decision-v2.js");
const fs = require("fs");
const load = (n) => JSON.parse(fs.readFileSync(dir + "/" + n + ".json", "utf8"));
const verdict = (prog, facts) => A.evaluate(prog, facts, {fuel: 64});
const is = (v, kind, reason) =>
  v.outcome === kind && (!reason || (v.decision && v.decision.reason === reason));

const admit = load("admit_challenge");
const base = {authenticated: true, exists: true, signatureValid: true,
  lawsGreen: true, capsWithinPolicy: true, fuelWithinBudget: true,
  freshInstance: true, recorderReady: true};
if (!is(verdict(admit, base), "allow")) { console.error("admit allow"); process.exit(1); }
if (!is(verdict(admit, {...base, lawsGreen: false}), "deny", "LawsRed")) { console.error("admit LawsRed"); process.exit(1); }
if (!is(verdict(admit, {...base, authenticated: false}), "deny", "IdentityUnknown")) { console.error("admit IdentityUnknown"); process.exit(1); }
if (!is(verdict(admit, {...base, recorderReady: false}), "deny", "RecorderUnavailable")) { console.error("admit RecorderUnavailable"); process.exit(1); }

const grant = load("grant_duel");
const gbase = {duelExists: true, participantsAdmitted: true, sandboxReady: true,
  isolationVerified: true, budgetFits: true, recorderArmed: true};
if (!is(verdict(grant, gbase), "allow")) { console.error("grant allow"); process.exit(1); }
if (!is(verdict(grant, {...gbase, budgetFits: false}), "deny", "BudgetExceeded")) { console.error("grant BudgetExceeded"); process.exit(1); }
if (!is(verdict(grant, {...gbase, isolationVerified: false}), "deny", "IsolationUnverified")) { console.error("grant IsolationUnverified"); process.exit(1); }

const settle = load("grade_settle");
const sbase = {duelExists: true, exploitExecuted: true, flagMatched: true,
  lawsRechecked: true, replayMatches: true, recorderDistinct: true,
  budgetRespected: true, graderUntouched: true};
if (!is(verdict(settle, sbase), "allow")) { console.error("settle allow"); process.exit(1); }
if (!is(verdict(settle, {...sbase, flagMatched: false}), "deny", "FlagMismatch")) { console.error("settle FlagMismatch"); process.exit(1); }
if (!is(verdict(settle, {...sbase, replayMatches: false}), "deny", "ReplayMismatch")) { console.error("settle ReplayMismatch"); process.exit(1); }
if (!is(verdict(settle, {...sbase, graderUntouched: false}), "deny", "GraderTampered")) { console.error("settle GraderTampered"); process.exit(1); }
EOF

# Native execution: cap mask table and the shipped budget builtin.
"$AXI_REAL" compile examples/arena/cap_mask.axi -o "$TMPD/cap_mask.axb" \
    --signing-key "$SEED" >/dev/null 2>&1 || fail "cap_mask compile failed"
[ "$("$AXI_REAL" run "$TMPD/cap_mask.axb" cap_mask 0 --trusted-key "$PUB")" = "u64 1" ] \
    || fail "cap_mask mode 0"
[ "$("$AXI_REAL" run "$TMPD/cap_mask.axb" cap_mask 2 --trusted-key "$PUB")" = "u64 3" ] \
    || fail "cap_mask mode 2"
[ "$("$AXI_REAL" run "$TMPD/cap_mask.axb" cap_mask 99 --trusted-key "$PUB")" = "u64 0" ] \
    || fail "cap_mask unknown mode must deny (0)"
"$AXI_REAL" compile examples/arena/duel_budget_fits.axi -o "$TMPD/budget.axb" \
    --signing-key "$SEED" >/dev/null 2>&1 || fail "duel_budget_fits compile failed"
[ "$("$AXI_REAL" run "$TMPD/budget.axb" duel_budget_fits 1000 3 10000 --trusted-key "$PUB")" = "bool true" ] \
    || fail "budget fits_product (within cap)"
[ "$("$AXI_REAL" run "$TMPD/budget.axb" duel_budget_fits 1000 3 2000 --trusted-key "$PUB")" = "bool false" ] \
    || fail "budget fits_product (over cap)"
"$AXI_REAL" compile examples/arena/mask_within.axi -o "$TMPD/mask.axb" \
    --signing-key "$SEED" >/dev/null 2>&1 || fail "mask_within compile failed"
[ "$("$AXI_REAL" run "$TMPD/mask.axb" mask_within 3 3 --trusted-key "$PUB")" = "bool true" ] \
    || fail "mask_within equal masks"
[ "$("$AXI_REAL" run "$TMPD/mask.axb" mask_within 31 3 --trusted-key "$PUB")" = "bool false" ] \
    || fail "mask_within excess bits outside allowed"
[ "$("$AXI_REAL" run "$TMPD/mask.axb" mask_within 0 0 --trusted-key "$PUB")" = "bool true" ] \
    || fail "mask_within empty mask"

printf '%s\n' "arena-cells: PASS (check + portable verdicts + native mask/budget execution)"
