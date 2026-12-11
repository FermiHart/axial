/* Campaign ARENA-30 W03: DIST-COMMIT must never satisfy proof-required
 * embed admission. A DIST model is built in-process (law-free body +
 * redacted commitments), encoded signed, and presented to the frozen v1
 * embed API under both profiles. */
#include <axial/axi_embed_v1.h>
#include "axi_contract.h"
#include "axi_hash.h"
#include "axi_sign.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { \
    fprintf(stderr, "embed_dist:%d: %s\n", __LINE__, #x); return 1; \
} } while (0)

static const char master_src[] =
    "cell inc2 nregs=4\n"
    "  contract 1\n"
    "    param v u64\n"
    "    ret u64\n"
    "    fuel 1000\n"
    "    pure\n"
    "  endcontract\n"
    "  k0 u64 2\n"
    "  ldk r1 k0\n"
    "  add r2 r0 r1\n"
    "  ret r2\n"
    "end\n"
    "\n"
    "cell law_inc2 nregs=6\n"
    "  contract 1\n"
    "    ret bool\n"
    "    fuel 1000\n"
    "    pure\n"
    "  endcontract\n"
    "  k0 u64 40\n"
    "  k1 u64 42\n"
    "  ldk r0 k0\n"
    "  call r0 @inc2 1\n"
    "  ldk r2 k1\n"
    "  eq r3 r0 r2\n"
    "  ret r3\n"
    "end\n";

int main(void)
{
    axb_contract_mod model;
    axi_embed_v1_context *context = NULL;
    axi_embed_v1_context_options options = {0};
    axi_embed_v1_eval_request request = {0};
    axi_embed_v1_outcome outcome = {0};
    axi_embed_v1_diag diag_entries[4] = {0};
    axi_embed_v1_diag_buffer diags = {0};
    axi_embed_v1_value arg = {0};
    axi_sig identity;
    uint8_t seed[32] = {0}, *module = NULL;
    uint8_t law_iface[32], law_body[32];
    uint64_t law_budget;
    size_t module_len = 0, ir_len = 0;
    char *ir = NULL;
    uint32_t i, kept = 0;
    int rc = 1;

    memset(&model, 0, sizeof model);
    CHECK(axb_contract_v1_parse(master_src, sizeof master_src - 1, &model) == 0);
    CHECK(model.body.n == 2);

    /* Commitments come from the master law manifest (before compaction). */
    memcpy(law_iface, model.manifest[1].iface_hash, 32);
    memcpy(law_body, model.manifest[1].body_hash, 32);
    law_budget = model.manifest[1].fuel_max;
    if (law_budget > AXPC_MAX_AGGREGATE_FUEL)
        law_budget = AXPC_MAX_AGGREGATE_FUEL;

    /* Compact out the law cell, exactly as seal-dist does. */
    for (i = 0; i < model.body.n; i++) {
        if (strncmp(model.body.cells[i].name, "law_", 4) == 0) continue;
        if (kept != i) {
            model.body.cells[kept] = model.body.cells[i];
            model.manifest[kept] = model.manifest[i];
        }
        kept++;
    }
    CHECK(kept == 1);
    model.body.n = kept;
    model.nmanifest = kept;

    memcpy(model.derivation.src_hash, model.body.src_hash, 32);
    axb_compiler_hash(model.derivation.compiler_hash);
    CHECK(axb_mod_body_hash(&model.body, model.derivation.body_hash) == 0);
    ir = axb_mod_dis_text_bounded(&model.body, AXB_CONTRACT_MAX_BYTES, &ir_len);
    CHECK(ir != NULL);
    axi_sha256((const uint8_t *)ir, ir_len, model.derivation.ir_hash);
    free(ir);
    ir = NULL;

    memset(&model.seal, 0, sizeof model.seal);
    model.seal.present = 1;
    model.seal.version = AXPC_VERSION;
    model.seal.maturity = AXPC_MATURITY_DIST;
    axb_checker_protocol_id(model.seal.checker_protocol_id);
    axb_checker_semantics_root(model.seal.checker_semantics_root);
    model.seal.laws[0].cell_index = 0;
    model.seal.laws[0].name.p = "";
    model.seal.laws[0].name.len = 0;
    memcpy(model.seal.laws[0].iface_hash, law_iface, 32);
    memcpy(model.seal.laws[0].body_hash, law_body, 32);
    model.seal.laws[0].budget = law_budget;
    model.seal.laws[0].fuel_used = 1;
    model.seal.laws[0].result_kind = AXPC_RESULT_BOOL;
    model.seal.laws[0].verdict = AXPC_VERDICT_TRUE;
    model.seal.law_count = 1;
    model.seal.aggregate_budget = law_budget;
    model.seal.aggregate_fuel_used = 1;
    CHECK(axb_contract_seal_dist_subject_root(&model,
                                              model.seal.subject_root) == 0);
    CHECK(axb_contract_seal_verify(&model, 0) == 0);
    /* Proof-required verification must fail closed on DIST. */
    CHECK(axb_contract_seal_verify(&model, 1) != 0);

    CHECK(axb_contract_v7_encode_signed(&model, seed, &module, &module_len) == 0);
    CHECK(axi_sig_make(seed, 0, seed, &identity) == 0);

    options.abi_version = AXI_EMBED_V1_ABI_VERSION;
    options.struct_size = sizeof options;
    options.module.data = module;
    options.module.len = module_len;
    memcpy(options.trusted_producer_pk, identity.pk, 32);

    options.admission_profile = AXI_EMBED_V1_ADMIT_CHECKED;
    CHECK(axi_embed_v1_context_create(&options, &context, NULL) != 0);
    CHECK(context == NULL);

    options.admission_profile = AXI_EMBED_V1_ADMIT_SIGNATURE_VALID;
    CHECK(axi_embed_v1_context_create(&options, &context, NULL) == 0);
    CHECK(context != NULL);

    request.abi_version = AXI_EMBED_V1_ABI_VERSION;
    request.struct_size = sizeof request;
    request.fuel_limit = 100;
    request.cell.data = (const uint8_t *)"inc2";
    request.cell.len = 4;
    memcpy(request.expected_iface_hash, model.manifest[0].iface_hash, 32);
    arg.kind = AXI_EMBED_V1_VALUE_U64;
    arg.bits = 40;
    request.args = &arg;
    request.argc = 1;
    outcome.abi_version = AXI_EMBED_V1_ABI_VERSION;
    outcome.struct_size = sizeof outcome;
    diags.abi_version = AXI_EMBED_V1_ABI_VERSION;
    diags.struct_size = sizeof diags;
    diags.entries = diag_entries;
    diags.capacity = 4;
    CHECK(axi_embed_v1_eval(context, &request, &outcome, &diags) == 0);
    if (outcome.kind != AXI_EMBED_V1_OUTCOME_VALUE) {
        fprintf(stderr, "embed_dist: eval refused kind=%u diag=%s: %s\n",
                outcome.kind,
                diags.count ? diag_entries[0].code : "(none)",
                diags.count ? diag_entries[0].message : "");
    }
    CHECK(outcome.kind == AXI_EMBED_V1_OUTCOME_VALUE
          && outcome.value.kind == AXI_EMBED_V1_VALUE_U64
          && outcome.value.bits == 42);

    axi_embed_v1_context_destroy(context);
    free(module);
    axb_contract_mod_free(&model);
    printf("embed_dist: %u checks PASS (DIST refused as CHECKED, admitted signature-valid)\n",
           checks);
    rc = 0;
    return rc;
}
