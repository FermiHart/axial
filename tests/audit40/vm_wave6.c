/* Audit40 Wave 6: slim vval hot path — targeted initialisation.
 *
 * The dispatch loop no longer memsets/copies the whole 88-byte vval on
 * every constructed value: arith/vcmp_lt/EQ/UTAG publish scalars with
 * vval_set_scalar, and LDK/UMAKE/UPAY/UCHK/EFF publish straight into
 * the destination register with vval_zero_hot. The proof bytes
 * (cap_proof[32]) are meaningful only for VK_CAP, and every VK_CAP is
 * still built by public_to_vm with its explicit proof memcpy; all
 * other constructors leave the proof untouched, so a register that
 * previously held a str or a CAP keeps stale proof bytes that no
 * kind-gated reader may ever observe.
 *
 * These checks pin the observable side of that invariant through the
 * public embed door: a register overwritten by ADD/LT/EQ/LDK/UTAG/
 * UMAKE/UPAY/UCHK must publish with s/atom NULL, lengths zero and a
 * zero cap_proof, while a MOV'd CAP still round-trips its proof
 * bit-exact, EQ on CAPs still compares proofs, and aliased
 * UMAKE/UPAY/UCHK (destination == input register) still publish the
 * right value.
 */
#include "axi_vm.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint32_t op(uint8_t opcode, uint8_t a, uint8_t b, uint8_t c)
{
    return (uint32_t)opcode | (uint32_t)a << 8 | (uint32_t)b << 16
        | (uint32_t)c << 24;
}

static void run_cell(const axb_mod *m, uint32_t ci, const axi_vval *args,
                     uint8_t argc, uint64_t fuel, int *ok,
                     axi_vval *out, uint64_t *used)
{
    axi_diags diags;
    memset(&diags, 0, sizeof diags);
    memset(out, 0, sizeof *out);
    *used = 0;
    *ok = axi_vm_run_cell_diag(m, ci, args, argc, out, fuel, used,
                               NULL, NULL, &diags);
}

static uint64_t f64bits(double d)
{
    uint64_t u;
    memcpy(&u, &d, 8);
    return u;
}

/* A published non-CAP value must carry no stale bytes from whatever
 * the register held before: no string/atom pointers, no lengths, no
 * slot/generation, and an all-zero proof. */
static void check_clean(const axi_vval *out)
{
    assert(out->s == NULL && out->slen == 0);
    assert(out->atom == NULL && out->atom_len == 0);
    assert(out->cap_slot == 0 && out->cap_generation == 0);
    for (int i = 0; i < 32; i++) assert(out->cap_proof[i] == 0);
}

static void make_cap(axi_vval *v, uint8_t proof_byte)
{
    memset(v, 0, sizeof *v);
    v->kind = VB_CAP;
    v->cap_slot = 3;
    v->cap_generation = 99;
    memset(v->cap_proof, proof_byte, sizeof v->cap_proof);
    memcpy(v->cap_atom, "io.Read", 8); /* includes the NUL */
    v->atom_len = 7;
}

int main(void)
{
    /* Per-cell code. k0 str, k1 u64 5, k2 u64 7, k3 u64 0 (union tag),
     * k4/k5 f64 1.5/2.5. */
    uint32_t c_stale_add[] = {op(OP_LDK, 2, 0, 0), op(OP_LDK, 0, 0, 1),
                              op(OP_LDK, 1, 0, 2), op(OP_ADD, 2, 0, 1),
                              op(OP_RET, 2, 0, 0)};
    uint32_t c_stale_lt[] = {op(OP_LDK, 2, 0, 0), op(OP_LDK, 0, 0, 1),
                             op(OP_LDK, 1, 0, 2), op(OP_LT, 2, 0, 1),
                             op(OP_RET, 2, 0, 0)};
    uint32_t c_stale_eq[] = {op(OP_LDK, 2, 0, 0), op(OP_LDK, 3, 0, 0),
                             op(OP_EQ, 2, 2, 3), op(OP_RET, 2, 0, 0)};
    uint32_t c_stale_cap_ldk[] = {op(OP_LDK, 0, 0, 1), op(OP_RET, 0, 0, 0)};
    uint32_t c_cap_mov[] = {op(OP_MOV, 1, 0, 0), op(OP_RET, 1, 0, 0)};
    uint32_t c_cap_eq[] = {op(OP_EQ, 2, 0, 1), op(OP_RET, 2, 0, 0)};
    uint32_t c_stale_cap_umake[] = {op(OP_LDK, 1, 0, 3), op(OP_LDK, 2, 0, 0),
                                    op(OP_UMAKE, 0, 1, 2),
                                    op(OP_RET, 0, 0, 0)};
    uint32_t c_stale_utag[] = {op(OP_LDK, 3, 0, 3), op(OP_LDK, 1, 0, 0),
                               op(OP_UMAKE, 0, 3, 1), op(OP_LDK, 2, 0, 0),
                               op(OP_UTAG, 2, 0, 0), op(OP_RET, 2, 0, 0)};
    uint32_t c_upay_over_cap[] = {op(OP_LDK, 1, 0, 3), op(OP_LDK, 2, 0, 0),
                                  op(OP_UMAKE, 3, 1, 2), op(OP_UPAY, 0, 3, 0),
                                  op(OP_RET, 0, 0, 0)};
    uint32_t c_upay_alias[] = {op(OP_LDK, 1, 0, 3), op(OP_LDK, 2, 0, 0),
                               op(OP_UMAKE, 3, 1, 2), op(OP_UPAY, 3, 3, 0),
                               op(OP_RET, 3, 0, 0)};
    uint32_t c_umake_alias[] = {op(OP_LDK, 1, 0, 3), op(OP_LDK, 2, 0, 0),
                                op(OP_UMAKE, 2, 1, 2), op(OP_RET, 2, 0, 0)};
    uint32_t c_f64_add[] = {op(OP_LDK, 0, 0, 4), op(OP_LDK, 1, 0, 5),
                            op(OP_ADD, 2, 0, 1), op(OP_RET, 2, 0, 0)};
    uint32_t c_uchk_alias[] = {op(OP_LDK, 1, 0, 3), op(OP_LDK, 2, 0, 0),
                               op(OP_UMAKE, 3, 1, 2), op(OP_UCHK, 3, 3, 0),
                               op(OP_RET, 3, 0, 0)};
    const char *names[13] = {
        "stale_str_add", "stale_str_lt", "stale_str_eq",
        "stale_cap_ldk", "cap_mov", "cap_eq",
        "stale_cap_umake", "stale_str_utag", "upay_over_cap",
        "upay_alias", "umake_alias", "f64_add", "uchk_alias"};
    uint32_t *codes[13] = {
        c_stale_add, c_stale_lt, c_stale_eq, c_stale_cap_ldk, c_cap_mov,
        c_cap_eq, c_stale_cap_umake, c_stale_utag, c_upay_over_cap,
        c_upay_alias, c_umake_alias, c_f64_add, c_uchk_alias};
    uint32_t ncs[13] = {5, 5, 4, 2, 2, 2, 4, 6, 5, 5, 4, 4, 5};


    axb_cell cells[13];
    axb_mod module;
    axb_konst k[6];
    axi_vval args[2], out;
    uint64_t used = 0;
    int ok = 0;
    memset(cells, 0, sizeof cells);
    memset(&module, 0, sizeof module);
    memset(k, 0, sizeof k);
    k[0].tag = AXB_KSTR; k[0].s = (char *)"hello"; k[0].slen = 5;
    k[1].tag = AXB_KU64; k[1].u = 5;
    k[2].tag = AXB_KU64; k[2].u = 7;
    k[3].tag = AXB_KU64; k[3].u = 0;
    k[4].tag = AXB_KF64; k[4].u = f64bits(1.5);
    k[5].tag = AXB_KF64; k[5].u = f64bits(2.5);
    for (int i = 0; i < 13; i++) {
        cells[i].name = (char *)names[i];
        cells[i].nregs = 4;
        cells[i].code = codes[i];
        cells[i].nc = ncs[i];
        cells[i].k = k;
        cells[i].nk = 6;
    }
    module.cells = cells;
    module.n = 13;

    /* ADD overwriting a str register: u64 12, nothing stale. */
    run_cell(&module, 0, NULL, 0, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_U64 && out.bits == 12);
    check_clean(&out);

    /* LT overwriting a str register: bool true, nothing stale. */
    run_cell(&module, 1, NULL, 0, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_BOOL && out.bits == 1);
    check_clean(&out);

    /* EQ of two str registers, result overwriting a str register. */
    run_cell(&module, 2, NULL, 0, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_BOOL && out.bits == 1);
    check_clean(&out);

    /* LDK overwriting a CAP register: the stale proof must not leak. */
    make_cap(&args[0], 0xA5);
    run_cell(&module, 3, args, 1, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_U64 && out.bits == 5);
    check_clean(&out);

    /* MOV preserves a CAP bit-exact, proof included. */
    run_cell(&module, 4, args, 1, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_CAP && out.cap_slot == 3
           && out.cap_generation == 99 && out.atom == NULL
           && out.atom_len == 7 && strcmp(out.cap_atom, "io.Read") == 0);
    for (int i = 0; i < 32; i++) assert(out.cap_proof[i] == (uint8_t)0xA5);

    /* EQ on CAPs compares proofs: identical -> true, one byte off. */
    make_cap(&args[1], 0xA5);
    run_cell(&module, 5, args, 2, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_BOOL && out.bits == 1);
    check_clean(&out);
    make_cap(&args[1], 0xA6);
    run_cell(&module, 5, args, 2, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_BOOL && out.bits == 0);
    check_clean(&out);

    /* UMAKE overwriting a CAP register: union with a str payload. */
    make_cap(&args[0], 0xA5);
    run_cell(&module, 6, args, 1, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_UNION && out.tag == 0
           && out.payload_kind == VB_STR && out.s
           && memcmp(out.s, "hello", 5) == 0 && out.slen == 5);
    assert(out.atom == NULL && out.atom_len == 0
           && out.cap_slot == 0 && out.cap_generation == 0);
    for (int i = 0; i < 32; i++) assert(out.cap_proof[i] == 0);

    /* UTAG overwriting a str register: u64 0, nothing stale. */
    run_cell(&module, 7, NULL, 0, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_U64 && out.bits == 0);
    check_clean(&out);

    /* UPAY overwriting a CAP register: the str payload comes back. */
    run_cell(&module, 8, args, 1, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_STR && out.s
           && memcmp(out.s, "hello", 5) == 0 && out.slen == 5);
    assert(out.atom == NULL && out.atom_len == 0
           && out.cap_slot == 0 && out.cap_generation == 0);
    for (int i = 0; i < 32; i++) assert(out.cap_proof[i] == 0);

    /* UPAY aliased onto its own union register. */
    run_cell(&module, 9, NULL, 0, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_STR && out.s
           && memcmp(out.s, "hello", 5) == 0 && out.slen == 5);

    /* UMAKE aliased onto its own payload register. */
    run_cell(&module, 10, NULL, 0, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_UNION && out.tag == 0
           && out.payload_kind == VB_STR && out.s
           && memcmp(out.s, "hello", 5) == 0 && out.slen == 5);

    /* F64 ADD through the scalar path: 1.5 + 2.5 == 4.0, clean. */
    run_cell(&module, 11, NULL, 0, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_F64 && out.bits == f64bits(4.0));
    check_clean(&out);

    /* UCHK (tag 0) unwrapping into its own union register. */
    run_cell(&module, 12, NULL, 0, 100, &ok, &out, &used);
    assert(ok && out.kind == VB_STR && out.s
           && memcmp(out.s, "hello", 5) == 0 && out.slen == 5);

    puts("vm_wave6: PASS");
    return 0;
}
