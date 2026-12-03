/* axial - isolated explicit memory accounting protocol v1.
 * SPDX-License-Identifier: LicenseRef-SPL-1.0
 */
#include "axi_mem_account.h"
#include "axi_alloc.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define AXI_MEM_HEADER_MAGIC UINT64_C(0x4158494d454d7631)
#define AXI_MEM_HEADER_FREED UINT64_C(0x4158494d46524545)
#define AXI_MEM_STATE_LIVE  UINT32_C(0x4c495645)
#define AXI_MEM_STATE_FREED UINT32_C(0x46524545)

/* C99 has no max_align_t. A union of every standard scalar alignment class
 * gives the malloc-compatible alignment required for ordinary C99 objects. */
typedef union axi_mem_max_align {
    long double long_double_value;
    long long long_long_value;
    void *object_pointer;
    void (*function_pointer)(void);
} axi_mem_max_align;

struct axi_mem_allocation_header {
    uint64_t magic;
    uint32_t state;
    axi_mem_account *owner;
    size_t charged;
    size_t requested;
    struct axi_mem_allocation_header *previous;
    struct axi_mem_allocation_header *next;
    axi_mem_max_align alignment;
};

static void *default_alloc(void *context, size_t size)
{
    (void)context;
    return axi_malloc(size); /* INV-309 / AXI-INV-096 */
}

static void *default_realloc(void *context, void *ptr, size_t size)
{
    (void)context;
    return axi_realloc(ptr, size); /* INV-309 / AXI-INV-096 */
}

static void default_free(void *context, void *ptr)
{
    (void)context;
    free(ptr);
}

static void clear_failure(axi_mem_account *account)
{
    account->failure = AXI_MEM_FAILURE_NONE;
    account->failed_request = 0;
}

static void fail(axi_mem_account *account, axi_mem_failure_cause cause,
                 size_t request)
{
    account->failure = cause;
    account->failed_request = request;
    if (account->denied_failure == AXI_MEM_FAILURE_NONE) {
        account->denied_failure = cause;
        account->denied_request = request;
    }
}

static void initialize(axi_mem_account *account, size_t limit,
                       const axi_mem_host_allocator *host)
{
    /* INV-507 / AXI-INV-157: every account owns one explicit host and scope. */
    account->limit = limit;
    account->live = 0;
    account->peak = 0;
    account->fixed = 0;
    account->allocated = 0;
    account->failure = AXI_MEM_FAILURE_NONE;
    account->failed_request = 0;
    account->denied_failure = AXI_MEM_FAILURE_NONE;
    account->denied_request = 0;
    account->host = *host;
    account->active = NULL;
    account->active_count = 0;
    memset(account->recently_freed, 0, sizeof account->recently_freed);
    account->reservation_context = NULL;
    account->reserve_external = NULL;
    account->release_external = NULL;
}

void axi_mem_account_init(axi_mem_account *account, size_t limit)
{
    axi_mem_host_allocator host;
    if (!account) return;
    host.context = NULL;
    host.alloc = default_alloc;
    host.realloc = default_realloc;
    host.free = default_free;
    initialize(account, limit, &host);
}

int axi_mem_account_init_with_host(axi_mem_account *account, size_t limit,
                                   const axi_mem_host_allocator *host)
{
    if (!account) return 0;
    if (!host || !host->alloc || !host->realloc || !host->free) {
        axi_mem_account_init(account, limit);
        fail(account, AXI_MEM_ACCOUNT_CORRUPTION, 0);
        return 0;
    }
    initialize(account, limit, host);
    return 1;
}

size_t axi_mem_header_bytes(void)
{
    return sizeof(struct axi_mem_allocation_header);
}

int axi_mem_charge_size(size_t payload_size, size_t *charged_size)
{
    if (!charged_size || payload_size > (size_t)-1 - axi_mem_header_bytes())
        return 0;
    *charged_size = axi_mem_header_bytes() + payload_size;
    return 1;
}

static int header_valid(const struct axi_mem_allocation_header *header,
                        const axi_mem_account *account)
{
    size_t expected;
    return header->magic == AXI_MEM_HEADER_MAGIC
        && header->state == AXI_MEM_STATE_LIVE
        && header->owner == account
        && axi_mem_charge_size(header->requested, &expected)
        && header->charged == expected;
}

/* Recently freed headers, direct-mapped by address. A freed block is
 * back with the host, so reading its header to validate it would be a
 * use-after-free (ASan reports the read, and a block reused by the host
 * could even pass header_valid by chance). A free/realloc of an address
 * recorded here is therefore refused without dereferencing the header.
 * The cache is direct-mapped with one pointer compare per validation,
 * so it costs nothing measurable on the alloc/free path; it is a
 * mitigation, not a guarantee: a freed header evicted from its slot by
 * another freed header, a header freed through a different account, or
 * a forged pointer into unmapped memory still reaches header_valid and
 * is dereferenced, exactly the residual Wave 1 documented for forged
 * pointers. The cache can never wrongly refuse a live allocation: an
 * alloc clears the slot its new header lands in (freed_clear), so a
 * reused address stops looking freed the moment it is live again. */
static unsigned freed_slot(const void *header)
{
    return (unsigned)(((uintptr_t)header >> 4)
                      & (AXI_MEM_FREED_SLOTS - 1));
}

static void freed_record(axi_mem_account *account,
                         struct axi_mem_allocation_header *header)
{
    account->recently_freed[freed_slot(header)] = header;
}

static void freed_clear(axi_mem_account *account,
                        struct axi_mem_allocation_header *header)
{
    unsigned slot = freed_slot(header);
    if (account->recently_freed[slot] == header)
        account->recently_freed[slot] = NULL;
}

/* The payload of a live allocation always starts one header past a header,
 * so it is aligned to the header alignment. Probing the header of an
 * arbitrary pointer is only safe after these two cheap rejections: a
 * pointer below the header size cannot own a header, and a misaligned
 * pointer cannot be a payload (this rejects the `(void *)1` and `ptr + 1`
 * cases without dereferencing them). A forged but aligned pointer into
 * mapped memory still fails header_valid below; a pointer into unmapped
 * memory is outside what this allocator can reject without a scan, as
 * before in axi_compile_free. */
#ifndef AXI_MEM_PARANOID
struct axi_mem_align_probe {
    char first;
    axi_mem_max_align aligned;
};

static int candidate_header(const axi_mem_account *account, const void *ptr,
                            struct axi_mem_allocation_header **header)
{
    uintptr_t address;
    if (!ptr) return 0;
    address = (uintptr_t)ptr;
    if (address < sizeof(struct axi_mem_allocation_header)) return 0;
    if (address % offsetof(struct axi_mem_align_probe, aligned) != 0)
        return 0;
    *header = (struct axi_mem_allocation_header *)
        ((const char *)ptr - sizeof(struct axi_mem_allocation_header));
    /* Refuse a recently freed header without reading it (see above). */
    if (account->recently_freed[freed_slot(*header)] == *header) return 0;
    return 1;
}
#endif /* AXI_MEM_PARANOID */

/* O(1) account invariants. live/peak/active_count/allocated are all kept
 * incremental by every mutator, so these checks replace the old
 * re-derivation of the live total from the list:
 *   live == fixed + allocated (allocated sums charged over live headers)
 *   live <= peak, live <= limit, fixed <= live
 *   active_count <= allocated / header_bytes (each header charges >= itself)
 *   active == NULL iff active_count == 0
 * A tampered `fixed` (the old total-check case) still fails here because
 * live no longer equals fixed + allocated. */
static int account_invariants_ok(const axi_mem_account *account)
{
    if (!account || !account->host.alloc || !account->host.realloc
            || !account->host.free)
        return 0;
    if (account->live > account->peak || account->live > account->limit)
        return 0;
    if (account->fixed > account->live) return 0;
    if (account->allocated > account->live
            || account->fixed != account->live - account->allocated)
        return 0;
    if (account->active_count > account->allocated / axi_mem_header_bytes())
        return 0;
    if ((account->active == NULL) != (account->active_count == 0))
        return 0;
    return 1;
}

/* The involved header must be a member of the live list: its neighbours'
 * reciprocal links must point back at it, and a header with no predecessor
 * must be the list head. This is O(1) and preserves the old scan's
 * membership guarantee for the pointer being freed/reallocated. */
#ifndef AXI_MEM_PARANOID
static int header_in_list(const axi_mem_account *account,
                          const struct axi_mem_allocation_header *header)
{
    if (header->previous) {
        if (header->previous->next != header) return 0;
    } else if (account->active != header) {
        return 0;
    }
    if (header->next && header->next->previous != header) return 0;
    return 1;
}
#endif /* AXI_MEM_PARANOID */

#ifdef AXI_MEM_PARANOID
/* Full-list audit, kept only for debug/gate builds (compile with
 * -DAXI_MEM_PARANOID). It re-validates every live header, the list
 * linkage and the live total, exactly as the old hot-path validation did.
 * It is never on the hot path: the O(1) validation below is the only
 * check in normal builds, so a corrupted header that is not involved in
 * the current operation is caught here in paranoid builds but not in
 * production builds. The incremental `allocated` counter keeps the
 * common total-corruption cases (e.g. tampered `fixed`/`live`) caught
 * in O(1) as well. */
static int account_audit_full(const axi_mem_account *account, const void *ptr,
                              struct axi_mem_allocation_header **found)
{
    const struct axi_mem_allocation_header *header;
    const struct axi_mem_allocation_header *previous = NULL;
    struct axi_mem_allocation_header *candidate = NULL;
    size_t total = 0;
    size_t i;

    if (!account_invariants_ok(account)) return 0;
    header = account->active;
    for (i = 0; i < account->active_count; i++) {
        size_t before = total;
        if (!header || !header_valid(header, account)
                || header->previous != previous)
            return 0;
        total += header->charged;
        if (total < before) return 0;
        if ((const void *)(header + 1) == ptr)
            candidate = (struct axi_mem_allocation_header *)header;
        previous = header;
        header = header->next;
    }
    if (header || account->fixed > (size_t)-1 - total
            || total + account->fixed != account->live) return 0;
    /* Do not stop at a matching pointer: every header and the total must
     * still validate. Publish the match only after the complete scan. */
    if (found) *found = candidate;
    return 1;
}
#endif /* AXI_MEM_PARANOID */

/* O(1) validation of one operation. Only the header of the pointer
 * involved (free/realloc) is dereferenced; operations without a pointer
 * (alloc/reserve/release) spot-check the list head, which is also O(1).
 * The involved header's magic/state/owner/charged are still fully
 * validated by header_valid, exactly as before. */
static int account_valid(const axi_mem_account *account, const void *ptr,
                         struct axi_mem_allocation_header **found)
{
#ifdef AXI_MEM_PARANOID
    return account_audit_full(account, ptr, found);
#else
    struct axi_mem_allocation_header *header = NULL;

    if (found) *found = NULL;
    if (!account_invariants_ok(account)) return 0;
    if (!ptr) {
        if (account->active
                && (!header_valid(account->active, account)
                    || account->active->previous != NULL))
            return 0;
        return 1;
    }
    if (!candidate_header(account, ptr, &header)) return 0;
    if (!header_valid(header, account)) return 0;
    if (!header_in_list(account, header)) return 0;
    if (found) *found = header;
    return 1;
#endif
}

static int begin_operation_find(axi_mem_account *account, const void *ptr,
                                 struct axi_mem_allocation_header **found)
{
    if (found) *found = NULL;
    if (!account) return 0;
    clear_failure(account);
    if (!account_valid(account, ptr, found)) {
        fail(account, AXI_MEM_ACCOUNT_CORRUPTION, 0);
        return 0;
    }
    return 1;
}

static int begin_operation(axi_mem_account *account)
{
    return begin_operation_find(account, NULL, NULL);
}

static void *payload(struct axi_mem_allocation_header *header)
{
    return (void *)(header + 1);
}

int axi_mem_reserve(axi_mem_account *account, size_t size)
{
    if (!begin_operation(account)) return 0;
    if (size > account->limit - account->live) {
        fail(account, AXI_MEM_QUOTA_EXCEEDED, size);
        return 0;
    }
    if (size > (size_t)-1 - account->fixed) {
        fail(account, AXI_MEM_SIZE_OVERFLOW, size);
        return 0;
    }
    if (account->reserve_external
            && !account->reserve_external(account->reservation_context, size)) {
        fail(account, AXI_MEM_QUOTA_EXCEEDED, size);
        return 0;
    }
    account->fixed += size;
    account->live += size;
    if (account->live > account->peak) account->peak = account->live;
    return 1;
}

int axi_mem_release(axi_mem_account *account, size_t size)
{
    if (!begin_operation(account)) return 0;
    if (size > account->fixed) {
        fail(account, AXI_MEM_ACCOUNT_CORRUPTION, size);
        return 0;
    }
    if (account->release_external
            && !account->release_external(account->reservation_context, size)) {
        fail(account, AXI_MEM_ACCOUNT_CORRUPTION, size);
        return 0;
    }
    account->fixed -= size;
    account->live -= size;
    return 1;
}

static void link_first(axi_mem_account *account,
                       struct axi_mem_allocation_header *header)
{
    header->previous = NULL;
    header->next = account->active;
    if (account->active) account->active->previous = header;
    account->active = header;
    account->active_count++;
}

static void replace_link(axi_mem_account *account,
                         struct axi_mem_allocation_header *new_header,
                         struct axi_mem_allocation_header *previous,
                         struct axi_mem_allocation_header *next)
{
    if (previous) previous->next = new_header;
    else account->active = new_header;
    if (next) next->previous = new_header;
    new_header->previous = previous;
    new_header->next = next;
}

static void unlink_header(axi_mem_account *account,
                          struct axi_mem_allocation_header *header)
{
    if (header->previous) header->previous->next = header->next;
    else account->active = header->next;
    if (header->next) header->next->previous = header->previous;
    account->active_count--;
}

void *axi_mem_alloc(axi_mem_account *account, size_t size)
{
    struct axi_mem_allocation_header *header;
    size_t charged;

    if (!begin_operation(account)) return NULL;
    if (!axi_mem_charge_size(size, &charged)) {
        fail(account, AXI_MEM_SIZE_OVERFLOW, size);
        return NULL;
    }
    if (charged > account->limit - account->live) {
        fail(account, AXI_MEM_QUOTA_EXCEEDED, charged);
        return NULL;
    }

    account->live += charged;
    header = (struct axi_mem_allocation_header *)
        account->host.alloc(account->host.context, charged);
    if (!header) {
        account->live -= charged;
        fail(account, AXI_MEM_HOST_OUT_OF_MEMORY, charged);
        return NULL;
    }
    header->magic = AXI_MEM_HEADER_MAGIC;
    header->state = AXI_MEM_STATE_LIVE;
    header->owner = account;
    header->charged = charged;
    header->requested = size;
    /* The host may have reused an address freed through this account;
     * from here on the header is live again, never freed. */
    freed_clear(account, header);
    link_first(account, header);
    account->allocated += charged;
    if (account->live > account->peak) account->peak = account->live;
    return payload(header);
}

void *axi_mem_calloc(axi_mem_account *account, size_t count, size_t size)
{
    size_t total;
    void *ptr;

    if (count != 0 && size > (size_t)-1 / count) {
        if (account) {
            if (!begin_operation(account)) return NULL;
            fail(account, AXI_MEM_SIZE_OVERFLOW, (size_t)-1);
        }
        return NULL;
    }
    total = count * size;
    ptr = axi_mem_alloc(account, total);
    if (ptr) memset(ptr, 0, total);
    return ptr;
}

void *axi_mem_realloc(axi_mem_account *account, void *ptr, size_t size)
{
    struct axi_mem_allocation_header *header;
    struct axi_mem_allocation_header *resized;
    struct axi_mem_allocation_header *previous;
    struct axi_mem_allocation_header *next;
    size_t old_charged;
    size_t new_charged;
    size_t growth;

    if (!ptr) return axi_mem_alloc(account, size);
    if (!begin_operation_find(account, ptr, &header)) return NULL;
    if (!header) {
        fail(account, AXI_MEM_ACCOUNT_CORRUPTION, 0);
        return NULL;
    }
    if (!axi_mem_charge_size(size, &new_charged)) {
        fail(account, AXI_MEM_SIZE_OVERFLOW, size);
        return NULL;
    }
    old_charged = header->charged;
    if (new_charged == old_charged) return ptr;

    if (new_charged > old_charged) {
        growth = new_charged - old_charged;
        if (growth > account->limit - account->live) {
            fail(account, AXI_MEM_QUOTA_EXCEEDED, new_charged);
            return NULL;
        }
        account->live += growth;
    }

    previous = header->previous;
    next = header->next;
    resized = (struct axi_mem_allocation_header *)account->host.realloc(
        account->host.context, header, new_charged);
    if (!resized) {
        if (new_charged > old_charged)
            account->live -= new_charged - old_charged;
        fail(account, AXI_MEM_HOST_OUT_OF_MEMORY, new_charged);
        return NULL;
    }

    replace_link(account, resized, previous, next);
    if (resized != header)
        freed_record(account, header); /* host realloc freed the old block */
    /* The resized header is live again -- including when the host handed
     * back an address freed through this account before, which must stop
     * looking freed (same ABA clear as in axi_mem_alloc). */
    freed_clear(account, resized);
    resized->magic = AXI_MEM_HEADER_MAGIC;
    resized->state = AXI_MEM_STATE_LIVE;
    resized->owner = account;
    resized->charged = new_charged;
    resized->requested = size;
    if (new_charged < old_charged) {
        account->live -= old_charged - new_charged;
        account->allocated -= old_charged - new_charged;
    } else if (new_charged > old_charged) {
        account->allocated += new_charged - old_charged;
    }
    if (account->live > account->peak) account->peak = account->live;
    return payload(resized);
}

int axi_mem_free(axi_mem_account *account, void *ptr)
{
    struct axi_mem_allocation_header *header;
    size_t charged;

    if (!begin_operation_find(account, ptr, &header)) return 0;
    if (!ptr) return 1;
    if (!header) {
        fail(account, AXI_MEM_ACCOUNT_CORRUPTION, 0);
        return 0;
    }
    charged = header->charged;
    unlink_header(account, header);
    account->live -= charged;
    account->allocated -= charged;
    header->magic = AXI_MEM_HEADER_FREED;
    header->state = AXI_MEM_STATE_FREED;
    header->owner = NULL;
    header->charged = 0;
    header->requested = 0;
    header->previous = NULL;
    header->next = NULL;
    freed_record(account, header);
    account->host.free(account->host.context, header);
    return 1;
}
