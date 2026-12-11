/* Host embed smoke for the effectful/replay doors
 * (axi_vm_run_contract_cell_effectful{,_replay}_diag): a real fs.Read
 * through the POSIX platform, one ledger row, RECORD -> REPLAY with
 * the file changed underneath, and the named refusals. No QEMU, no
 * CLI: the model is assembled in-process like audit40/embed.c. */
#include "axi_contract.h"
#include "axi_vm.h"
#include "axi_effect.h"
#include "axi_replay.h"
#include "axi_mem_account.h"
#include "axi_resource_envelope.h"
#include "axi_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { \
    fprintf(stderr, "embed_effectful:%d: %s\n", __LINE__, #x); return 1; \
} } while (0)

static uint64_t fixed_now(void *opaque, int *ok)
{
    (void)opaque;
    if (ok) *ok = 1;
    return 0;
}

static const char *k_source =
    ".eff fs.Read\n"
    "cell rd nregs=3\n"
    "  contract 1\n"
    "    ret str\n"
    "    cap fs.Read\n"
    "    fuel 10000\n"
    "  endcontract\n"
    "  k0 str \"embed-effectful.tmp\"\n"
    "  ldk r0 k0\n"
    "  eff r0 @fs.Read r0\n"
    "  ret r0\n"
    "end\n"
    "cell hello nregs=1\n"
    "  contract 1\n"
    "    ret u64\n"
    "    fuel 100\n"
    "    pure\n"
    "  endcontract\n"
    "  k0 u64 42\n"
    "  ldk r0 k0\n"
    "  ret r0\n"
    "end\n";

struct run_setup {
    axi_mem_account account;
    axi_ledger ledger;
    axi_effect_journal journal;
    axi_resource_envelope resources;
    axi_vm_output_storage storage;
    axi_diags diags;
};

static int setup_init(struct run_setup *s, const axb_contract_mod *model)
{
    axi_resource_vector ceiling = { .calls = 100, .input_bytes = 1u << 20,
        .output_bytes = 1u << 20, .handles = 10, .children = 10 };
    memset(s, 0, sizeof *s);
    axi_mem_account_init(&s->account, 1u << 22);
    axi_ledger_init_accounted(&s->ledger, model->body.root, &s->account);
    axi_effect_journal_init_accounted(&s->journal, model->body.root,
                                      &s->account);
    axi_resource_envelope_init(&s->resources, &ceiling, 1000000000u,
                               fixed_now, NULL);
    /* POSIX host_open_regular refuses without an adopted fs root. */
    if (axi_platform_fs_root_open(&s->resources, ".") != 0) return 0;
    axi_diags_init(&s->diags);
    return 1;
}

static void setup_fini(struct run_setup *s)
{
    axi_platform_fs_root_close(&s->resources);
    (void)axi_resource_outputs_free(&s->resources, &s->account);
    axi_vm_output_storage_release(&s->storage);
    axi_effect_journal_free(&s->journal);
    axi_ledger_free(&s->ledger);
}

static int write_data(const char *text)
{
    FILE *f = fopen("embed-effectful.tmp", "wb");
    size_t len = strlen(text);
    if (!f) return 0;
    if (fwrite(text, 1, len, f) != len || fclose(f) != 0) return 0;
    return 1;
}

int main(void)
{
    static const char v1[] = "axial-host-embed\n";
    static const char v2[] = "changed-underneath\n";
    axb_contract_mod model;
    axi_replay replay;
    axi_grants grants;
    struct run_setup s;
    axi_vval out;
    uint64_t fuel_used = 0;
    uint32_t ci_rd = UINT32_MAX, ci_hello = UINT32_MAX, i;
    char recorded[64];
    size_t recorded_len = 0;
    int ok;

    memset(&model, 0, sizeof model);
    CHECK(axb_contract_v1_parse(k_source, strlen(k_source), &model) == 0);
    for (i = 0; i < model.body.n; i++) {
        if (strcmp(model.body.cells[i].name, "rd") == 0) ci_rd = i;
        if (strcmp(model.body.cells[i].name, "hello") == 0) ci_hello = i;
    }
    CHECK(ci_rd != UINT32_MAX && ci_hello != UINT32_MAX);
    CHECK(write_data(v1));

    /* RECORD then REPLAY in one account (the replay context is
     * account-bound): RECORD reads the real file; after the file is
     * changed underneath, REPLAY must serve the recorded bytes. */
    axi_grants_init(&grants);
    CHECK(axi_grants_add(&grants, "fs.Read") == 0);
    CHECK(setup_init(&s, &model));
    axi_replay_init_accounted(&replay, model.body.root, &s.account);
    axi_replay_set_mode(&replay, AXI_REPLAY_RECORD);
    memset(&out, 0, sizeof out);
    ok = axi_vm_run_contract_cell_effectful_replay_diag(
        &model, ci_rd, NULL, 0, &out, 10000, &fuel_used, &grants,
        &s.ledger, &s.journal, &s.account, &s.resources, &s.storage, &s.diags, &replay);
    CHECK(ok == 1);
    CHECK(out.kind == VB_STR && out.slen == strlen(v1));
    CHECK(out.s && memcmp(out.s, v1, out.slen) == 0);
    memcpy(recorded, out.s, out.slen);
    recorded_len = out.slen;
    CHECK(s.ledger.n == 1);
    CHECK(strcmp(s.ledger.row[0].cap, "fs.Read") == 0);
    CHECK(strcmp(s.ledger.row[0].cell, "rd") == 0);
    CHECK(replay.n == 1 && replay.records[0].result_len == strlen(v1));
    CHECK(write_data(v2));

    /* REPLAY pass: fresh ledger/resources/diags, same account+replay. */
    CHECK(axi_resource_outputs_free(&s.resources, &s.account));
    axi_vm_output_storage_release(&s.storage);
    axi_ledger_free(&s.ledger);
    {
        axi_resource_vector ceiling = { .calls = 100,
            .input_bytes = 1u << 20, .output_bytes = 1u << 20,
            .handles = 10, .children = 10 };
        axi_ledger_init_accounted(&s.ledger, model.body.root, &s.account);
        axi_platform_fs_root_close(&s.resources);
        axi_resource_envelope_init(&s.resources, &ceiling, 1000000000u,
                                   fixed_now, NULL);
        CHECK(axi_platform_fs_root_open(&s.resources, ".") == 0);
        memset(&s.storage, 0, sizeof s.storage);
        axi_diags_init(&s.diags);
    }
    axi_replay_set_mode(&replay, AXI_REPLAY_REPLAY);
    memset(&out, 0, sizeof out);
    ok = axi_vm_run_contract_cell_effectful_replay_diag(
        &model, ci_rd, NULL, 0, &out, 10000, &fuel_used, &grants,
        &s.ledger, &s.journal, &s.account, &s.resources, &s.storage, &s.diags, &replay);
    CHECK(ok == 1);
    CHECK(out.kind == VB_STR && out.slen == recorded_len);
    CHECK(out.s && memcmp(out.s, recorded, recorded_len) == 0);
    CHECK(s.ledger.n == 1);
    CHECK(axi_replay_at_end(&replay));
    axi_replay_free(&replay);
    setup_fini(&s);

    /* RECORD over the 1024 B inline bound (phase 2): the result
     * overflows to heap storage and replays bit-exact after the
     * file is changed underneath. */
    {
        static char big[2048];
        size_t i;
        for (i = 0; i < 2000; i++) big[i] = 'a';
        big[2000] = '\n';
        big[2001] = '\0';
        CHECK(write_data(big));
        CHECK(setup_init(&s, &model));
        axi_replay_init_accounted(&replay, model.body.root, &s.account);
        axi_replay_set_mode(&replay, AXI_REPLAY_RECORD);
        memset(&out, 0, sizeof out);
        ok = axi_vm_run_contract_cell_effectful_replay_diag(
            &model, ci_rd, NULL, 0, &out, 10000, &fuel_used, &grants,
            &s.ledger, &s.journal, &s.account, &s.resources, &s.storage, &s.diags,
            &replay);
        CHECK(ok == 1);
        CHECK(out.kind == VB_STR && out.slen == 2001);
        CHECK(out.s && memcmp(out.s, big, 2001) == 0);
        CHECK(s.ledger.n == 1);
        CHECK(replay.n == 1 && replay.records[0].big_result != NULL);
        CHECK(replay.records[0].result_len == 2001);
        CHECK(!replay.limit_exceeded);
        CHECK(write_data(v2));

        CHECK(axi_resource_outputs_free(&s.resources, &s.account));
        axi_vm_output_storage_release(&s.storage);
        axi_ledger_free(&s.ledger);
        {
            axi_resource_vector ceiling = { .calls = 100,
                .input_bytes = 1u << 20, .output_bytes = 1u << 20,
                .handles = 10, .children = 10 };
            axi_ledger_init_accounted(&s.ledger, model.body.root,
                                      &s.account);
            axi_resource_envelope_init(&s.resources, &ceiling,
                                       1000000000u, fixed_now, NULL);
            CHECK(axi_platform_fs_root_open(&s.resources, ".") == 0);
            memset(&s.storage, 0, sizeof s.storage);
            axi_diags_init(&s.diags);
        }
        axi_replay_set_mode(&replay, AXI_REPLAY_REPLAY);
        memset(&out, 0, sizeof out);
        ok = axi_vm_run_contract_cell_effectful_replay_diag(
            &model, ci_rd, NULL, 0, &out, 10000, &fuel_used, &grants,
            &s.ledger, &s.journal, &s.account, &s.resources, &s.storage,
            &s.diags, &replay);
        CHECK(ok == 1);
        CHECK(out.kind == VB_STR && out.slen == 2001);
        CHECK(out.s && memcmp(out.s, big, 2001) == 0);
        CHECK(axi_replay_at_end(&replay));
        axi_replay_free(&replay);
        setup_fini(&s);
    }

    /* No grant: named refusal AXI-R007, ledger untouched. */
    {
        axi_grants none;
        axi_grants_init(&none);
        CHECK(setup_init(&s, &model));
        axi_replay_init_accounted(&replay, model.body.root, &s.account);
        memset(&out, 0, sizeof out);
        ok = axi_vm_run_contract_cell_effectful_replay_diag(
            &model, ci_rd, NULL, 0, &out, 10000, &fuel_used, &none,
            &s.ledger, &s.journal, &s.account, &s.resources, &s.storage, &s.diags,
            &replay);
        CHECK(ok == 0);
        CHECK(s.diags.n >= 1 && strcmp(s.diags.d[0].code, "AXI-R007") == 0);
        /* Admission refusal (P2-7): structured trap on rd at pc 0 —
         * no instruction ran, so the ledger stays empty. */
        CHECK(strcmp(s.diags.d[0].trap_cell, "rd") == 0);
        CHECK(s.diags.d[0].trap_cell_index == ci_rd);
        CHECK(s.diags.d[0].trap_pc == 0);
        CHECK(strstr(s.diags.d[0].msg, "fs.Read") != NULL);
        CHECK(s.ledger.n == 0);
        axi_replay_free(&replay);
        setup_fini(&s);
    }

    /* W01 TTL: born-expired grant refuses at admission (named), a
     * far-future expiry runs normally. */
    {
        axi_grants ttl;
        axi_grants_init(&ttl);
        CHECK(axi_grants_add_expiring(&ttl, "fs.Read", 1) == 0);
        CHECK(setup_init(&s, &model));
        s.resources.now = axi_platform_monotonic_ns; /* real clock here */
        s.resources.deadline_ns = UINT64_MAX / 2;
        memset(&out, 0, sizeof out);
        ok = axi_vm_run_contract_cell_effectful_diag(
            &model, ci_rd, NULL, 0, &out, 10000, &fuel_used, &ttl,
            &s.ledger, &s.journal, &s.account, &s.resources, &s.storage,
            &s.diags);
        CHECK(ok == 0);
        CHECK(s.diags.n >= 1 && strcmp(s.diags.d[0].code, "AXI-R007") == 0);
        CHECK(strstr(s.diags.d[0].msg, "expired") != NULL);
        CHECK(strcmp(s.diags.d[0].trap_cell, "rd") == 0);
        CHECK(s.ledger.n == 0);
        setup_fini(&s);

        axi_grants_init(&ttl);
        CHECK(axi_grants_add_expiring(&ttl, "fs.Read",
                                      UINT64_MAX / 2) == 0);
        CHECK(setup_init(&s, &model));
        s.resources.now = axi_platform_monotonic_ns;
        s.resources.deadline_ns = UINT64_MAX / 2;
        memset(&out, 0, sizeof out);
        ok = axi_vm_run_contract_cell_effectful_diag(
            &model, ci_rd, NULL, 0, &out, 10000, &fuel_used, &ttl,
            &s.ledger, &s.journal, &s.account, &s.resources, &s.storage,
            &s.diags);
        CHECK(ok == 1);
        CHECK(s.ledger.n == 1);
        setup_fini(&s);
    }

    /* Pure cell through the effectful door; missing context refuses. */
    CHECK(setup_init(&s, &model));
    memset(&out, 0, sizeof out);
    ok = axi_vm_run_contract_cell_effectful_diag(
        &model, ci_hello, NULL, 0, &out, 1000, &fuel_used, &grants,
        &s.ledger, &s.journal, &s.account, &s.resources, &s.storage, &s.diags);
    CHECK(ok == 1 && out.kind == VB_U64 && out.bits == 42);
    CHECK(s.ledger.n == 0);
    setup_fini(&s);

    CHECK(setup_init(&s, &model));
    memset(&out, 0, sizeof out);
    ok = axi_vm_run_contract_cell_effectful_diag(
        &model, ci_hello, NULL, 0, &out, 1000, &fuel_used, &grants,
        NULL, &s.journal, &s.account, &s.resources, &s.storage, &s.diags);
    CHECK(ok == 0);
    CHECK(s.diags.n >= 1 && strcmp(s.diags.d[0].code, "AXI-E001") == 0);
    setup_fini(&s);

    /* Spawn v2 grammar: parse + encode roundtrip (P2-8 core). */
    {
        static const char payload[] =
            "AXS2\0child_mix\0" "2\0" "axchild\0" "2\0"
            "1" "0000000000000029" "\0" "52:go" "\0";
        axi_spawn_v2 req;
        axi_vval rv;
        uint8_t enc[64];
        int enc_len;
        CHECK(axi_spawn_v2_parse(payload, sizeof payload - 1, &req) == 0);
        CHECK(req.cell_len == 9 && memcmp(req.cell, "child_mix", 9) == 0);
        CHECK(req.module_kind == 2 && req.module_len == 7);
        CHECK(req.nargs == 2);
        CHECK(req.args[0].kind == VB_U64 && req.args[0].bits == 41);
        CHECK(req.args[1].kind == VB_STR && req.args[1].slen == 2
              && memcmp(req.args[1].s, "go", 2) == 0);
        memset(&rv, 0, sizeof rv);
        rv.kind = VB_STR; rv.s = "go"; rv.slen = 2;
        enc_len = axi_spawn_v2_encode_return(&rv, enc, sizeof enc);
        CHECK(enc_len == 6 && memcmp(enc, "52:go\0", 6) == 0);
        rv.kind = VB_U64; rv.bits = 42; rv.s = NULL; rv.slen = 0;
        enc_len = axi_spawn_v2_encode_return(&rv, enc, sizeof enc);
        CHECK(enc_len == 18
              && memcmp(enc, "1" "000000000000002a" "\0", 18) == 0);
        CHECK(axi_spawn_v2_parse(
                  "AXS2\0x\0" "0\0" "0\0" "junk",
                  sizeof("AXS2\0x\0" "0\0" "0\0" "junk") - 1, &req) != 0);
    }

    remove("embed-effectful.tmp");
    axb_contract_mod_free(&model);
    printf("audit embed_effectful: %u checks PASS\n", checks);
    return 0;
}
