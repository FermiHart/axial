/* axial — policy builtins runtime (M3). Bear Core.
 * SPDX-License-Identifier: LicenseRef-SPL-1.0
 */
#include "axi_builtin.h"
#include "axi_cap_table.h"
#include "axi_json.h"
#include "axi_u64.h"
#include "axi_builtin_registry.h"
#include <string.h>
#include <limits.h>

/* ---- builtin table -------------------------------------------------------- */

#define RUNTIME_ROW(name, arity, p0, p1, p2, ret, cap, capstr, impure) \
    { name, arity, cap, capstr },
static const axi_builtin_info BUILTINS[] = {
    AXI_BUILTIN_REGISTRY(RUNTIME_ROW)
    { NULL, 0, CAP_NONE, NULL }
};
#undef RUNTIME_ROW
#define LENGTH_ROW(name, arity, p0, p1, p2, ret, cap, capstr, impure) sizeof(name)-1,
static const size_t BUILTIN_LENGTHS[] = { AXI_BUILTIN_REGISTRY(LENGTH_ROW) };
#undef LENGTH_ROW

/* Indices into BUILTINS, in AXI_BUILTIN_REGISTRY order. Dispatch in
 * axi_builtin_exec_info switches on the index instead of re-comparing the
 * name with strcmp/strncmp on every call. Keep in sync with the registry:
 * the count check below pins add/remove, and the per-builtin tests (each
 * builtin is exercised by name through lookup, which yields the index)
 * catch a reorder, which would misdispatch and fail loudly. */
enum {
    BUILTIN_FS_PATH_UNDER = 0,
    BUILTIN_JSON_GET,
    BUILTIN_JSON_BOOL,
    BUILTIN_JSON_U64,
    BUILTIN_JSON_I64,
    BUILTIN_JSON_STRING,
    BUILTIN_JSON_KIND,
    BUILTIN_BUDGET_FITS,
    BUILTIN_BUDGET_FITS_PRODUCT,
    BUILTIN_MATH_ADD_CHECKED,
    BUILTIN_MATH_SUB_CHECKED,
    BUILTIN_MATH_MUL_CHECKED,
    BUILTIN_MATH_DIV_CHECKED,
    BUILTIN_MATH_MOD_CHECKED,
    BUILTIN_BITS_AND,
    BUILTIN_BITS_OR,
    BUILTIN_BITS_XOR,
    BUILTIN_BITS_NOT,
    BUILTIN_TEXT_LEN,
    BUILTIN_TEXT_LOWER,
    BUILTIN_TEXT_SLICE,
    BUILTIN_TEXT_FIND,
    BUILTIN_TEXT_RFIND,
    BUILTIN_MATH_TO_U64,
    BUILTIN_BLOB_LEN,
    BUILTIN_BLOB_GET,
    BUILTIN_BLOB_SLICE,
    BUILTIN_COUNT
};
/* C99 compile-time count check: the table is the registry plus the sentinel. */
typedef char axi_builtin_count_check[
    sizeof BUILTINS / sizeof *BUILTINS == (size_t)BUILTIN_COUNT + 1 ? 1 : -1];

/* Index of `bi` in BUILTINS, or -1 when it did not come from the lookup
 * (a foreign pointer must never reach the dispatch switch: `bi - BUILTINS`
 * on it would be undefined). */
static int builtin_index(const axi_builtin_info *bi)
{
    if (!bi || bi < BUILTINS || bi >= BUILTINS + BUILTIN_COUNT) return -1;
    return (int)(bi - BUILTINS);
}

int axi_builtin_needs_json_scratch(const axi_builtin_info *bi)
{
    int idx = builtin_index(bi);
    return (idx >= BUILTIN_JSON_GET && idx <= BUILTIN_JSON_KIND)
        || idx == BUILTIN_TEXT_LOWER;
}

typedef char axi_path_buffer[PATH_MAX];

const axi_builtin_info *axi_builtin_lookup(const char *name, size_t len)
{
    if (!name) return NULL;
    for (int i = 0; BUILTINS[i].name; i++) {
        if (BUILTIN_LENGTHS[i] == len &&
            memcmp(BUILTINS[i].name, name, len) == 0)
            return &BUILTINS[i];
    }
    return NULL;
}

int axi_builtin_scratch_bytes_info(const axi_builtin_info *bi, size_t *bytes)
{
    size_t one = sizeof(axi_path_buffer);
    if (!bi || !bytes) return -1;
    *bytes = 0;
    if (builtin_index(bi) != BUILTIN_FS_PATH_UNDER) return 0;
    if (one > (size_t)-1 - one) return -1;
    *bytes = one + one;
    return 0;
}

int axi_builtin_scratch_bytes(const char *name, size_t len, size_t *bytes)
{
    const axi_builtin_info *bi;
    if (!name || !bytes) return -1;
    *bytes = 0;
    bi = axi_builtin_lookup(name, len);
    if (!bi) return 0;
    return axi_builtin_scratch_bytes_info(bi, bytes);
}

/* ---- helpers -------------------------------------------------------------- */

static int v_is_str(const axi_vval *v)
{
    return v && (v->kind == VB_STR || v->kind == VB_BYTES);
}

static void v_set_bool(axi_vval *out, int v)
{
    out->kind = VB_BOOL;
    out->bits = v ? 1 : 0;
    out->s = NULL;
    out->slen = 0;
}

static void v_set_str(axi_vval *out, const char *s, uint32_t len)
{
    out->kind = VB_STR;
    out->bits = 0;
    out->s = s;
    out->slen = len;
}


/* Simple canonicalisation: remove redundant slashes and . / .. components.
 * Writes into dst (size dsize) and returns dst, or NULL on overflow. */
static char *canon_path(const char *src, size_t slen, char *dst, size_t dsize)
{
    char *out = dst;
    size_t n = 0;
    const char *end = src + slen;
    /* INV-296 / AXI-INV-091: lexical bytes cannot alias through C-string NUL. */
    if (memchr(src, '\0', slen)) return NULL;
    int absolute = (slen > 0 && src[0] == '/');
    if (absolute) {
        if (n + 1 >= dsize) return NULL;
        out[n++] = '/';
    }
    const char *p = src;
    while (p < end) {
        while (p < end && *p == '/') p++;
        if (p == end) break;
        const char *seg = p;
        while (p < end && *p != '/') p++;
        size_t len = (size_t)(p - seg);
        if (len == 1 && seg[0] == '.') {
            continue;
        } else if (len == 2 && seg[0] == '.' && seg[1] == '.') {
            size_t base = absolute ? 1u : 0u;
            /* Preserve unresolved relative ..; dropping it changes authority.
             * INV-285 / AXI-INV-080. */
            if (n > base) {
                size_t j = n;
                while (j > 0 && out[j - 1] != '/') j--;
                if (n - j != 2 || out[j] != '.' || out[j + 1] != '.') {
                    n = j > base ? j - 1 : base;
                    continue;
                }
            }
            if (absolute) continue;
        }
        if (n > 0 && out[n - 1] != '/') {
            if (n + 1 >= dsize) return NULL;
            out[n++] = '/';
        }
        if (n + len >= dsize) return NULL;
        memcpy(out + n, seg, len);
        n += len;
    }
    if (n == 0) {
        if (n + 1 >= dsize) return NULL;
        out[n++] = '.';
    }
    out[n] = '\0';
    return dst;
}

/* Lexical predicate only: symlink/resource containment belongs to the effect
 * door and its root-bearing kernel cap. INV-293 / AXI-INV-088. */
static int path_under(const char *child, size_t child_len,
                      const char *root, size_t root_len)
{
    axi_path_buffer c, r;
    if (!child || !root) return 0;
    if (!canon_path(child, child_len, c, sizeof c)) return 0;
    if (!canon_path(root, root_len, r, sizeof r)) return 0;
    size_t rl = strlen(r);
    size_t cl = strlen(c);
    if (rl == 0) return 1;
    if (rl == 1 && r[0] == '/') {
        /* root = "/" : child is under if absolute */
        return cl > 0 && c[0] == '/';
    }
    if (cl < rl) return 0;
    if (memcmp(c, r, rl) != 0) return 0;
    /* boundary: either exact match, or next char is / */
    if (cl == rl || c[rl] == '/') return 1;
    return 0;
}


static const char *const JSON_KINDS[] = {
    "invalid", "string", "number", "bool", "null", "array", "object"
};

/* ---- implementations ------------------------------------------------------ */

/* Dispatch by registry index (Wave 2). Same contract, messages and results
 * as the old name-based chain below; only the dispatch key changed, so a
 * builtin that used to succeed/fail keeps succeeding/failing identically. */
int axi_builtin_exec_info(const axi_builtin_info *bi, const axi_vval *args,
                          int arity, axi_vval *out, const char **errmsg,
                          char *json_scratch, size_t json_scratch_cap)
{
    return axi_builtin_exec_info_cached(bi, args, arity, out, errmsg,
                                        json_scratch, json_scratch_cap, NULL);
}

int axi_builtin_exec_info_cached(const axi_builtin_info *bi, const axi_vval *args,
                                 int arity, axi_vval *out, const char **errmsg,
                                 char *json_scratch, size_t json_scratch_cap,
                                 axi_json_doc_cache *json_cache)
{
    int idx;
    if (!errmsg) return -1;
    if (!bi || !args || !out) { *errmsg = "invalid builtin arguments"; return -1; }
    idx = builtin_index(bi);
    if (idx < 0) { *errmsg = "builtin not found"; return -1; }
    if (arity != bi->arity) { *errmsg = "wrong arity"; return -1; }

    switch (idx) {
    case BUILTIN_FS_PATH_UNDER:
        if (!v_is_str(&args[0]) || !v_is_str(&args[1]))
            { *errmsg = "fs.path_under wants two strings"; return -1; }
        v_set_bool(out, path_under(args[0].s, args[0].slen,
                                   args[1].s, args[1].slen));
        return 0;
    case BUILTIN_JSON_GET: {
        /* Legacy textual conversion stays explicit. With a per-invocation
         * cache (Wave 4) the document validates once; without one it
         * validates on every call, as before. Malformed documents never
         * expose a prefix either way. */
        const char *res; size_t n;
        int grc;
        if (!v_is_str(&args[0]) || !v_is_str(&args[1]))
            { *errmsg = "json getter wants JSON and path strings"; return -1; }
        grc = json_cache
            ? axi_json_get_cached(json_cache, args[0].s, args[0].slen,
                                  args[1].s, args[1].slen,
                                  json_scratch, json_scratch_cap, &res, &n)
            : axi_json_get(args[0].s, args[0].slen, args[1].s, args[1].slen,
                           json_scratch, json_scratch_cap, &res, &n);
        if (grc != 0)
            { *errmsg = "invalid JSON document or path not found"; return -1; }
        v_set_str(out, res, (uint32_t)n); return 0;
    }
    case BUILTIN_JSON_BOOL:
    case BUILTIN_JSON_U64:
    case BUILTIN_JSON_I64:
    case BUILTIN_JSON_STRING:
    case BUILTIN_JSON_KIND: {
        axi_json_value value;
        int rc;
        if (!v_is_str(&args[0]) || !v_is_str(&args[1]))
            { *errmsg = "json getter wants JSON and path strings"; return -1; }
        rc = json_cache
            ? axi_json_get_typed_cached(json_cache, args[0].s, args[0].slen,
                                        args[1].s, args[1].slen,
                                        json_scratch, json_scratch_cap, &value)
            : axi_json_get_typed(args[0].s, args[0].slen, args[1].s, args[1].slen,
                                 json_scratch, json_scratch_cap, &value);
        if (idx == BUILTIN_JSON_KIND && rc == AXI_JSON_MISSING) {
            v_set_str(out, "missing", 7); return 0;
        }
        if (rc != AXI_JSON_FOUND) {
            *errmsg = rc == AXI_JSON_MISSING ? "JSON field missing" : "invalid JSON document or path";
            return -1;
        }
        if (idx == BUILTIN_JSON_KIND) {
            const char *kind = JSON_KINDS[value.kind];
            v_set_str(out, kind, (uint32_t)strlen(kind)); return 0;
        }
        if (idx == BUILTIN_JSON_BOOL) {
            if (value.kind != AXI_JSON_BOOLEAN)
                { *errmsg = "JSON field is not bool"; return -1; }
            v_set_bool(out, value.length == 4); return 0;
        }
        if (idx == BUILTIN_JSON_STRING) {
            if (value.kind != AXI_JSON_STRING)
                { *errmsg = "JSON field is not string"; return -1; }
            v_set_str(out, value.bytes, (uint32_t)value.length); return 0;
        }
        /* json.u64 / json.i64 */
        {
            uint64_t bits;
            const char *digits = value.bytes; size_t n = value.length;
            int is_signed = idx == BUILTIN_JSON_I64;
            int negative = is_signed && n && digits[0] == '-';
            if (negative) { digits++; n--; }
            if (value.kind != AXI_JSON_NUMBER ||
                axi_u64_parse(digits, n, AXI_U64_ZERO_PERMITTED, &bits) != AXI_U64_OK ||
                (is_signed && bits > (negative ? UINT64_C(1)<<63 : INT64_MAX))) {
                *errmsg = "JSON field is not an exact in-range integer"; return -1;
            }
            out->kind = is_signed ? VB_I64 : VB_U64;
            out->bits = negative ? UINT64_C(0) - bits : bits;
            out->s = NULL; out->slen = 0; return 0;
        }
    }
    case BUILTIN_BUDGET_FITS:
    case BUILTIN_BUDGET_FITS_PRODUCT:
    case BUILTIN_MATH_ADD_CHECKED:
    case BUILTIN_MATH_SUB_CHECKED:
    case BUILTIN_MATH_MUL_CHECKED:
    case BUILTIN_MATH_DIV_CHECKED:
    case BUILTIN_MATH_MOD_CHECKED: {
        uint64_t value = 0;
        axi_arith_status status = AXI_ARITH_INVALID;
        for (int i = 0; i < arity; i++) if (args[i].kind != VB_U64) {
            *errmsg = "checked arithmetic requires u64 arguments"; return -1;
        }
        switch (idx) {
        case BUILTIN_BUDGET_FITS:
            v_set_bool(out, axi_u64_budget_fits(args[0].bits, args[1].bits, args[2].bits)); return 0;
        case BUILTIN_BUDGET_FITS_PRODUCT:
            v_set_bool(out, axi_u64_product_fits(args[0].bits, args[1].bits, args[2].bits)); return 0;
        case BUILTIN_MATH_ADD_CHECKED:
            status = axi_u64_add_checked(args[0].bits, args[1].bits, &value); break;
        case BUILTIN_MATH_SUB_CHECKED:
            status = axi_u64_sub_checked(args[0].bits, args[1].bits, &value); break;
        case BUILTIN_MATH_MUL_CHECKED:
            status = axi_u64_mul_checked(args[0].bits, args[1].bits, &value); break;
        case BUILTIN_MATH_DIV_CHECKED:
            status = axi_u64_div_checked(args[0].bits, args[1].bits, &value); break;
        case BUILTIN_MATH_MOD_CHECKED:
            status = axi_u64_mod_checked(args[0].bits, args[1].bits, &value); break;
        default:
            break;
        }
        if (status != AXI_ARITH_OK) {
            *errmsg = status == AXI_ARITH_OVERFLOW ? "u64 overflow" :
                      status == AXI_ARITH_UNDERFLOW ? "u64 underflow" :
                      status == AXI_ARITH_DIVZERO ? "u64 division by zero" : "invalid arithmetic";
            return -1;
        }
        out->kind = VB_U64; out->bits = value; out->s = NULL; out->slen = 0; return 0;
    }
    case BUILTIN_BITS_AND:
    case BUILTIN_BITS_OR:
    case BUILTIN_BITS_XOR:
    case BUILTIN_BITS_NOT: {
        /* Arena-mask profile (campaign ARENA-30 W04): total u64 bitwise ops
         * as pure builtins — the registry extension point exists precisely
         * so new ops never renumber opcodes or the artifact ABI. */
        uint64_t value;
        for (int i = 0; i < arity; i++) if (args[i].kind != VB_U64) {
            *errmsg = "bitwise builtins require u64 arguments"; return -1;
        }
        switch (idx) {
        case BUILTIN_BITS_AND: value = args[0].bits & args[1].bits; break;
        case BUILTIN_BITS_OR:  value = args[0].bits | args[1].bits; break;
        case BUILTIN_BITS_XOR: value = args[0].bits ^ args[1].bits; break;
        default:               value = ~args[0].bits; break;
        }
        out->kind = VB_U64; out->bits = value; out->s = NULL; out->slen = 0; return 0;
    }
    case BUILTIN_TEXT_LEN:
    case BUILTIN_TEXT_LOWER:
    case BUILTIN_TEXT_SLICE:
    case BUILTIN_TEXT_FIND: {
        /* String profile (campaign ARENA-30 W21): pure, total, clamped.
         * text.slice clamps to bounds (never traps on range); text.find
         * returns -1 when absent; str.lower copies into the invocation
         * scratch the VM reserves for this builtin. */
        if (args[0].kind != VB_STR) {
            *errmsg = "string builtins require str arguments"; return -1;
        }
        if (idx == BUILTIN_TEXT_LEN) {
            out->kind = VB_U64; out->bits = args[0].slen;
            out->s = NULL; out->slen = 0; return 0;
        }
        if (idx == BUILTIN_TEXT_LOWER) {
            uint32_t i;
            if (!json_scratch || args[0].slen > json_scratch_cap) {
                *errmsg = "text.lower scratch exhausted"; return -1;
            }
            for (i = 0; i < args[0].slen; i++) {
                unsigned char c = (unsigned char)args[0].s[i];
                json_scratch[i] = (char)((c >= 'A' && c <= 'Z') ? c + 32 : c);
            }
            v_set_str(out, json_scratch, args[0].slen);
            return 0;
        }
        if (idx == BUILTIN_TEXT_SLICE) {
            uint64_t start, count;
            if (args[1].kind != VB_U64 || args[2].kind != VB_U64) {
                *errmsg = "text.slice wants (str, u64, u64)"; return -1;
            }
            start = args[1].bits;
            if (start > args[0].slen) start = args[0].slen;
            count = args[2].bits;
            if (count > args[0].slen - start) count = args[0].slen - start;
            v_set_str(out, args[0].s + start, (uint32_t)count);
            return 0;
        }
        /* BUILTIN_TEXT_FIND */
        {
            int64_t found = -1;
            uint32_t i, nlen;
            if (args[1].kind != VB_STR) {
                *errmsg = "text.find wants (str, str)"; return -1;
            }
            nlen = args[1].slen;
            if (nlen == 0) found = 0;
            else if (nlen <= args[0].slen) {
                for (i = 0; i + nlen <= args[0].slen; i++) {
                    if (memcmp(args[0].s + i, args[1].s, nlen) == 0) {
                        found = (int64_t)i;
                        break;
                    }
                }
            }
            out->kind = VB_I64;
            out->bits = (uint64_t)found;
            out->s = NULL; out->slen = 0;
            return 0;
        }
    }
    case BUILTIN_BLOB_LEN:
    case BUILTIN_BLOB_GET:
    case BUILTIN_BLOB_SLICE: {
        /* Bounded-iteration profile (campaign ARENA-30 W23): bytes access
         * for fuel-bounded recursive scans. get traps out of range;
         * slice clamps, mirroring text.slice. */
        if (args[0].kind != VB_BYTES) {
            *errmsg = "blob builtins require bytes arguments"; return -1;
        }
        if (idx == BUILTIN_BLOB_LEN) {
            out->kind = VB_U64; out->bits = args[0].slen;
            out->s = NULL; out->slen = 0; return 0;
        }
        if (idx == BUILTIN_BLOB_GET) {
            if (args[1].kind != VB_U64) {
                *errmsg = "blob.get wants (bytes, u64)"; return -1;
            }
            if (args[1].bits >= args[0].slen) {
                *errmsg = "blob.get index out of range"; return -1;
            }
            out->kind = VB_U64;
            out->bits = (unsigned char)args[0].s[args[1].bits];
            out->s = NULL; out->slen = 0; return 0;
        }
        {
            uint64_t start, count;
            if (args[1].kind != VB_U64 || args[2].kind != VB_U64) {
                *errmsg = "blob.slice wants (bytes, u64, u64)"; return -1;
            }
            start = args[1].bits;
            if (start > args[0].slen) start = args[0].slen;
            count = args[2].bits;
            if (count > args[0].slen - start) count = args[0].slen - start;
            out->kind = VB_BYTES; out->bits = 0;
            out->s = args[0].s + start; out->slen = (uint32_t)count;
            return 0;
        }
    }
    case BUILTIN_TEXT_RFIND: {
        int64_t found = -1;
        uint32_t i, nlen;
        if (args[0].kind != VB_STR || args[1].kind != VB_STR) {
            *errmsg = "text.rfind wants (str, str)"; return -1;
        }
        nlen = args[1].slen;
        if (nlen == 0) found = (int64_t)args[0].slen;
        else if (nlen <= args[0].slen) {
            for (i = args[0].slen - nlen + 1; i-- > 0;) {
                if (memcmp(args[0].s + i, args[1].s, nlen) == 0) {
                    found = (int64_t)i;
                    break;
                }
            }
        }
        out->kind = VB_I64;
        out->bits = (uint64_t)found;
        out->s = NULL; out->slen = 0;
        return 0;
    }
    case BUILTIN_MATH_TO_U64: {
        /* Checked widening for index results (find/rfind): negative is a
         * trap, never a wrap. There is no implicit coercion anywhere. */
        int64_t v;
        if (args[0].kind != VB_I64) {
            *errmsg = "math.to_u64 wants an i64 argument"; return -1;
        }
        v = (int64_t)args[0].bits;
        if (v < 0) { *errmsg = "math.to_u64 of a negative value"; return -1; }
        out->kind = VB_U64; out->bits = (uint64_t)v;
        out->s = NULL; out->slen = 0; return 0;
    }
    default:
        break;
    }
    *errmsg = "builtin not implemented";
    return -1;
}

int axi_builtin_exec(const char *name, const axi_vval *args, int arity,
                     axi_vval *out, const char **errmsg,
                     char *json_scratch, size_t json_scratch_cap)
{
    const axi_builtin_info *bi;
    if (!errmsg) return -1;
    if (!name || !args || !out) { *errmsg = "invalid builtin arguments"; return -1; }
    bi = axi_builtin_lookup(name, strlen(name));
    if (!bi) { *errmsg = "builtin not found"; return -1; }
    return axi_builtin_exec_info(bi, args, arity, out, errmsg,
                                 json_scratch, json_scratch_cap);
}
