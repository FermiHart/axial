/* Audit40 trace regressions (Wave 3: batched diff records). SPDX-License-Identifier: LicenseRef-SPL-1.0
 *
 * The scripted sequence below is the same one /tmp/v1ref.c feeds the
 * pre-Wave-3 code: the legacy tip is pinned to the hash that code
 * produced, so dual mode is proven byte-identical to v1 rather than
 * merely self-consistent. The v2 tip is checked by property (same
 * sequence twice seals the same tip; any change to a value, or to the
 * order of two steps, seals a different one), never by a hardcoded
 * value of its own.
 */
#include "axi_trace.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks, failures;

#define CHECK(condition) do { \
    checks++; \
    if (!(condition)) { \
        fprintf(stderr, "trace:%d: %s\n", __LINE__, #condition); \
        failures++; \
    } \
} while (0)

#define K_UNIT 0u
#define K_U64 1u
#define K_STR 5u

/* The v1 tip of the scripted sequence, produced by the pre-Wave-3
 * implementation (one link per step over the full window), recomputed
 * from the pristine ee5d9c0 sources. */
#define V1_WANT "28cf85ea7c396ad89044c2007131cb124c0be80288d49d9ba371c6bb9913d95c"

static axi_trace_reg reg_u64(uint64_t bits) {
    axi_trace_reg r;
    r.kind = K_U64; r.aux = 0; r.pay_kind = 0;
    r.bits = bits; r.s = NULL; r.slen = 0;
    return r;
}

static axi_trace_reg reg_unit(void) {
    axi_trace_reg r;
    r.kind = K_UNIT; r.aux = 0; r.pay_kind = 0;
    r.bits = 0; r.s = NULL; r.slen = 0;
    return r;
}

static axi_trace_reg reg_str(const char *s, uint32_t slen) {
    axi_trace_reg r;
    r.kind = K_STR; r.aux = 0; r.pay_kind = 0;
    r.bits = 0; r.s = s; r.slen = slen;
    return r;
}

/* Feed the scripted sequence. When dual is set the caller must also pass
 * the full window at every step (that is what the legacy chain hashes);
 * the driver tracks it in `window`. `flip` changes one value (s1 r0 1->2)
 * and `swap` feeds s2 before s1, for the sensitivity checks. */
static void run_sequence(axi_trace *t, int flip, int swap) {
    axi_trace_reg window[4], one[1];
    uint8_t idx0[1] = { 0 }, idx3[1] = { 3 };
    uint32_t i;
    window[0] = reg_u64(0); window[1] = reg_u64(1);
    window[2] = reg_u64(100); window[3] = reg_unit();
    axi_trace_step(t, 0, 0, 1, 1, 4, 1, 4, NULL, window, window);
    window[0] = reg_u64(flip ? 2 : 1);
    one[0] = window[0];
    if (!swap) {
        axi_trace_step(t, 0, 1, 2, 2, 4, 0, 1, idx0, one, window);
        window[3] = reg_str("ab", 2);
        one[0] = window[3];
        axi_trace_step(t, 0, 2, 3, 3, 4, 0, 1, idx3, one, window);
    } else {
        window[3] = reg_str("ab", 2);
        one[0] = window[3];
        axi_trace_step(t, 0, 2, 3, 3, 4, 0, 1, idx3, one, window);
        window[0] = reg_u64(flip ? 2 : 1);
        one[0] = window[0];
        axi_trace_step(t, 0, 1, 2, 2, 4, 0, 1, idx0, one, window);
    }
    axi_trace_step(t, 0, 3, 4, 4, 4, 0, 0, NULL, NULL, window);
    window[0] = reg_u64(7); window[1] = reg_str("xy", 2);
    axi_trace_step(t, 0, 0, 5, 5, 2, 1, 2, NULL, window, window);
    for (i = 0; i < 2500; i++) {
        window[0] = reg_u64(i);
        one[0] = window[0];
        axi_trace_step(t, 0, (5 + i) % 7, 6, 6 + i, 2, 0, 1, idx0, one,
                       window);
    }
}

static void determinism_and_sensitivity(void) {
    axi_trace a, b, c;
    uint8_t mod[32];
    char ha[65], hb[65], hc[65];
    memset(mod, 0, sizeof mod);
    axi_trace_init(&a, mod);
    CHECK(axi_trace_prepare(&a, 4, 2));
    run_sequence(&a, 0, 0);
    axi_trace_verdict(&a, "ok");
    CHECK(!a.oom);
    CHECK(a.steps == 2505);
    axi_trace_hex(&a, ha);
    CHECK(strcmp(ha, "0000000000000000000000000000000000000000000000000000000000000000") != 0);
    axi_trace_init(&b, mod);
    CHECK(axi_trace_prepare(&b, 4, 2));
    run_sequence(&b, 0, 0);
    axi_trace_verdict(&b, "ok");
    axi_trace_hex(&b, hb);
    CHECK(strcmp(ha, hb) == 0);
    /* One changed value seals a different tip. */
    axi_trace_init(&c, mod);
    CHECK(axi_trace_prepare(&c, 4, 2));
    run_sequence(&c, 1, 0);
    axi_trace_verdict(&c, "ok");
    axi_trace_hex(&c, hc);
    CHECK(strcmp(ha, hc) != 0);
    /* Two swapped steps seal a different tip: order lives in the chain. */
    axi_trace_free(&c);
    axi_trace_init(&c, mod);
    CHECK(axi_trace_prepare(&c, 4, 2));
    run_sequence(&c, 0, 1);
    axi_trace_verdict(&c, "ok");
    axi_trace_hex(&c, hc);
    CHECK(strcmp(ha, hc) != 0);
    /* The verdict is a link too: no verdict seals a different tip. */
    axi_trace_free(&c);
    axi_trace_init(&c, mod);
    CHECK(axi_trace_prepare(&c, 4, 2));
    run_sequence(&c, 0, 0);
    axi_trace_hex(&c, hc);
    CHECK(strcmp(ha, hc) != 0);
    axi_trace_free(&a);
    axi_trace_free(&b);
    axi_trace_free(&c);
}

static void legacy_dual_matches_v1(void) {
    axi_trace t;
    uint8_t mod[32];
    char leg[65], v2[65];
    memset(mod, 0, sizeof mod);
    axi_trace_init(&t, mod);
    axi_trace_set_dual(&t);
    CHECK(axi_trace_prepare(&t, 4, 2));
    run_sequence(&t, 0, 0);
    axi_trace_verdict(&t, "ok");
    CHECK(!t.oom);
    CHECK(t.steps == 2505);
    axi_trace_hex(&t, v2);
    axi_trace_hex_legacy(&t, leg);
    CHECK(strcmp(leg, V1_WANT) == 0);
    /* The v2 tip of the same run matches the non-dual run exactly. */
    {
        axi_trace u;
        char hv2[65];
        axi_trace_init(&u, mod);
        CHECK(axi_trace_prepare(&u, 4, 2));
        run_sequence(&u, 0, 0);
        axi_trace_verdict(&u, "ok");
        axi_trace_hex(&u, hv2);
        CHECK(strcmp(v2, hv2) == 0);
        axi_trace_free(&u);
    }
    /* Legacy hex is refused (all zeros) when dual mode is off. */
    {
        axi_trace u;
        char hleg[65];
        axi_trace_init(&u, mod);
        axi_trace_hex_legacy(&u, hleg);
        CHECK(strcmp(hleg, "0000000000000000000000000000000000000000000000000000000000000000") == 0);
        axi_trace_free(&u);
    }
    axi_trace_free(&t);
}

static void fail_closed_bounds(void) {
    axi_trace t;
    uint8_t mod[32];
    axi_trace_reg w[4], one[1];
    char hex[65];
    memset(mod, 0, sizeof mod);
    /* A wider window than prepared fails closed. */
    axi_trace_init(&t, mod);
    CHECK(axi_trace_prepare(&t, 2, 8));
    w[0] = reg_u64(0); w[1] = reg_u64(1);
    w[2] = reg_u64(2); w[3] = reg_u64(3);
    axi_trace_step(&t, 0, 0, 1, 1, 4, 1, 4, NULL, w, NULL);
    CHECK(t.oom);
    axi_trace_hex(&t, hex);
    CHECK(strcmp(hex, "0000000000000000000000000000000000000000000000000000000000000000") == 0);
    axi_trace_free(&t);
    /* A longer string than prepared fails closed. */
    axi_trace_init(&t, mod);
    CHECK(axi_trace_prepare(&t, 4, 1));
    one[0] = reg_str("ab", 2);
    axi_trace_step(&t, 0, 0, 1, 1, 1, 1, 1, NULL, one, NULL);
    CHECK(t.oom);
    axi_trace_free(&t);
}

static void lazy_unprepared(void) {
    axi_trace a, b;
    uint8_t mod[32];
    char ha[65], hb[65];
    memset(mod, 0, sizeof mod);
    axi_trace_init(&a, mod);
    run_sequence(&a, 0, 0);
    axi_trace_verdict(&a, "ok");
    CHECK(!a.oom);
    CHECK(a.steps == 2505);
    axi_trace_hex(&a, ha);
    axi_trace_init(&b, mod);
    run_sequence(&b, 0, 0);
    axi_trace_verdict(&b, "ok");
    axi_trace_hex(&b, hb);
    CHECK(strcmp(ha, hb) == 0);
    axi_trace_free(&a);
    axi_trace_free(&b);
}

int main(void) {
    determinism_and_sensitivity();
    legacy_dual_matches_v1();
    fail_closed_bounds();
    lazy_unprepared();
    printf("audit40 trace: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
