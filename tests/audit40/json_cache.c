/* Audit40 Wave 4: one JSON validation per invocation.
 *
 * The cached getters must return exactly what the uncached getters return
 * (same values, same missing/invalid answers) while validating a document
 * only on its first access through a cache; a document mutated between
 * accesses must revalidate, never reuse a stale verdict. The duplicate-key
 * table keeps validation linear for many-key objects: a 1200-key document
 * that the old Bloom probe refused (shared work bound exhausted by
 * quadratic rescans) now validates.
 */
#include "axi_json.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char scratch[65536];

static void check_get_cached_eq(const char *doc, size_t len, const char *path,
                                axi_json_doc_cache *cache)
{
    const char *a = NULL, *b = NULL;
    size_t an = 0, bn = 0;
    int ra = axi_json_get(doc, len, path, strlen(path), scratch, sizeof scratch, &a, &an);
    int rb = axi_json_get_cached(cache, doc, len, path, strlen(path),
                                 scratch, sizeof scratch, &b, &bn);
    assert(ra == rb);
    if (ra == 0) assert(an == bn && memcmp(a, b, an) == 0);
}

static void check_typed_cached_eq(const char *doc, size_t len, const char *path,
                                  axi_json_doc_cache *cache)
{
    axi_json_value a, b;
    int ra = axi_json_get_typed(doc, len, path, strlen(path),
                                scratch, sizeof scratch, &a);
    int rb = axi_json_get_typed_cached(cache, doc, len, path, strlen(path),
                                       scratch, sizeof scratch, &b);
    assert(ra == rb);
    if (ra == AXI_JSON_FOUND) {
        assert(a.kind == b.kind && a.length == b.length
               && memcmp(a.bytes, b.bytes, a.length) == 0);
    }
}

/* {"k000":"value-000-...", ...} with nkeys keys; returns malloc'd doc. */
static char *build_doc(int nkeys, size_t *out_len)
{
    size_t cap = (size_t)nkeys * 64 + 16, n = 0;
    char *d = malloc(cap);
    assert(d);
    d[n++] = '{';
    for (int i = 0; i < nkeys; i++) {
        if (i) d[n++] = ',';
        n += (size_t)snprintf(d + n, cap - n,
                              "\"k%03d\":\"value-%03d-abcdefghij\"", i, i);
    }
    d[n++] = '}';
    d[n] = 0;
    *out_len = n;
    return d;
}

int main(void)
{
    axi_json_doc_cache cache;
    const char *doc =
        "{\"name\":\"a\\\\nb\",\"n\":42,\"ok\":true,\"nil\":null,"
        "\"arr\":[1,2,3],\"obj\":{\"x\":\"y\"},\"esc\":\"\\\\u0041\"}";
    size_t len = strlen(doc);
    const char *out;
    size_t outlen;
    axi_json_value v;

    memset(&cache, 0, sizeof cache);

    /* Cached == legacy for every kind, including missing and bad paths. */
    check_get_cached_eq(doc, len, "$.name", &cache);
    check_get_cached_eq(doc, len, "$.n", &cache);
    check_get_cached_eq(doc, len, "$.ok", &cache);
    check_get_cached_eq(doc, len, "$.nil", &cache);
    check_get_cached_eq(doc, len, "$.arr[1]", &cache);
    check_get_cached_eq(doc, len, "$.obj.x", &cache);
    check_get_cached_eq(doc, len, "$.esc", &cache);
    check_get_cached_eq(doc, len, "$.nope", &cache);
    check_get_cached_eq(doc, len, "$.arr[9]", &cache);
    check_get_cached_eq(doc, len, "$.bad path", &cache);
    check_get_cached_eq(doc, len, "$", &cache);
    check_typed_cached_eq(doc, len, "$.name", &cache);
    check_typed_cached_eq(doc, len, "$.n", &cache);
    check_typed_cached_eq(doc, len, "$.ok", &cache);
    check_typed_cached_eq(doc, len, "$.nil", &cache);
    check_typed_cached_eq(doc, len, "$.arr", &cache);
    check_typed_cached_eq(doc, len, "$.obj", &cache);
    check_typed_cached_eq(doc, len, "$.esc", &cache);
    check_typed_cached_eq(doc, len, "$.nope", &cache);
    assert(axi_json_get_typed_cached(&cache, doc, len, "$.n", 3,
                                     scratch, sizeof scratch, &v) == AXI_JSON_FOUND
           && v.kind == AXI_JSON_NUMBER);
    assert(axi_json_get_typed_cached(&cache, doc, len, "$.nope", 6,
                                     scratch, sizeof scratch, &v) == AXI_JSON_MISSING);

    /* A NULL cache behaves exactly like the uncached getter. */
    check_get_cached_eq(doc, len, "$.obj.x", NULL);
    check_typed_cached_eq(doc, len, "$.arr[0]", NULL);

    /* Invalid document: refused on the first and on every later access,
     * through the cache and without it. */
    {
        const char *bad = "{\"a\":1,}";
        size_t bl = strlen(bad);
        axi_json_doc_cache bad_cache;
        memset(&bad_cache, 0, sizeof bad_cache);
        assert(axi_json_get_cached(&bad_cache, bad, bl, "$.a", 3,
                                   scratch, sizeof scratch, &out, &outlen) != 0);
        assert(axi_json_get_cached(&bad_cache, bad, bl, "$.a", 3,
                                   scratch, sizeof scratch, &out, &outlen) != 0);
        assert(axi_json_get(bad, bl, "$.a", 3,
                            scratch, sizeof scratch, &out, &outlen) != 0);
        assert(axi_json_validate(bad, bl) != 0);
    }

    /* Duplicate keys are refused through the cache, including a duplicate
     * at the end of a 300-key object (past the old Bloom saturation point)
     * and a duplicate nested object; the same key in sibling objects is
     * fine, as are 300 distinct keys sharing Bloom bits. */
    {
        size_t dl;
        char *many = build_doc(300, &dl);
        axi_json_doc_cache dc;
        memset(&dc, 0, sizeof dc);
        assert(axi_json_get_cached(&dc, many, dl, "$.k299", 6,
                                   scratch, sizeof scratch, &out, &outlen) == 0);
        assert(outlen == strlen("value-299-abcdefghij")
               && memcmp(out, "value-299-abcdefghij", outlen) == 0);
        /* Append a duplicate of k000 by hand: rebuild with a dup tail. */
        {
            size_t n2 = dl + 16;
            char *dup = malloc(n2 + 1);
            assert(dup);
            memcpy(dup, many, dl - 1); /* drop the closing '}' */
            n2 = dl - 1;
            /* 11 bytes written (",\"k000\":0}" + NUL); keep the size
             * argument within the remaining object size for _FORTIFY. */
            n2 += (size_t)snprintf(dup + n2, 16, ",\"k000\":0}");
            assert(axi_json_validate(dup, n2) != 0);
            memset(&dc, 0, sizeof dc);
            assert(axi_json_get_cached(&dc, dup, n2, "$.k000", 6,
                                       scratch, sizeof scratch, &out, &outlen) != 0);
            free(dup);
        }
        free(many);
        assert(axi_json_validate("{\"a\":{\"x\":1,\"x\":2}}",
                                 strlen("{\"a\":{\"x\":1,\"x\":2}}")) != 0);
        assert(axi_json_validate("{\"a\":{\"x\":1},\"b\":{\"x\":2}}",
                                 strlen("{\"a\":{\"x\":1},\"b\":{\"x\":2}}")) == 0);
        /* Escaped spelling of an existing key is still the same key. */
        assert(axi_json_validate("{\"a\":1,\"\\u0061\":2}",
                                 strlen("{\"a\":1,\"\\u0061\":2}")) != 0);
    }

    /* A 1200-key document validates now (the old quadratic duplicate probe
     * exhausted the shared work bound and refused it). */
    {
        size_t l1200;
        char *d1200 = build_doc(1200, &l1200);
        axi_json_doc_cache c1200;
        memset(&c1200, 0, sizeof c1200);
        assert(axi_json_validate(d1200, l1200) == 0);
        assert(axi_json_get_cached(&c1200, d1200, l1200, "$.k1199", 7,
                                   scratch, sizeof scratch, &out, &outlen) == 0);
        assert(outlen == strlen("value-1199-abcdefghij"));
        free(d1200);
    }

    /* Mutation between accesses in one cache: a structural change is
     * refused (revalidated, not trusted), a value change returns the NEW
     * value (revalidated, never a stale accept). */
    {
        char mut[128];
        axi_json_doc_cache mc;
        const char *small = "{\"a\":\"hello\",\"b\":1}";
        size_t sl = strlen(small);
        memset(&mc, 0, sizeof mc);
        assert(axi_json_get_cached(&mc, small, sl, "$.a", 3,
                                   scratch, sizeof scratch, &out, &outlen) == 0);
        assert(outlen == 5 && memcmp(out, "hello", 5) == 0);
        memcpy(mut, small, sl + 1);
        mut[0] = 'x'; /* structural: no longer JSON */
        assert(axi_json_get_cached(&mc, mut, sl, "$.a", 3,
                                   scratch, sizeof scratch, &out, &outlen) != 0);
        memcpy(mut, small, sl + 1);
        mut[6] = 'j'; /* "hello" -> "jello": still valid, new value */
        assert(axi_json_get_cached(&mc, mut, sl, "$.a", 3,
                                   scratch, sizeof scratch, &out, &outlen) == 0);
        assert(outlen == 5 && memcmp(out, "jello", 5) == 0);
        /* The same mutation is caught on a large document (SHA-256 path). */
        {
            size_t ll;
            char *big = build_doc(100, &ll);
            axi_json_doc_cache bc;
            memset(&bc, 0, sizeof bc);
            assert(ll > AXI_JSON_CACHE_SMALL_MAX);
            assert(axi_json_get_cached(&bc, big, ll, "$.k000", 6,
                                       scratch, sizeof scratch, &out, &outlen) == 0);
            big[0] = 'x';
            assert(axi_json_get_cached(&bc, big, ll, "$.k000", 6,
                                       scratch, sizeof scratch, &out, &outlen) != 0);
            big[0] = '{';
            /* Byte 9 is the 'v' of the first value ("value-000-..."). */
            big[9] = 'x';
            assert(axi_json_get_cached(&bc, big, ll, "$.k000", 6,
                                       scratch, sizeof scratch, &out, &outlen) == 0);
            assert(outlen == strlen("xalue-000-abcdefghij")
                   && memcmp(out, "xalue-000-abcdefghij", outlen) == 0);
            free(big);
        }
    }

    /* Alternating documents in one cache: each access is judged on its
     * own bytes, in either order. */
    {
        const char *da = "{\"k\":\"A\"}", *db = "{\"k\":\"B\"}";
        axi_json_doc_cache ac;
        memset(&ac, 0, sizeof ac);
        assert(axi_json_get_cached(&ac, da, strlen(da), "$.k", 3,
                                   scratch, sizeof scratch, &out, &outlen) == 0
               && outlen == 1 && out[0] == 'A');
        assert(axi_json_get_cached(&ac, db, strlen(db), "$.k", 3,
                                   scratch, sizeof scratch, &out, &outlen) == 0
               && outlen == 1 && out[0] == 'B');
        assert(axi_json_get_cached(&ac, da, strlen(da), "$.k", 3,
                                   scratch, sizeof scratch, &out, &outlen) == 0
               && outlen == 1 && out[0] == 'A');
    }

    puts("json_cache: PASS");
    return 0;
}
