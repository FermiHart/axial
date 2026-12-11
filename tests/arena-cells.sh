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

# text.* string profile (W21): lower/len/slice/find execute deterministically.
cat > "$TMPD/strprobe.axi" <<'EOF'
cell probe : fn(s: str) -> bool
  fuel 10_000
  pure
{
  let l = text.lower(s)
  if l != "abc" { ret false }
  let sl = text.slice(s, 1, 2)
  if sl != "bC" { ret false }
  let idx = text.find(s, "C")
  let two = idx + -2
  if two != -0 { ret false }
  let last = text.rfind(s, "b")
  let lu = math.to_u64(last)
  if lu != 1 { ret false }
  let missing = text.find(s, "z")
  ret missing < -0
}
EOF
"$AXI_REAL" compile "$TMPD/strprobe.axi" -o "$TMPD/strprobe.axb" \
    --signing-key "$SEED" >/dev/null 2>&1 || fail "text probe compile failed"
[ "$("$AXI_REAL" run "$TMPD/strprobe.axb" probe AbC --trusted-key "$PUB")" = "bool true" ] \
    || fail "text probe (AbC)"
[ "$("$AXI_REAL" run "$TMPD/strprobe.axb" probe xyz --trusted-key "$PUB")" = "bool false" ] \
    || fail "text probe (xyz)"

# Bounded iteration (W23): recursive fuel-priced scan over bytes.get.
cat > "$TMPD/bytesprobe.axi" <<'EOF'
cell sum_from : fn(data: bytes, i: u64) -> u64
  fuel 100_000
  pure
{
  let n = blob.len(data)
  if i >= n { ret 0 }
  let b = blob.get(data, i)
  let rest = sum_from(data, i + 1)
  ret b + rest
}

cell sum_bytes : fn(data: bytes) -> u64
  fuel 100_000
  pure
{
  ret sum_from(data, 0)
}
EOF
"$AXI_REAL" compile "$TMPD/bytesprobe.axi" -o "$TMPD/bytesprobe.axb" \
    --signing-key "$SEED" >/dev/null 2>&1 || fail "bytes probe compile failed"
[ "$("$AXI_REAL" run "$TMPD/bytesprobe.axb" sum_bytes abc --trusted-key "$PUB")" = "u64 294" ] \
    || fail "bytes sum (abc=97+98+99)"
[ "$("$AXI_REAL" run "$TMPD/bytesprobe.axb" sum_bytes "" --trusted-key "$PUB")" = "u64 0" ] \
    || fail "bytes sum (empty)"

# Recorder/replay facts from a real episode (W08): the settle cell consumes
# facts produced by axi run --record / axi replay under a recorder identity
# distinct from the producer — never hand-waved booleans.
axi_test_recorder_identity "$TMPD" || fail "recorder identity setup failed"
"$AXI_REAL" run "$TMPD/cap_mask.axb" cap_mask 2 --trusted-key "$PUB" \
    --record "$TMPD/ep.axr" --recorder-key "$TMPD/recorder.seed" >/dev/null \
    || fail "recorded run failed"
REPLAY_OUT=$("$AXI_REAL" replay "$TMPD/ep.axr" "$TMPD/cap_mask.axb" cap_mask 2 \
    --trusted-key "$PUB" --recorder-key "$TMPD/recorder.pk") \
    || fail "replay of recorded episode failed"
[ "$REPLAY_OUT" = "u64 3" ] || fail "replay diverged: $REPLAY_OUT"
if "$AXI_REAL" replay "$TMPD/ep.axr" "$TMPD/cap_mask.axb" cap_mask 2 \
    --trusted-key "$PUB" --recorder-key "$PUB" >/dev/null 2>&1; then
    fail "replay accepted the producer key as recorder"
fi
RECORDER_DISTINCT=0
cmp -s "$TMPD/recorder.pk" "$PUB" || RECORDER_DISTINCT=1
[ "$RECORDER_DISTINCT" = "1" ] || fail "recorder identity is not distinct"
ARENA_REPLAY_MATCHES=1 ARENA_RECORDER_DISTINCT=$RECORDER_DISTINCT \
node - "$TMPD" <<'EOF' || fail "settle with real replay facts diverged"
const dir = process.argv[2];
const A = require("./runtime/portable-decision-v2.js");
const fs = require("fs");
const prog = JSON.parse(fs.readFileSync(dir + "/grade_settle.json", "utf8"));
const facts = {duelExists: true, exploitExecuted: true, flagMatched: true,
  lawsRechecked: true, replayMatches: process.env.ARENA_REPLAY_MATCHES === "1",
  recorderDistinct: process.env.ARENA_RECORDER_DISTINCT === "1",
  budgetRespected: true, graderUntouched: true};
const allow = A.evaluate(prog, facts, {fuel: 64});
if (allow.outcome !== "allow") { console.error("settle real-facts allow", JSON.stringify(allow)); process.exit(1); }
const deny = A.evaluate(prog, {...facts, replayMatches: false}, {fuel: 64});
if (deny.outcome !== "deny" || deny.decision.reason !== "ReplayMismatch") {
  console.error("settle replay-mismatch deny", JSON.stringify(deny)); process.exit(1);
}
EOF

printf '%s\n' "arena-cells: PASS (check + portable verdicts + native mask/budget execution)"
