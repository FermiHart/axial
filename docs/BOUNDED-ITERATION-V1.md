# Bounded iteration v1: fuel-priced recursion over bytes

SPDX-License-Identifier: LicenseRef-SPL-1.0

Axial has no loop syntax (grammar §3: recursion + fuel is the model).
This profile makes that model usable for byte scans without new syntax:

- `blob.len(data) -> u64` — byte length (embedded NUL counts; strings
  are length-delimited everywhere in this toolchain).
- `blob.get(data, i) -> u64` — byte value; **traps** out of range
  (fail-closed, builtin refusal AXI-R016 at the call site).
- `blob.slice(data, start, count) -> bytes` — clamped like text.slice.

Pattern: a helper cell recurses with an index counter and stops at
`blob.len(data)`; fuel prices every step deterministically, and the
VM call-depth wall (256) bounds live recursion frames. Scans longer
than the depth wall must chunk (slice the input per invocation) —
stated here, not hidden. Fixture: `tests/types/bytes_valid.axi`
recursive byte-sum; execution proof in `tests/arena-cells.sh`
(`sum_from` over CLI bytes args).

Deferred deliberately: a `for` syntax sugar. It would need grammar,
canon, types, codegen and VM surface for zero semantic gain over the
recursive pattern — revisit only if a real workload prices it.
