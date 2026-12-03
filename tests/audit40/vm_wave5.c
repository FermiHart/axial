/* Audit40 Wave 5: computed-goto dispatch, batched fuel, register
 * pre-validation.
 *
 * The dispatch rewrite must be behaviour-identical: fuel is charged per
 * instruction with the exact W18/INV-033 rule (the trapping instruction
 * is neither run nor charged), the stop point and the fuel remaining
 * are identical at every boundary, and invalid modules are refused
 * before execution with zero fuel spent. These checks run the cells in
 * memory through the public embed door, so they pin the contract, not
 * the implementation.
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

/* The runtime_bench loop cell: ADD/LT/JF/JMP per iteration, RET at the
 * end. Four fuel per iteration, 4*N in total. */
static void check_loop_exact(void)
{
    axb_cell cell;
    axb_mod module;
    axi_vval args[3], out;
    uint64_t used = 0;
    int ok = 0;
    uint32_t code[] = {op(OP_ADD, 0, 0, 1), op(OP_LT, 3, 0, 2),
                       op(OP_JF, 3, 0, 2), op(OP_JMP, 0, 255, 253),
                       op(OP_RET, 0, 0, 0)};
    memset(&cell, 0, sizeof cell);
    memset(&module, 0, sizeof module);
    memset(args, 0, sizeof args);
    cell.name = "count";
    cell.nregs = 4;
    cell.code = code;
    cell.nc = 5;
    module.cells = &cell;
    module.n = 1;
    args[0].kind = args[1].kind = args[2].kind = VB_U64;
    args[1].bits = 1;
    args[2].bits = 1000;
    /* Exact budget: succeeds, spends exactly 4*N. */
    run_cell(&module, 0, args, 3, 4000, &ok, &out, &used);
    assert(ok && out.kind == VB_U64 && out.bits == 1000 && used == 4000);
    /* One short: the final RET is the trapping op, uncharged. */
    run_cell(&module, 0, args, 3, 3999, &ok, &out, &used);
    assert(!ok && used == 3999);
    /* Traps at JF, then LT, then ADD of the last iteration. */
    run_cell(&module, 0, args, 3, 3998, &ok, &out, &used);
    assert(!ok && used == 3998);
    run_cell(&module, 0, args, 3, 3997, &ok, &out, &used);
    assert(!ok && used == 3997);
    run_cell(&module, 0, args, 3, 3996, &ok, &out, &used);
    assert(!ok && used == 3996);
    /* Deep in the fast batches (remaining starts far above the batch
     * ceiling): the stop point is still exact. */
    args[2].bits = 100000;
    run_cell(&module, 0, args, 3, 400000, &ok, &out, &used);
    assert(ok && out.kind == VB_U64 && out.bits == 100000 && used == 400000);
    run_cell(&module, 0, args, 3, 200000, &ok, &out, &used);
    assert(!ok && used == 200000);
    run_cell(&module, 0, args, 3, 200001, &ok, &out, &used);
    assert(!ok && used == 200001);
}

/* Loop with a 2-fuel MUL in the body: 6 fuel per iteration, so batch
 * boundaries never align with iteration boundaries. */
static void check_loop_mixed_cost(void)
{
    axb_cell cell;
    axb_mod module;
    axi_vval args[4], out;
    uint64_t used = 0;
    int ok = 0;
    uint32_t code[] = {op(OP_ADD, 0, 0, 1), op(OP_MUL, 3, 3, 1),
                       op(OP_LT, 4, 0, 2), op(OP_JF, 4, 0, 2),
                       op(OP_JMP, 0, 255, 252), op(OP_RET, 0, 0, 0)};
    memset(&cell, 0, sizeof cell);
    memset(&module, 0, sizeof module);
    memset(args, 0, sizeof args);
    cell.name = "count6";
    cell.nregs = 5;
    cell.code = code;
    cell.nc = 6;
    module.cells = &cell;
    module.n = 1;
    args[0].kind = args[1].kind = args[2].kind = args[3].kind = VB_U64;
    args[1].bits = 1;
    args[2].bits = 1000;
    args[3].bits = 1;
    run_cell(&module, 0, args, 4, 6000, &ok, &out, &used);
    assert(ok && out.kind == VB_U64 && out.bits == 1000 && used == 6000);
    /* Last iteration: ADD 5995, MUL 5997, LT 5998, JF 5999, RET traps. */
    run_cell(&module, 0, args, 4, 5999, &ok, &out, &used);
    assert(!ok && used == 5999);
    run_cell(&module, 0, args, 4, 5998, &ok, &out, &used);
    assert(!ok && used == 5998);
    /* MUL costs 2 and remaining is 1: the MUL itself traps, uncharged. */
    run_cell(&module, 0, args, 4, 5996, &ok, &out, &used);
    assert(!ok && used == 5995);
}

/* Straight line with costs 1,1,1,2,4,1,1,4,1,1,1,1,1 = 20 in total. */
static void check_straight_line(void)
{
    axb_cell cell;
    axb_mod module;
    axb_konst k[3];
    axi_vval out;
    uint64_t used = 0;
    int ok = 0;
    uint32_t code[] = {op(OP_LDK, 0, 0, 0), op(OP_LDK, 1, 0, 1),
                       op(OP_LDK, 2, 0, 2), op(OP_MUL, 3, 0, 1),
                       op(OP_DIV, 3, 3, 1), op(OP_ADD, 3, 3, 2),
                       op(OP_SUB, 3, 3, 1), op(OP_MOD, 3, 3, 2),
                       op(OP_EQ, 3, 3, 3), op(OP_LT, 3, 0, 2),
                       op(OP_LE, 3, 0, 1), op(OP_NOT, 3, 3, 0),
                       op(OP_RET, 3, 0, 0)};
    memset(&cell, 0, sizeof cell);
    memset(&module, 0, sizeof module);
    memset(k, 0, sizeof k);
    k[0].tag = AXB_KU64; k[0].u = 6;
    k[1].tag = AXB_KU64; k[1].u = 2;
    k[2].tag = AXB_KU64; k[2].u = 3;
    cell.name = "mixed";
    cell.nregs = 4;
    cell.code = code;
    cell.nc = 13;
    cell.k = k;
    cell.nk = 3;
    module.cells = &cell;
    module.n = 1;
    run_cell(&module, 0, NULL, 0, 20, &ok, &out, &used);
    assert(ok && out.kind == VB_BOOL && out.bits == 1 && used == 20);
    run_cell(&module, 0, NULL, 0, 19, &ok, &out, &used);
    assert(!ok && used == 19);
    /* MOD (cost 4) traps with 11 spent; DIV (cost 4) with 5 spent. */
    run_cell(&module, 0, NULL, 0, 14, &ok, &out, &used);
    assert(!ok && used == 11);
    run_cell(&module, 0, NULL, 0, 5, &ok, &out, &used);
    assert(!ok && used == 5);
    run_cell(&module, 0, NULL, 0, 3, &ok, &out, &used);
    assert(!ok && used == 3);
}

/* Invalid modules: admission (axb_mod_verify, run before every public
 * entry) refuses the whole module before any instruction executes, so
 * no fuel is spent — including for a bad register the control flow
 * would never reach, and for an unknown opcode or a const index out
 * of range. The loop's own register check (kept when the per-frame
 * pre-validation fails) is therefore defense-in-depth for a module
 * that ever reached the loop unverified; it is not reachable through
 * the public door, and this pins the observable contract instead:
 * refusal costs exactly zero fuel. */
static void check_register_traps(void)
{
    axb_cell cell;
    axb_mod module;
    axi_vval args[2], out;
    uint64_t used = 0;
    int ok = 0;
    uint32_t bad_first[] = {op(OP_ADD, 9, 0, 1), op(OP_RET, 0, 0, 0)};
    uint32_t bad_second[] = {op(OP_ADD, 0, 0, 1), op(OP_ADD, 9, 0, 1),
                             op(OP_RET, 0, 0, 0)};
    uint32_t bad_skipped[] = {op(OP_JMP, 0, 0, 2), op(OP_ADD, 9, 0, 1),
                              op(OP_RET, 0, 0, 0)};
    uint32_t bad_opcode[] = {op(250, 0, 0, 0), op(OP_RET, 0, 0, 0)};
    uint32_t bad_const[] = {op(OP_LDK, 0, 0, 5), op(OP_RET, 0, 0, 0)};
    axb_konst k[1];
    memset(&cell, 0, sizeof cell);
    memset(&module, 0, sizeof module);
    memset(args, 0, sizeof args);
    memset(k, 0, sizeof k);
    k[0].tag = AXB_KU64;
    k[0].u = 7;
    cell.name = "regs";
    cell.nregs = 4;
    cell.k = k;
    cell.nk = 1;
    module.cells = &cell;
    module.n = 1;
    args[0].kind = args[1].kind = VB_U64;
    args[1].bits = 1;
    cell.code = bad_first;
    cell.nc = 2;
    run_cell(&module, 0, args, 2, 100, &ok, &out, &used);
    assert(!ok && used == 0);
    cell.code = bad_second;
    cell.nc = 3;
    run_cell(&module, 0, args, 2, 100, &ok, &out, &used);
    assert(!ok && used == 0);
    /* Jumped over: admission is eager (it checks every instruction),
     * so this is refused too — with zero fuel spent. */
    cell.code = bad_skipped;
    cell.nc = 3;
    run_cell(&module, 0, args, 2, 100, &ok, &out, &used);
    assert(!ok && used == 0);
    cell.code = bad_opcode;
    cell.nc = 2;
    run_cell(&module, 0, args, 2, 100, &ok, &out, &used);
    assert(!ok && used == 0);
    cell.code = bad_const;
    cell.nc = 2;
    run_cell(&module, 0, args, 2, 100, &ok, &out, &used);
    assert(!ok && used == 0);
}

/* Calls: the callee's fuel is charged exactly, and exhaustion inside
 * the callee stops at the same spent fuel. CALL costs 4, the callee
 * costs LDK 1 + RET 1, the caller RET 1: 7 in total. */
static void check_call_fuel(void)
{
    axb_cell cells[2];
    axb_mod module;
    axb_konst k[1];
    axi_vval out;
    uint64_t used = 0;
    int ok = 0;
    uint32_t main_code[] = {op(OP_CALL, 0, 1, 0), op(OP_RET, 0, 0, 0)};
    uint32_t help_code[] = {op(OP_LDK, 0, 0, 0), op(OP_RET, 0, 0, 0)};
    memset(cells, 0, sizeof cells);
    memset(&module, 0, sizeof module);
    memset(k, 0, sizeof k);
    k[0].tag = AXB_KU64;
    k[0].u = 7;
    cells[0].name = "main";
    cells[0].nregs = 4;
    cells[0].code = main_code;
    cells[0].nc = 2;
    cells[1].name = "help";
    cells[1].nregs = 4;
    cells[1].code = help_code;
    cells[1].nc = 2;
    cells[1].k = k;
    cells[1].nk = 1;
    module.cells = cells;
    module.n = 2;
    run_cell(&module, 0, NULL, 0, 7, &ok, &out, &used);
    assert(ok && out.kind == VB_U64 && out.bits == 7 && used == 7);
    /* 6 spends CALL 4 + LDK 1 + callee RET 1, then the caller RET traps. */
    run_cell(&module, 0, NULL, 0, 6, &ok, &out, &used);
    assert(!ok && used == 6);
    /* 5 spends CALL 4 + LDK 1, then the callee RET traps. */
    run_cell(&module, 0, NULL, 0, 5, &ok, &out, &used);
    assert(!ok && used == 5);
}

int main(void)
{
    check_loop_exact();
    check_loop_mixed_cost();
    check_straight_line();
    check_register_traps();
    check_call_fuel();
    puts("vm_wave5: PASS");
    return 0;
}
