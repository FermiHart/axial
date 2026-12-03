/* axial — determinism trace (W17 / AXI-P1, batched since Wave 3). Bear Core.
 * SPDX-License-Identifier: LicenseRef-SPL-1.0
 * Doctrine and the three invariants it enforces: see axi_trace.h.
 *
 * Wave 3 shape: one batch buffer holds up to 1024 step records (or 64 KiB
 * of them, whichever fills first); each step records only the registers
 * that changed since the previous recorded step in the same frame. The
 * caller computes the diff (it owns the window); the trace only encodes
 * it. Records are written with direct memcpy into the pre-sized buffer —
 * one room check per step, no emit()/grow() per field — and the chain
 * links once per batch instead of once per instruction. The record bytes
 * themselves are big-endian on purpose (see below); the fuel delta is a
 * LEB128 varint, which is endian-neutral by construction. /AXI-INV-031/
 */
#include "axi_trace.h"
#include "axi_alloc.h"
#include "axi_hash.h"
#include <stdlib.h>
#include <string.h>

#define TRACE_SEED "AXI-TRACE-v1"
#define TRACE_BATCH_STEPS 1024u
#define TRACE_BATCH_BYTES 65536u
#define TRACE_HDR_MAX 24u    /* flags + pc + op + fuel varint + cell + nregs */
#define TRACE_V1_HDR 21u     /* cell + pc + op + fuel + nregs, legacy chain */

/* Record flags (v2 header). */
#define TRACE_F_CELL  0x01u  /* cell id follows (changed since last step) */
#define TRACE_F_NREGS 0x02u  /* nregs follows (changed since last step) */
#define TRACE_F_FULL  0x04u  /* full window follows (first step of a frame) */

static void *trace_alloc(axi_trace *t, size_t n) {
    if (n == 0) n = 1;
    return t->owner ? axi_mem_realloc(t->owner, NULL, n)
                    : axi_realloc(NULL, n);
}

static void trace_free_one(axi_trace *t, void *p) {
    if (!p) return;
    if (t->owner) (void)axi_mem_free(t->owner, p);
    else free(p);
}

/* Link the pending batch: h = SHA-256(h || batch). No-op when empty. */
static void link_batch(axi_trace *t) {
    if (t->batch_steps == 0) return;
    memcpy(t->rec, t->h, 32);
    axi_sha256(t->rec, 32 + t->cur, t->h);
    t->cur = 0;
    t->batch_steps = 0;
}

void axi_trace_flush(axi_trace *t) {
    if (!t || t->oom) return;
    link_batch(t);
}

/* h_0 = SHA-256("AXI-TRACE-v1" || mod_hash). The artifact's identity enters
 * the chain ONCE, at the root: every later link therefore speaks about this
 * module and no other. A constant seed made the tip say only "this
 * instruction stream ran somewhere". /AXI-INV-032/ */
void axi_trace_init(axi_trace *t, const uint8_t mod_hash[32]) {
    axi_trace_init_accounted(t, mod_hash, NULL);
}

void axi_trace_init_accounted(axi_trace *t, const uint8_t mod_hash[32],
                               axi_mem_account *account) {
    memset(t, 0, sizeof *t);
    t->owner = account;
    uint8_t seed[sizeof TRACE_SEED - 1 + 32];
    memcpy(seed, TRACE_SEED, sizeof TRACE_SEED - 1);
    memcpy(seed + sizeof TRACE_SEED - 1, mod_hash, 32);
    axi_sha256(seed, sizeof seed, t->h);
    memcpy(t->h1, t->h, 32);
}

void axi_trace_set_dual(axi_trace *t) {
    if (t) t->dual = 1;
}

/* Checked size arithmetic for prepare: 0 on overflow, 1 with *out set. */
static int size_add(size_t a, size_t b, size_t *out) {
    if (a > (size_t)-1 - b) return 0;
    *out = a + b;
    return 1;
}

static int size_mul_add(size_t n, size_t per, size_t base, size_t *out) {
    size_t prod;
    if (per != 0 && n > (size_t)-1 / per) return 0;
    prod = n * per;
    return size_add(prod, base, out);
}

int axi_trace_prepare(axi_trace *t, uint32_t max_regs, size_t max_string) {
    size_t per_v1, per_v2, max_record, batch_cap, rec1_cap = 0;
    uint8_t *rec = NULL, *rec1 = NULL;
    if (!t || t->sealed || t->oom) return 0;
    /* v1 value: kind/aux/pay_kind + bits + slen + string bytes.
     * v2 value: the same plus a 1-byte register index in diff records. */
    if (!size_add(15, max_string, &per_v1)
            || !size_add(16, max_string, &per_v2)
            /* Worst-case v2 record: header + count + every reg changed. */
            || !size_mul_add(max_regs, per_v2, TRACE_HDR_MAX + 2, &max_record)
            || !size_add(max_record, TRACE_BATCH_BYTES, &batch_cap))
        return 0;
    if (t->dual
            && !size_mul_add(max_regs, per_v1, TRACE_V1_HDR, &rec1_cap))
        return 0;
    rec = trace_alloc(t, 32 + batch_cap);
    if (!rec) { t->oom = 1; return 0; }
    if (t->dual) {
        rec1 = trace_alloc(t, 32 + rec1_cap);
        if (!rec1) {
            trace_free_one(t, rec);
            t->oom = 1;
            return 0;
        }
    }
    t->rec = rec; t->cap = batch_cap; t->cur = 0;
    t->max_string = max_string; t->max_regs = max_regs;
    t->rec1 = rec1; t->rec1_cap = rec1_cap;
    t->sealed = 1;
    return 1;
}

void axi_trace_free(axi_trace *t) {
    if (!t) return;
    trace_free_one(t, t->rec);
    trace_free_one(t, t->rec1);
    t->rec = NULL; t->rec1 = NULL;
    t->cap = 0; t->cur = 0; t->sealed = 0; t->dual = 0;
    t->batch_steps = 0;
    t->max_string = 0; t->max_regs = 0; t->rec1_cap = 0;
}

/* Grow the batch buffer (unsealed/lazy use only). Sealed scratch never
 * grows during dispatch. /AXI-INV-155/ */
static int batch_grow(axi_trace *t, size_t need) {
    size_t ncap, total;
    uint8_t *n;
    if (t->sealed || t->oom) return 0;
    if (need > (size_t)-1 - t->cur) return 0;
    ncap = t->cap ? t->cap : 256;
    while (ncap < t->cur + need) {
        if (ncap > (size_t)-1 / 2) { ncap = t->cur + need; break; }
        ncap *= 2;
    }
    if (ncap > (size_t)-1 - 32) return 0;
    total = 32 + ncap;
    n = t->owner ? (uint8_t *)axi_mem_realloc(t->owner, t->rec, total)
                 : (uint8_t *)axi_realloc(t->rec, total);
    if (!n) return 0;
    t->rec = n; t->cap = ncap;
    return 1;
}

/* Direct big-endian writes into the pre-sized buffer. The caller has
 * already reserved room for the whole record, so these do not check. */
static uint8_t *put_be32(uint8_t *w, uint32_t v) {
    w[0] = (uint8_t)(v >> 24); w[1] = (uint8_t)(v >> 16);
    w[2] = (uint8_t)(v >> 8); w[3] = (uint8_t)v;
    return w + 4;
}

static uint8_t *put_be64(uint8_t *w, uint64_t v) {
    for (int i = 0; i < 8; i++) w[i] = (uint8_t)(v >> (56 - 8 * i));
    return w + 8;
}

static uint8_t *put_varint(uint8_t *w, uint64_t v) {
    while (v >= 0x80) { *w++ = (uint8_t)(v & 0x7F) | 0x80; v >>= 7; }
    *w++ = (uint8_t)v;
    return w;
}

/* One projected value, v2 encoding: kind/aux/pay_kind, bits, length,
 * bytes (zero bytes when the pointer is null — canonical, never an
 * address, never a length without bytes). */
static uint8_t *put_val(uint8_t *w, const axi_trace_reg *r) {
    *w++ = r->kind; *w++ = r->aux; *w++ = r->pay_kind;
    w = put_be64(w, r->bits);
    w = put_be32(w, r->slen);
    if (r->slen == 0) return w;
    if (r->s) { memcpy(w, r->s, r->slen); return w + r->slen; }
    memset(w, 0, r->slen);
    return w + r->slen;
}

/* The legacy v1 chain, byte-identical to the pre-Wave-3 encoding: one
 * link per step over the full window (header + every register, strings
 * by length + bytes, no bytes at all when the pointer is null). Used
 * only when dual mode is on, i.e. in replay of a pre-v2 episode. */
static void link_v1_step(axi_trace *t, uint32_t cell, uint32_t pc,
                         uint8_t op, uint64_t fuel, uint32_t nregs,
                         const axi_trace_reg *regs) {
    size_t need = TRACE_V1_HDR, len;
    uint8_t *w, *end, *n;
    for (uint32_t i = 0; i < nregs; i++) {
        size_t add = (size_t)15 + (size_t)regs[i].slen;
        if (add > (size_t)-1 - need) { t->oom = 1; return; }
        need += add;
    }
    if (need > t->rec1_cap) {
        if (t->sealed) { t->oom = 1; return; }
        n = t->owner
            ? (uint8_t *)axi_mem_realloc(t->owner, t->rec1, 32 + need)
            : (uint8_t *)axi_realloc(t->rec1, 32 + need);
        if (!n) { t->oom = 1; return; }
        t->rec1 = n;
        t->rec1_cap = need;
    }
    w = t->rec1 + 32;
    end = t->rec1 + 32 + t->rec1_cap;
    w = put_be32(w, cell);
    w = put_be32(w, pc);
    *w++ = op;
    w = put_be64(w, fuel);
    w = put_be32(w, nregs);
    for (uint32_t i = 0; i < nregs; i++) {
        const axi_trace_reg *r = &regs[i];
        *w++ = r->kind; *w++ = r->aux; *w++ = r->pay_kind;
        w = put_be64(w, r->bits);
        w = put_be32(w, r->slen);
        if (r->s && r->slen) { memcpy(w, r->s, r->slen); w += r->slen; }
    }
    if (w > end) { t->oom = 1; return; }
    len = (size_t)(w - (t->rec1 + 32));
    memcpy(t->rec1, t->h1, 32);
    axi_sha256(t->rec1, 32 + len, t->h1);
}

void axi_trace_step(axi_trace *t, uint32_t cell, uint32_t pc,
                    uint8_t op, uint64_t fuel, uint32_t nregs, int full,
                    uint32_t nvals, const uint8_t *idx,
                    const axi_trace_reg *vals,
                    const axi_trace_reg *window) {
    size_t max_slen = 0, need;
    uint32_t count;
    uint8_t *w, *end;
    uint8_t flags = 0;
    if (!t) return;
    /* A trace that already failed stays failed: steps still count, as
     * before, but no further byte is written. */
    if (t->oom) { t->steps++; return; }
    /* The diff count is a u16; the VM caps windows far below this, but
     * the trace must not truncate a wider one silently. */
    if (nregs > 0xFFFFu) { t->oom = 1; t->steps++; return; }
    if (full) nvals = nregs;
    if (nvals > 0 && !vals) { t->oom = 1; t->steps++; return; }
    if (t->dual && !window) { t->oom = 1; t->steps++; return; }
    for (uint32_t i = 0; i < nvals; i++)
        if (vals[i].slen > max_slen) max_slen = vals[i].slen;
    /* Sealed scratch covers exactly what prepare was told. A wider window
     * or a longer string fails closed, as an overgrown record did. */
    if (t->sealed
            && (nregs > t->max_regs || max_slen > t->max_string)) {
        t->oom = 1;
        t->steps++;
        return;
    }
    /* Worst case for this step: header + count + every listed value
     * (index byte + full value, or just the value when full). One room
     * check per step; the writes below do not re-check. */
    need = TRACE_HDR_MAX + 2;
    for (uint32_t i = 0; i < nvals; i++) {
        size_t add = (size_t)1 + 15 + (size_t)vals[i].slen;
        if (add > (size_t)-1 - need) { t->oom = 1; t->steps++; return; }
        need += add;
    }
    if (need > (size_t)-1 - t->cur || t->cur + need > t->cap) {
        if (t->sealed) {
            if (need > t->cap) { t->oom = 1; t->steps++; return; }
            link_batch(t);
        } else if (!batch_grow(t, need)) {
            t->oom = 1;
            t->steps++;
            return;
        }
    }
    /* have_prev is steps > 0: steps counts every step, including one
     * that failed, and a failed trace writes nothing further. */
    if (t->steps == 0 || cell != t->prev_cell) flags |= TRACE_F_CELL;
    if (t->steps == 0 || nregs != t->prev_nregs) flags |= TRACE_F_NREGS;
    if (full) flags |= TRACE_F_FULL;
    w = t->rec + 32 + t->cur;
    end = t->rec + 32 + t->cap;
    *w++ = flags;
    w = put_be32(w, pc);
    *w++ = op;
    /* Fuel only moves forward, so the delta from the previous step is a
     * small varint; the first step deltas from zero. */
    w = put_varint(w, fuel - t->prev_fuel);
    if (flags & TRACE_F_CELL) w = put_be32(w, cell);
    if (flags & TRACE_F_NREGS) w = put_be32(w, nregs);
    if (full) {
        for (uint32_t i = 0; i < nregs; i++) w = put_val(w, &vals[i]);
    } else {
        count = nvals;
        *w++ = (uint8_t)(count >> 8);
        *w++ = (uint8_t)count;
        for (uint32_t i = 0; i < nvals; i++) {
            *w++ = idx[i];
            w = put_val(w, &vals[i]);
        }
    }
    /* One final bounds check per step: the reservation above must have
     * covered the record. If it did not, fail closed rather than hash a
     * truncated record. */
    if (w > end) {
        t->oom = 1;
        t->cur = 0;
        t->batch_steps = 0;
        t->steps++;
        return;
    }
    t->cur = (size_t)(w - (t->rec + 32));
    t->batch_steps++;
    t->steps++;
    t->prev_cell = cell;
    t->prev_nregs = nregs;
    t->prev_fuel = fuel;
    if (t->batch_steps >= TRACE_BATCH_STEPS) link_batch(t);
    if (t->dual) link_v1_step(t, cell, pc, op, fuel, nregs, window);
}

void axi_trace_verdict(axi_trace *t, const char *code) {
    size_t len;
    uint8_t *w;
    if (!t || t->oom) return;
    link_batch(t);
    /* The verdict record keeps its v1 bytes and links on its own, in
     * both chains: a deterministic failure is still a determinism claim. */
    len = strlen(code);
    if (4 + len > t->cap) {
        if (t->sealed || !batch_grow(t, 4 + len)) { t->oom = 1; return; }
    }
    w = t->rec + 32;
    w = put_be32(w, 0xFFFFFFFFu);
    if (len) { memcpy(w, code, len); w += len; }
    memcpy(t->rec, t->h, 32);
    axi_sha256(t->rec, 32 + 4 + len, t->h);
    if (t->dual) {
        size_t need = 4 + len;
        uint8_t *n;
        if (need > t->rec1_cap) {
            if (t->sealed) { t->oom = 1; return; }
            n = t->owner
                ? (uint8_t *)axi_mem_realloc(t->owner, t->rec1, 32 + need)
                : (uint8_t *)axi_realloc(t->rec1, 32 + need);
            if (!n) { t->oom = 1; return; }
            t->rec1 = n;
            t->rec1_cap = need;
        }
        w = t->rec1 + 32;
        w = put_be32(w, 0xFFFFFFFFu);
        if (len) { memcpy(w, code, len); w += len; }
        memcpy(t->rec1, t->h1, 32);
        axi_sha256(t->rec1, 32 + 4 + len, t->h1);
    }
}

void axi_trace_hex(axi_trace *t, char out[65]) {
    /* A trace that could not be built must not be presentable as a witness:
     * an all-zero hash is refused by the caller instead of passing for one. */
    if (!t) { memset(out, '0', 64); out[64] = 0; return; }
    axi_trace_flush(t);
    if (t->oom) { memset(out, '0', 64); out[64] = 0; return; }
    axi_hash_hex(t->h, out);
}

void axi_trace_hex_legacy(const axi_trace *t, char out[65]) {
    if (!t || !t->dual || t->oom) {
        memset(out, '0', 64);
        out[64] = 0;
        return;
    }
    axi_hash_hex(t->h1, out);
}
