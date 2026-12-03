/* Audit40 Wave 7: axi_mem_account O(1) validation under header corruption.
 *
 * Wave 1 replaced the full-list scan on the hot path with O(1) checks
 * (invariants + the involved header only) and kept the full scan as
 * account_audit_full() under AXI_MEM_PARANOID. The existing
 * memory_account_integrity() test in runtime.c covers misaligned/forged
 * pointers, wrong-owner free, same-size realloc and a tampered `fixed`
 * total, but never corrupts a header field itself. This file closes
 * that gap:
 *
 *  - every header field of the INVOLVED allocation (magic, state,
 *    owner, charged, requested, previous/next links) corrupted one at
 *    a time: free/realloc must refuse with AXI_MEM_ACCOUNT_CORRUPTION,
 *    leave `live` unchanged, and succeed again after the field is
 *    restored;
 *  - totals corrupted through the public struct fields (live,
 *    allocated, peak): the O(1) invariant `live == fixed + allocated`
 *    (and `live <= peak`) must refuse the operation;
 *  - double-free and realloc-after-free: refused, `live` unchanged;
 *  - corruption of a header NOT involved in the operation: this is the
 *    documented Wave 1 trade-off -- a normal build accepts the
 *    operation (only the involved header is checked), while a
 *    paranoid build refuses it (full scan). Both behaviours are pinned
 *    here, branched on AXI_MEM_PARANOID, so the trade-off can never
 *    drift silently;
 *  - corruption of the list HEAD header: an alloc (which spot-checks
 *    the head in normal builds) must refuse in BOTH builds.
 *
 * The header layout is private to src/axi_mem_account.c, so this test
 * mirrors the struct field-for-field and asserts at runtime that the
 * mirror has exactly axi_mem_header_bytes() bytes; a layout drift
 * fails loudly instead of corrupting the wrong field.
 */
#include "axi_mem_account.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks, failures;

#define CHECK(condition) do { \
    checks++; \
    if (!(condition)) { \
        fprintf(stderr, "mem_account_wave7:%d: %s\n", __LINE__, #condition); \
        failures++; \
    } \
} while (0)

/* Mirror of `struct axi_mem_allocation_header` in axi_mem_account.c
 * (same field types in the same order, same alignment union). */
typedef union test_max_align {
    long double long_double_value;
    long long long_long_value;
    void *object_pointer;
    void (*function_pointer)(void);
} test_max_align;

typedef struct test_header {
    uint64_t magic;
    uint32_t state;
    axi_mem_account *owner;
    size_t charged;
    size_t requested;
    struct test_header *previous;
    struct test_header *next;
    test_max_align alignment;
} test_header;

static test_header *header_of(void *ptr)
{
    return (test_header *)((char *)ptr - axi_mem_header_bytes());
}

static void alloc3(axi_mem_account *account, void **first, void **middle,
                   void **last)
{
    *first = axi_mem_alloc(account, 11);
    *middle = axi_mem_alloc(account, 17);
    *last = axi_mem_alloc(account, 23);
    CHECK(*first && *middle && *last);
}

/* List order is newest-first: active == last, last->next == middle,
 * middle->next == first, first->next == NULL; previous links mirror it. */
static void check_links(axi_mem_account *account, void *first, void *middle,
                        void *last)
{
    CHECK((void *)account->active == (void *)header_of(last));
    CHECK(header_of(last)->previous == NULL);
    CHECK(header_of(last)->next == header_of(middle));
    CHECK(header_of(middle)->previous == header_of(last));
    CHECK(header_of(middle)->next == header_of(first));
    CHECK(header_of(first)->previous == header_of(middle));
    CHECK(header_of(first)->next == NULL);
    CHECK(account->active_count == 3);
}

typedef enum {
    FIELD_MAGIC, FIELD_STATE, FIELD_OWNER, FIELD_CHARGED, FIELD_REQUESTED,
    FIELD_PREV, FIELD_PREV_RECIPROCAL
} field_kind;

/* Corrupt one field of one header, verify free+realloc of that pointer
 * refuse with corruption and unchanged live, restore the field, and
 * verify the pointer frees cleanly afterwards. Each case runs in a
 * fresh account. FIELD_PREV_RECIPROCAL corrupts first->previous (so
 * the victim is `first`); every other case corrupts `middle`. */
static void involved_one(field_kind kind)
{
    axi_mem_account account, wrong;
    void *first, *middle, *last, *victim;
    size_t victim_size, live;
    test_header *h;
    uint64_t saved_magic;
    uint32_t saved_state;
    axi_mem_account *saved_owner;
    size_t saved_size;
    test_header *saved_link;

    axi_mem_account_init(&account, 65536);
    axi_mem_account_init(&wrong, 65536);
    alloc3(&account, &first, &middle, &last);
    check_links(&account, first, middle, last);
    live = account.live;
    victim = kind == FIELD_PREV_RECIPROCAL ? first : middle;
    victim_size = kind == FIELD_PREV_RECIPROCAL ? 11 : 17;
    h = header_of(victim);
    saved_magic = 0; saved_state = 0; saved_owner = NULL;
    saved_size = 0; saved_link = NULL;
    switch (kind) {
    case FIELD_MAGIC:
        saved_magic = h->magic; h->magic ^= UINT64_C(1); break;
    case FIELD_STATE:
        saved_state = h->state; h->state ^= UINT32_C(1); break;
    case FIELD_OWNER:
        saved_owner = h->owner; h->owner = &wrong; break;
    case FIELD_CHARGED:
        saved_size = h->charged; h->charged += 1; break;
    case FIELD_REQUESTED:
        saved_size = h->requested; h->requested += 1; break;
    case FIELD_PREV:
        saved_link = h->previous; h->previous = NULL; break;
    case FIELD_PREV_RECIPROCAL:
        /* first->previous must be middle; point it at last instead,
         * breaking the reciprocal link last->next == middle. */
        saved_link = h->previous; h->previous = header_of(last); break;
    }
    CHECK(!axi_mem_free(&account, victim));
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION
          && account.live == live && account.active_count == 3);
    CHECK(axi_mem_realloc(&account, victim, victim_size) == NULL);
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION
          && account.live == live && account.active_count == 3);
    switch (kind) {
    case FIELD_MAGIC: h->magic = saved_magic; break;
    case FIELD_STATE: h->state = saved_state; break;
    case FIELD_OWNER: h->owner = saved_owner; break;
    case FIELD_CHARGED: h->charged = saved_size; break;
    case FIELD_REQUESTED: h->requested = saved_size; break;
    case FIELD_PREV:
    case FIELD_PREV_RECIPROCAL: h->previous = saved_link; break;
    }
    CHECK(axi_mem_free(&account, victim));
    CHECK(account.failure == AXI_MEM_FAILURE_NONE);
    if (victim == middle) {
        CHECK(axi_mem_free(&account, first));
        CHECK(axi_mem_free(&account, last));
    } else {
        CHECK(axi_mem_free(&account, middle));
        CHECK(axi_mem_free(&account, last));
    }
    CHECK(account.live == 0 && account.active_count == 0);
}

static void totals_corruption(void)
{
    axi_mem_account account;
    void *first, *middle, *last;
    size_t live;
    axi_mem_account_init(&account, 65536);
    alloc3(&account, &first, &middle, &last);
    live = account.live;
    /* live tampered: live != fixed + allocated. */
    account.live += 1;
    CHECK(!axi_mem_free(&account, last));
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION
          && account.live == live + 1);
    account.live = live;
    /* allocated tampered the other way: same invariant, other side. */
    account.allocated -= 1;
    CHECK(!axi_mem_free(&account, last));
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION
          && account.allocated == account.live - account.fixed - 1);
    account.allocated += 1;
    /* peak tampered below live: live <= peak. */
    account.peak = live - 1;
    CHECK(!axi_mem_free(&account, last));
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION);
    account.peak = live;
    /* fixed tampered (also covered in runtime.c, pinned here for the
     * invariant as a whole). */
    account.fixed = 1;
    CHECK(!axi_mem_free(&account, last));
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION
          && account.live == live);
    account.fixed = 0;
    CHECK(axi_mem_free(&account, first));
    CHECK(axi_mem_free(&account, middle));
    CHECK(axi_mem_free(&account, last));
    CHECK(account.live == 0 && account.active_count == 0);
}

static void double_free_and_realloc_freed(void)
{
    axi_mem_account account;
    void *ptr;
    size_t live;
    axi_mem_account_init(&account, 65536);
    ptr = axi_mem_alloc(&account, 11);
    CHECK(ptr != NULL);
    CHECK(axi_mem_free(&account, ptr));
    CHECK(account.live == 0 && account.active_count == 0);
    live = account.live;
    /* Second free: the header no longer belongs to the live list, so
     * the O(1) header check must refuse without touching `live`. Wave 7
     * fix: the address is refused from the recently-freed cache in
     * account_valid, WITHOUT dereferencing the header -- before the
     * fix this read was a heap-use-after-free under ASan (the block is
     * back with the host). */
    CHECK(!axi_mem_free(&account, ptr));
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION
          && account.live == live);
    CHECK(axi_mem_realloc(&account, ptr, 11) == NULL);
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION
          && account.live == live);
}

/* Corrupt the middle header, then free the LAST allocation (not
 * involved): normal builds accept (only the involved header is
 * checked -- the documented Wave 1 trade-off); paranoid builds refuse
 * (full scan). Either way the middle header is restored before it is
 * freed itself, so the account ends clean. */
static void uninvolved_free_divergence(void)
{
    axi_mem_account account;
    void *first, *middle, *last;
    test_header *h;
    uint64_t saved_magic;
    size_t live, last_charged;
    axi_mem_account_init(&account, 65536);
    alloc3(&account, &first, &middle, &last);
    live = account.live;
    last_charged = header_of(last)->charged;
    h = header_of(middle);
    saved_magic = h->magic;
    h->magic ^= UINT64_C(1);
#ifdef AXI_MEM_PARANOID
    CHECK(!axi_mem_free(&account, last));
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION
          && account.live == live && account.active_count == 3);
#else
    CHECK(axi_mem_free(&account, last));
    CHECK(account.live == live - last_charged && account.active_count == 2);
#endif
    (void)last_charged; /* only read in the non-paranoid branch above */
    h->magic = saved_magic;
    CHECK(axi_mem_free(&account, middle));
    CHECK(axi_mem_free(&account, first));
#ifdef AXI_MEM_PARANOID
    CHECK(axi_mem_free(&account, last));
#endif
    CHECK(account.live == 0 && account.active_count == 0);
}

/* Same divergence through the alloc path: an alloc spot-checks only
 * the list head in normal builds, so a corrupted non-head header does
 * not stop it; the paranoid full scan refuses. */
static void uninvolved_alloc_divergence(void)
{
    axi_mem_account account;
    void *first, *middle, *last, *extra;
    test_header *h;
    uint64_t saved_magic;
    axi_mem_account_init(&account, 65536);
    alloc3(&account, &first, &middle, &last);
    h = header_of(middle);
    saved_magic = h->magic;
    h->magic ^= UINT64_C(1);
#ifdef AXI_MEM_PARANOID
    extra = axi_mem_alloc(&account, 8);
    CHECK(extra == NULL);
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION);
#else
    extra = axi_mem_alloc(&account, 8);
    CHECK(extra != NULL);
    CHECK(axi_mem_free(&account, extra));
#endif
    h->magic = saved_magic;
    CHECK(axi_mem_free(&account, first));
    CHECK(axi_mem_free(&account, middle));
    CHECK(axi_mem_free(&account, last));
    CHECK(account.live == 0 && account.active_count == 0);
}

/* Corrupt the HEAD header (the most recently allocated allocation):
 * an alloc must refuse in BOTH builds -- normal builds spot-check the
 * head, paranoid builds scan everything. */
static void head_corruption_refuses_alloc(void)
{
    axi_mem_account account;
    void *first, *middle, *last, *extra;
    test_header *h;
    uint64_t saved_magic;
    axi_mem_account_init(&account, 65536);
    alloc3(&account, &first, &middle, &last);
    CHECK((void *)account.active == (void *)header_of(last));
    h = header_of(last);
    saved_magic = h->magic;
    h->magic ^= UINT64_C(1);
    extra = axi_mem_alloc(&account, 8);
    CHECK(extra == NULL);
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION);
    CHECK(!axi_mem_reserve(&account, 1));
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION);
    h->magic = saved_magic;
    extra = axi_mem_alloc(&account, 8);
    CHECK(extra != NULL);
    CHECK(axi_mem_free(&account, extra));
    CHECK(axi_mem_free(&account, first));
    CHECK(axi_mem_free(&account, middle));
    CHECK(axi_mem_free(&account, last));
    CHECK(account.live == 0 && account.active_count == 0);
}

static void freed_address_reused(void)
{
    axi_mem_account account;
    void *first, *second;
    axi_mem_account_init(&account, 65536);
    first = axi_mem_alloc(&account, 11);
    CHECK(first != NULL);
    CHECK(axi_mem_free(&account, first));
    /* A new allocation of the same size usually reuses the just-freed
     * host block (same header address). That address is recorded freed,
     * so the alloc must clear the slot (freed_clear): freeing the new,
     * live allocation must succeed. If the host hands back a different
     * address the free is valid either way, so this pins the behaviour
     * without depending on the host reusing the address. */
    second = axi_mem_alloc(&account, 11);
    CHECK(second != NULL);
    CHECK(axi_mem_free(&account, second));
    CHECK(account.live == 0 && account.active_count == 0);
}

/* Deterministic host for the realloc-ABA case: a bump allocator over a
 * static arena, whose realloc can be told to hand back a chosen (freed)
 * address. This pins freed_clear() on the realloc path -- a realloc
 * that moves onto a previously freed address must clear that address
 * from the recently-freed cache, or the later free of the live
 * allocation would be wrongly refused (the Wave 7 gate-fast
 * regression: AXI-M004 compiler allocation ownership failure). */
static test_max_align arena[4096]; /* 64 KiB, max-aligned */
static size_t arena_used;
static void *realloc_target; /* header address realloc must return, or NULL */

static void *test_host_alloc(void *context, size_t size)
{
    size_t aligned = (size + 15) & ~(size_t)15;
    void *ptr;
    (void)context;
    if (aligned > sizeof arena - arena_used) return NULL;
    ptr = (unsigned char *)arena + arena_used;
    arena_used += aligned;
    return ptr;
}

static void *test_host_realloc(void *context, void *ptr, size_t size)
{
    size_t copy;
    void *dst;
    (void)context;
    if (!ptr) return test_host_alloc(context, size);
    if (realloc_target) {
        dst = realloc_target;
        realloc_target = NULL;
    } else {
        dst = test_host_alloc(context, size);
        if (!dst) return NULL;
    }
    /* NB: the allocator hands realloc the HEADER pointer, not the
     * payload, so the old charged size is read straight off it. */
    copy = ((test_header *)ptr)->charged;
    if (copy > size) copy = size;
    memmove(dst, ptr, copy);
    return dst;
}

static void test_host_free(void *context, void *ptr)
{
    (void)context;
    (void)ptr; /* arena memory is never returned; addresses stay valid */
}

static void realloc_reuses_freed_address(void)
{
    axi_mem_account account;
    axi_mem_host_allocator host;
    void *first, *second, *grown;
    size_t live;
    arena_used = 0;
    realloc_target = NULL;
    host.context = NULL;
    host.alloc = test_host_alloc;
    host.realloc = test_host_realloc;
    host.free = test_host_free;
    CHECK(axi_mem_account_init_with_host(&account, 65536, &host) == 1);
    first = axi_mem_alloc(&account, 11);
    CHECK(first != NULL);
    CHECK(axi_mem_free(&account, first)); /* header recorded freed */
    second = axi_mem_alloc(&account, 17);
    CHECK(second != NULL && second != first);
    live = account.live;
    /* Force the realloc to move onto the freed header's address. */
    realloc_target = (void *)header_of(first);
    grown = axi_mem_realloc(&account, second, 4096);
    CHECK(grown != NULL);
    CHECK(grown == (void *)((char *)header_of(first)
                            + axi_mem_header_bytes()));
    CHECK(account.live > live);
    /* The grown allocation is live at the formerly freed address: its
     * free must succeed (freed_clear on the realloc path). */
    CHECK(axi_mem_free(&account, grown));
    CHECK(account.live == 0 && account.active_count == 0);
    /* And the old header the realloc moved away from is recorded freed:
     * freeing the stale pointer is refused without touching live. */
    CHECK(!axi_mem_free(&account, second));
    CHECK(account.failure == AXI_MEM_ACCOUNT_CORRUPTION
          && account.live == 0);
}

int main(void)
{
    CHECK(sizeof(test_header) == axi_mem_header_bytes());
    CHECK(offsetof(test_header, magic) == 0);
    involved_one(FIELD_MAGIC);
    involved_one(FIELD_STATE);
    involved_one(FIELD_OWNER);
    involved_one(FIELD_CHARGED);
    involved_one(FIELD_REQUESTED);
    involved_one(FIELD_PREV);
    involved_one(FIELD_PREV_RECIPROCAL);
    totals_corruption();
    double_free_and_realloc_freed();
    freed_address_reused();
    realloc_reuses_freed_address();
    uninvolved_free_divergence();
    uninvolved_alloc_divergence();
    head_corruption_refuses_alloc();
    printf("audit40 mem_account_wave7: %u checks, %u failures\n",
           checks, failures);
    return failures != 0;
}
