# DIST-COMMIT v1: law-free distribution artifacts for checked modules

SPDX-License-Identifier: LicenseRef-SPL-1.0

## The leak this closes

A CHECKED artifact (`axi seal`) contains its `law_*` cells: bytecode,
constants and names. Any holder of the `.axb` plus the producer's *public*
key can run `axi dis` and read every reference input the laws encode.
For most modules that transparency is a feature. For modules whose laws
*are* the secret — benchmark answers, challenge references, unreleased
regression cases — distribution of the CHECKED artifact discloses the
answer by construction.

DIST-COMMIT is the distribution profile for that case: same signed v7
container, same AXPC certificate shape, but the body carries **no law
cells**, and the certificate carries only redacted commitments.

## Commands

```sh
axi seal-dist master.axs -o public.axb --signing-key SEED
axi check-dist public.axb --trusted-key PK       # holder-side commitment check
axi check-seal master.sealed.axb --trusted-key PK # recorder-side, master only
```

`seal-dist` runs the master's laws exactly as `axi seal` does (pure,
CAP-free, zero-argument boolean laws; any red/trapping law, a law-less
master, or a law-less public body refuses with **no artifact written**),
then emits the law-free body signed by the producer.

## Certificate semantics (maturity = `AXPC_MATURITY_DIST` = 2)

- One entry per master law, in master order: redacted name (length 0),
  sequential cell index, per-law `iface_hash` and `body_hash`, budget,
  fuel used, `result BOOL`, verdict `TRUE`; aggregate budget/fuel.
- `subject_root` = SHA-256 over
  `"AXI-SEAL-DIST-SUBJECT-v1" || encode(public body, no certificate) ||
  per-law(iface_hash || body_hash || budget:u64le || fuel_used:u64le ||
  result_kind:u32le || verdict:u32le)`.
  Checker protocol/semantics identities are verified against this
  toolchain exactly as for CHECKED.
- Verification (`check-dist`, loader static admission) proves: signature
  by the selected trusted key; well-formed redacted entries; aggregates;
  **no `law_*` cell in the body** (one present = not a distribution
  artifact); subject binding recomputes. It proves nothing about law
  outcomes beyond the producer's signed commitment.

## Fail-closed separation (non-negotiables)

- DIST is **never** CHECKED: `check-seal` and proof-required embed
  admission (`execute`) refuse DIST artifacts; `check-dist` refuses
  CHECKED masters. `inspect` reports `DIST-COMMIT`, never `CHECKED`.
- The recorder/grader re-executes the **master** with `check-seal` and
  matches its law hashes/fuel to the commitments. A holder cannot do
  this — that asymmetry is the point.
- Old readers fail closed: pre-DIST verifiers reject maturity 2.

## Residual disclosure (stated, not hidden)

Law count, budgets and fuel used are metadata the certificate commits
(per-law hashes are 32-byte commitments). A guessed *entire law body*
can be tested against its body hash offline, so low-entropy laws get
only the protection of not being handed over directly. DIST-COMMIT
closes plaintext disclosure (`dis` and raw bytes); it is not
encryption and must not be sold as confidentiality for guessable laws.

## Gate

`make gate-dist` — `tests/dist-seal.sh` over `tests/dist/policy-master.axs`:
master/check-seal contrast, law-free disassembly and bytes, maturity
separation, honest inspect labels, execution of the public body,
tamper refusal, and fail-atomic refusals (no output file).
