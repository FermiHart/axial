/* axial — determinism trace (W17 / AXI-P1, batched since Wave 3). Bear Core.
 * SPDX-License-Identifier: LicenseRef-SPL-1.0
 *
 * AXI-P1 claims: the same cell on the same inputs runs the same way twice.
 * A claim needs a witness, and the witness is a HASH CHAIN over the machine
 * state history:
 *
 *     h_0     = SHA-256("AXI-TRACE-v1" || mod_hash)
 *     h_{k+1} = SHA-256(h_k || batch_k)
 *
 * A batch is the concatenation of up to 1024 consecutive step records (or
 * fewer when the 64 KiB batch buffer fills first); a verdict always closes
 * the pending batch first and then links on its own, exactly as a step
 * used to. Batching is what Wave 3 buys: the chain used to pay one
 * one-shot SHA-256 (plus padding and finalisation) PER INSTRUCTION, which
 * made --trace ~76x slower than the run it witnessed. The bytes hashed
 * are the same bytes, in the same order — only the link granularity
 * changed, so order, truncation and reordering are still caught by the
 * tip (a dropped or swapped record changes its batch, and every later
 * link with it). /AXI-INV-029/
 *
 * Each step record carries only the registers that CHANGED since the
 * previous recorded step in the same frame (a diff), not the whole
 * window: the pre-state of step n+1 is still the post-state of step n,
 * reconstructed by applying each step's diff to the previous window.
 * The first step of a frame records the full window (a call frame
 * starts with fresh registers), as does any step whose register count
 * changes. A step that changes nothing records a header with an empty
 * diff. The diff itself is computed by the caller, which owns the
 * register window; the trace only encodes what it is given. Strings
 * are compared and stored BY CONTENT (length + bytes), never by
 * pointer, so the witness never depends on host addresses.
 *
 * Three properties this shape buys, each of them a bug this house refuses:
 *
 *  - ORDER lives in the shape /AXI-INV-029/. Swap two steps and every later
 *    link changes. A commutative fold (xor/sum of per-step hashes) would call
 *    two different executions identical: it witnesses a MULTISET of steps,
 *    not a history. That is not determinism, it is bookkeeping.
 *
 *  - NO HOST ADDRESS enters the chain /AXI-INV-030/. Values are fed as a
 *    canonical projection (kind, then payload; strings by length + bytes).
 *    Hashing a runtime value struct wholesale would feed its borrowed
 *    `const char *` into the chain: two runs of one cell would disagree for
 *    no semantic reason (ASLR), and P1 would be unprovable. Hence the API
 *    takes projected scalars and never a value pointer.
 *
 *  - ONE HASH DOOR. The chain is built from axi_sha256, the same SHA-256
 *    that seals the Beyond boot chain. A streaming primitive of its own
 *    would be a second door /INV-199 spirit/, so the chain uses the one-shot
 *    door once per link — the boot chain's own shape. Batching only calls
 *    that door less often, over more bytes at a time.
 *
 *  - THE PROGRAM IS IN THE SEED /AXI-INV-032/. h_0 binds the module's
 *    src_hash (W14), so the witness answers "module M ran this way", not the
 *    weaker "some program ran this way". With a constant seed, two modules
 *    that merely share an instruction stream sealed IDENTICAL traces — a
 *    trace could then be presented as evidence about an artifact it never
 *    touched, which is the one thing a flight recorder may not do.
 *
 * FORMAT BREAK (Wave 3): the v2 tip differs from the v1 tip for the same
 * execution, because v1 linked every step and v2 links batches of diff
 * records. The seed h_0 is unchanged and the verdict still links on its
 * own, but a tip sealed by a pre-v2 binary will not match a v2 replay.
 * Replay therefore accepts BOTH tips: when it re-runs an episode whose
 * stored trace_root is non-zero it also maintains the legacy v1 chain
 * (one link per step over the full window, byte-identical to the old
 * encoding) and accepts the episode if either tip matches. See
 * axi_trace_set_dual / axi_trace_hex_legacy. New episodes are recorded
 * and verified with the v2 tip; the v1 chain is computed only in that
 * replay path, never on the run hot path.
 *
 * The trace is a witness, not a log: it is written to no file and costs
 * nothing when off (`--trace` opts in).
 */
#ifndef AXI_TRACE_H
#define AXI_TRACE_H

#include "axi_mem_account.h"
#include <stdint.h>
#include <stddef.h>

/* One projected register value, as handed to axi_trace_step. `s` is
 * borrowed; the caller must only keep it alive for the call. */
typedef struct {
    uint8_t kind;
    uint8_t aux;
    uint8_t pay_kind;
    uint64_t bits;
    const char *s;
    uint32_t slen;
} axi_trace_reg;

typedef struct {
    uint8_t  h[32];
    uint64_t steps;
    uint8_t *rec;      /* previous hash prefix + batch scratch */
    size_t   cap;      /* batch payload capacity; allocation is 32 + cap */
    size_t   cur;      /* batch bytes used; no file-static state in this door */
    int      oom;      /* fail-closed: a trace that could not be built lies */
    int      sealed;   /* prepared scratch cannot allocate during dispatch */
    axi_mem_account *owner; /* optional; caller-owned and explicit */
    /* Wave 3 — batched diff records. The header stores only the fuel
     * delta from the previous step (fuel only moves forward) and the
     * cell/nregs only when they changed. */
    uint32_t prev_cell;
    uint32_t prev_nregs;
    uint64_t prev_fuel;
    uint32_t batch_steps;    /* steps accumulated in the pending batch */
    size_t   max_string;     /* longest string the prepared scratch covers */
    uint32_t max_regs;       /* widest window the prepared scratch covers */
    /* Legacy v1 chain (dual mode only): h1 is the tip of the old
     * one-link-per-step chain over the full window, maintained so replay
     * can still verify episodes sealed before Wave 3. rec1 is its
     * one-record scratch. */
    uint8_t  h1[32];
    uint8_t *rec1;
    size_t   rec1_cap;
    int      dual;
} axi_trace;

/* mod_hash: the module's src_hash (W14). Binding the artifact's identity into
 * h_0 is what makes the tip evidence ABOUT a module /AXI-INV-032/. */
void axi_trace_init(axi_trace *t, const uint8_t mod_hash[32]);
/* The account must outlive the trace. NULL selects the legacy unaccounted
 * allocation path used by axi_trace_init. */
void axi_trace_init_accounted(axi_trace *t, const uint8_t mod_hash[32],
                               axi_mem_account *account);
/* Reserve the batch buffer before execution and prohibit later growth.
 * max_regs is the widest register window the run can reach and max_string
 * the longest string value it can record; a step that exceeds either
 * fails closed (oom), exactly as a record that outgrew the old
 * one-record scratch did. Returns zero without sealing when the
 * reservation fails. When dual mode was set before this call, the legacy
 * one-record scratch is reserved too. */
int axi_trace_prepare(axi_trace *t, uint32_t max_regs, size_t max_string);
void axi_trace_free(axi_trace *t);

/* Record one executed instruction: the pre-state register window, taken
 * at the top of the dispatch loop so no instruction can escape it. The
 * caller diffs the window against the previous recorded step in the
 * same frame: when full is set, vals holds all nregs registers in
 * order (idx ignored); otherwise vals holds the nvals registers that
 * changed, with idx[k] the register number of vals[k]. The record is
 * appended to the pending batch, which links into the chain every 1024
 * steps, when full, or at the next verdict/flush. window is the full
 * window (nregs entries) and is required only when dual mode is on —
 * it feeds the legacy v1 chain; it may be NULL otherwise. */
void axi_trace_step(axi_trace *t, uint32_t cell, uint32_t pc,
                    uint8_t op, uint64_t fuel, uint32_t nregs, int full,
                    uint32_t nvals, const uint8_t *idx,
                    const axi_trace_reg *vals,
                    const axi_trace_reg *window);

/* Flush the pending batch into the chain. Called by verdict and by hex;
 * a no-op when the batch is empty. */
void axi_trace_flush(axi_trace *t);

/* Maintain the legacy v1 chain alongside the v2 chain, so replay of an
 * episode sealed before Wave 3 still verifies. Set after init and before
 * the run (prepare reserves the legacy scratch); setting it after prepare
 * fails closed at the first step. Only the replay path sets this. */
void axi_trace_set_dual(axi_trace *t);

/* The verdict is a link too: a deterministic failure is still a determinism
 * claim, so a trap belongs in the witness (this is what lets AXI-P2 lean on
 * the same chain in W18). Flushes the pending batch, then links the
 * verdict record on its own (and into the legacy chain when dual). */
void axi_trace_verdict(axi_trace *t, const char *code);

/* Hex of the v2 tip. Flushes the pending batch first, so the tip always
 * covers every recorded step even if no verdict was sealed. */
void axi_trace_hex(axi_trace *t, char out[65]);
/* Hex of the legacy v1 tip; all zeros when dual mode is off. */
void axi_trace_hex_legacy(const axi_trace *t, char out[65]);

#endif /* AXI_TRACE_H */
