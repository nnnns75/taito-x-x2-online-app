/* Guest address space, VirtualAlloc-style regions and the guest heap. */
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#include "core.h"

u8 *x2_mem;

/* ---- region allocator (64 KiB granules) -------------------------------- */
#define NGRAN (X2_GUEST_SPACE / X2_GRANULE)
/* gran_owner[g] = first granule of the region covering g, or 0 if free.
 * granule 0 is never allocatable, so 0 is a safe "free" marker. */
static u32 gran_owner[NGRAN];
static u32 gran_count[NGRAN];  /* number of granules, valid at a region's first granule */
static pthread_mutex_t vm_lock = PTHREAD_MUTEX_INITIALIZER;

#ifdef _WIN32
static volatile LONG mem_released;
/* commits [addr, addr+size) of guest memory (whole 64 KiB granules); false when Windows refuses */
static bool mem_commit(u64 addr, u64 size) {
    u64 lo = addr & ~(u64)(X2_GRANULE - 1), hi = (addr + size + X2_GRANULE - 1) & ~(u64)(X2_GRANULE - 1);
    if (hi > X2_GUEST_SPACE + X2_GUEST_SLACK) hi = X2_GUEST_SPACE + X2_GUEST_SLACK;
    return hi <= lo || VirtualAlloc(x2_mem + lo, (SIZE_T)(hi - lo), MEM_COMMIT, PAGE_READWRITE) != NULL;
}
static LONG CALLBACK mem_on_fault(EXCEPTION_POINTERS *e) {
    EXCEPTION_RECORD *r = e->ExceptionRecord;
    if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->NumberParameters < 2 || !x2_mem || mem_released)
        return EXCEPTION_CONTINUE_SEARCH;
    u8 *a = (u8 *)r->ExceptionInformation[1];
    if (a < x2_mem + X2_VM_LOW || a >= x2_mem + X2_GUEST_SPACE + X2_GUEST_SLACK) return EXCEPTION_CONTINUE_SEARCH;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(a, &mi, sizeof mi) || mi.State != MEM_RESERVE) return EXCEPTION_CONTINUE_SEARCH;
    return mem_commit((u64)(a - x2_mem), 1) ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}
#endif

void x2_mem_init(void) {
    /* X2_MEM_BASE=<hex>: place guest memory at a fixed host address (debugging) */
    void *hint = getenv("X2_MEM_BASE") ? (void *)(uintptr_t)strtoull(getenv("X2_MEM_BASE"), NULL, 16) : NULL;
#ifdef _WIN32
    /* reserved only: committing all 4 GiB up front counts against the commit limit (RAM + page
     * file) and fails with error 1455 on PCs with little of either. Guest regions are committed
     * by x2_vm_alloc; any other page (thunks, slack, a read past a region) on first touch by
     * mem_on_fault. The null-page guard stays uncommitted, so it still faults. */
    void *p = VirtualAlloc(hint, (SIZE_T)X2_GUEST_SPACE + X2_GUEST_SLACK, MEM_RESERVE, PAGE_READWRITE);
    if (!p) x2_fatal("cannot reserve 4 GiB guest address space: error %lu", (unsigned long)GetLastError());
    x2_mem = p;
    AddVectoredExceptionHandler(1, mem_on_fault);
#else
    void *p = mmap(hint, X2_GUEST_SPACE + X2_GUEST_SLACK, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | (hint ? MAP_FIXED : 0), -1, 0);
    if (p == MAP_FAILED) x2_fatal("cannot reserve 4 GiB guest address space: %s", strerror(errno));
    x2_mem = p;
    /* null page guard: catch guest null dereferences as host faults */
    mprotect(x2_mem, X2_VM_LOW, PROT_NONE);
#endif
}

/* The pages go back to the system; the range stays reserved and inaccessible, so a guest
 * thread of the finished session faults (and is parked) instead of writing into memory
 * something else was given. */
void x2_mem_release(void) {
    if (!x2_mem) return;
#ifdef _WIN32
    InterlockedExchange(&mem_released, 1);
    VirtualFree(x2_mem, (SIZE_T)X2_GUEST_SPACE + X2_GUEST_SLACK, MEM_DECOMMIT);
#else
    if (mmap(x2_mem, X2_GUEST_SPACE + X2_GUEST_SLACK, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | MAP_FIXED, -1,
             0) == MAP_FAILED)
        x2_log("guest memory not released: %s", strerror(errno));
#endif
}

/* Million Arthur Arcana Blood is large-address-aware and needs more than 2 GB (std::bad_alloc
 * while creating its textures otherwise); every other game keeps Windows' 2 GB */
static u32 vm_high(void) {
    return x2_game && x2_game->id && !strcmp(x2_game->id, "arcanablood") ? 0xE0000000u : X2_VM_HIGH;
}

static bool range_free(u32 g, u32 n) {
    if (g == 0 || (u64)g + n > vm_high() / X2_GRANULE) return false;
    for (u32 i = 0; i < n; i++)
        if (gran_owner[g + i]) return false;
    return true;
}

u32 x2_vm_alloc(u32 addr, u32 size, const char *tag) {
    if (!size) return 0;
    u32 n = (u32)(((u64)size + X2_GRANULE - 1) / X2_GRANULE);
    pthread_mutex_lock(&vm_lock);
    u32 g = 0;
    if (addr) {
        g = addr / X2_GRANULE;
        if (!range_free(g, n)) g = 0;
    } else {
        /* first fit, starting above the low 16 MiB to keep small addresses rare */
        for (u32 s = 0x01000000u / X2_GRANULE; s + n <= vm_high() / X2_GRANULE; s++) {
            if (gran_owner[s]) {  /* skip to the last granule of this region */
                s = gran_owner[s] + gran_count[gran_owner[s]] - 1;
                continue;
            }
            if (range_free(s, n)) { g = s; break; }
        }
    }
    if (g) {
        for (u32 i = 0; i < n; i++) gran_owner[g + i] = g;
        gran_count[g] = n;
    }
    pthread_mutex_unlock(&vm_lock);
    if (!g) {
        x2_log("vm_alloc(%08x, %x, %s) failed", addr, size, tag ? tag : "");
        return 0;
    }
#ifdef _WIN32
    if (!mem_commit((u64)g * X2_GRANULE, (u64)n * X2_GRANULE))
        x2_fatal("not enough memory for %u MiB of guest memory (%s, Windows error %lu): close other programs or enlarge "
                 "the page file", (unsigned)((u64)n * X2_GRANULE >> 20), tag ? tag : "", (unsigned long)GetLastError());
#endif
    X2_TRACE("vm_alloc %08x+%x %s", g * X2_GRANULE, n * X2_GRANULE, tag ? tag : "");
    return g * X2_GRANULE;
}

bool x2_vm_free(u32 addr) {
    u32 g = addr / X2_GRANULE;
    pthread_mutex_lock(&vm_lock);
    bool ok = g && gran_owner[g] == g && addr % X2_GRANULE == 0;
    if (ok) {
        u32 n = gran_count[g];
        for (u32 i = 0; i < n; i++) gran_owner[g + i] = 0;
        gran_count[g] = 0;
        /* return pages to the host and make them read back as zero */
        madvise(X2P(g * X2_GRANULE), (size_t)n * X2_GRANULE, MADV_FREE);
        memset(X2P(g * X2_GRANULE), 0, (size_t)n * X2_GRANULE);
    }
    pthread_mutex_unlock(&vm_lock);
    return ok;
}

bool x2_vm_query(u32 addr, u32 *base, u32 *size) {
    u32 g = addr / X2_GRANULE;
    pthread_mutex_lock(&vm_lock);
    u32 o = gran_owner[g];
    if (o) {
        *base = o * X2_GRANULE;
        *size = gran_count[o] * X2_GRANULE;
    }
    pthread_mutex_unlock(&vm_lock);
    return o != 0;
}

/* ---- guest heap -------------------------------------------------------- *
 * Size-class allocator inside guest memory. Each block has an 8-byte header
 * {u32 requested_size; u32 class} directly before the 8-byte-aligned payload.
 * Classes are powers of two from 16 B to 256 KiB; larger blocks get their own
 * VM region (class 0xFFFFFFFF). One global lock: the game is not allocation-bound. */
#define HEAP_MIN_SHIFT 4
#define HEAP_MAX_SHIFT 18
#define HEAP_ARENA (4u << 20)
#define HEAP_LARGE 0xFFFFFFFFu

static pthread_mutex_t heap_lock = PTHREAD_MUTEX_INITIALIZER;
static u32 free_list[HEAP_MAX_SHIFT + 1];  /* guest addr of first free payload */
static u32 arena_cur, arena_end;
static u32 process_heap_handle;
static u32 heap_next = 0x00500000u; /* heap handles: opaque values, not addresses */

static u32 size_class(u32 n) {
    u32 s = HEAP_MIN_SHIFT;
    while (s <= HEAP_MAX_SHIFT && (1u << s) < n + 8) s++;
    return s;
}

u32 x2_heap_alloc(u32 heap, u32 size, bool zero) {
    (void)heap;
    u32 cls = size_class(size ? size : 1);
    u32 p;
    if (cls > HEAP_MAX_SHIFT) {
        u32 r = x2_vm_alloc(0, size + 16, "heap-large");
        if (!r) return 0;
        p = r + 16;
        WR32(p - 8, size);
        WR32(p - 4, HEAP_LARGE);
        return p;  /* fresh VM is already zero */
    }
    pthread_mutex_lock(&heap_lock);
    p = free_list[cls];
    if (p) {
        free_list[cls] = RD32(p);
    } else {
        u32 bsz = 1u << cls;
        if (arena_cur + bsz > arena_end) {
            u32 a = x2_vm_alloc(0, HEAP_ARENA, "heap-arena");
            if (!a) { pthread_mutex_unlock(&heap_lock); return 0; }
            arena_cur = a;
            arena_end = a + HEAP_ARENA;
        }
        p = arena_cur + 8;
        arena_cur += bsz;
    }
    WR32(p - 8, size);
    WR32(p - 4, cls);
    pthread_mutex_unlock(&heap_lock);
    if (zero) memset(X2P(p), 0, size);
    return p;
}

bool x2_heap_free(u32 heap, u32 p) {
    (void)heap;
    if (!p) return true;
    u32 cls = RD32(p - 4);
    if (cls == HEAP_LARGE) return x2_vm_free(p - 16);
    if (cls < HEAP_MIN_SHIFT || cls > HEAP_MAX_SHIFT) {
        x2_log("heap_free: bad block %08x (class %u)", p, cls);
        return false;
    }
    pthread_mutex_lock(&heap_lock);
    WR32(p, free_list[cls]);
    free_list[cls] = p;
    WR32(p - 4, 0xDEAD0000u | cls);  /* catch double frees */
    pthread_mutex_unlock(&heap_lock);
    return true;
}

u32 x2_heap_size(u32 heap, u32 p) {
    (void)heap;
    return p ? RD32(p - 8) : 0xFFFFFFFFu;
}

u32 x2_heap_realloc(u32 heap, u32 p, u32 size, bool zero) {
    if (!p) return x2_heap_alloc(heap, size, zero);
    u32 old = RD32(p - 8), cls = RD32(p - 4);
    u32 cap = cls == HEAP_LARGE ? old : (1u << cls) - 8;
    if (size <= cap && cls != HEAP_LARGE) {
        if (zero && size > old) memset(X2P(p + old), 0, size - old);
        WR32(p - 8, size);
        return p;
    }
    u32 n = x2_heap_alloc(heap, size, zero);
    if (!n) return 0;
    memcpy(X2P(n), X2P(p), old < size ? old : size);
    x2_heap_free(heap, p);
    return n;
}

u32 x2_heap_create(void) {
    pthread_mutex_lock(&heap_lock);
    u32 h = heap_next += 0x10;
    pthread_mutex_unlock(&heap_lock);
    return h;
}

u32 x2_process_heap(void) {
    if (!process_heap_handle) process_heap_handle = x2_heap_create();
    return process_heap_handle;
}

u32 x2_galloc(u32 size) { return x2_heap_alloc(x2_process_heap(), size, true); }

u32 x2_gstrdup(const char *s) {
    u32 n = (u32)strlen(s) + 1;
    u32 p = x2_galloc(n);
    memcpy(X2P(p), s, n);
    return p;
}

/* ---- save states ----------------------------------------------------------- *
 * The region map, the heap's lists and every allocated page (pages of zeros only as a flag). */
static const u8 zero_page[X2_PAGE];
static bool page_zero(u32 a) { return !memcmp(X2P(a), zero_page, X2_PAGE); }

void x2_mem_ss_save(X2SsBuf *b) {
    pthread_mutex_lock(&vm_lock);
    pthread_mutex_lock(&heap_lock);
    x2_ss_put(b, gran_owner, sizeof gran_owner);
    x2_ss_put(b, gran_count, sizeof gran_count);
    x2_ss_put(b, free_list, sizeof free_list);
    X2_SS_PUT(b, arena_cur);
    X2_SS_PUT(b, arena_end);
    X2_SS_PUT(b, process_heap_handle);
    X2_SS_PUT(b, heap_next);
    for (u32 g = 1; g < NGRAN; g++) {
        if (gran_owner[g] != g) continue;
        for (u32 a = g * X2_GRANULE, end = a + gran_count[g] * X2_GRANULE; a < end; a += X2_PAGE) {
            u8 flag = !page_zero(a);
            X2_SS_PUT(b, flag);
            if (flag) x2_ss_put(b, X2P(a), X2_PAGE);
        }
    }
    pthread_mutex_unlock(&heap_lock);
    pthread_mutex_unlock(&vm_lock);
}

/* what the memory part takes now: a flag per allocated page, and the pages that are not zero
 * (most of the address space games allocate is never written) */
size_t x2_mem_ss_bound(void) {
    size_t n = sizeof gran_owner + sizeof gran_count + sizeof free_list + 64;
    pthread_mutex_lock(&vm_lock);
    for (u32 g = 1; g < NGRAN; g++)
        if (gran_owner[g])
            for (u32 a = g * X2_GRANULE, end = a + X2_GRANULE; a < end; a += X2_PAGE)
                n += 1 + (page_zero(a) ? 0 : X2_PAGE);
    pthread_mutex_unlock(&vm_lock);
    return n;
}

bool x2_mem_ss_load(X2SsBuf *b) {
    static u32 owner[NGRAN], count[NGRAN];
    pthread_mutex_lock(&vm_lock);
    pthread_mutex_lock(&heap_lock);
    x2_ss_get(b, owner, sizeof owner);
    x2_ss_get(b, count, sizeof count);
    x2_ss_get(b, free_list, sizeof free_list);
    X2_SS_GET(b, arena_cur);
    X2_SS_GET(b, arena_end);
    X2_SS_GET(b, process_heap_handle);
    X2_SS_GET(b, heap_next);
    bool ok = !b->bad;
    if (ok) {
        /* regions allocated since the state was taken: back to zero */
        for (u32 g = 1; g < NGRAN; g++)
            if (gran_owner[g] == g && owner[g] != g) {
                size_t n = (size_t)gran_count[g] * X2_GRANULE;
                madvise(X2P(g * X2_GRANULE), n, MADV_FREE);
                memset(X2P(g * X2_GRANULE), 0, n);
            }
        memcpy(gran_owner, owner, sizeof owner);
        memcpy(gran_count, count, sizeof count);
        for (u32 g = 1; g < NGRAN && ok; g++) {
            if (gran_owner[g] != g) continue;
            for (u32 a = g * X2_GRANULE, end = a + gran_count[g] * X2_GRANULE; a < end && ok; a += X2_PAGE) {
                u8 flag = 0;
                ok = X2_SS_GET(b, flag);
                if (flag)
                    ok = ok && x2_ss_get(b, X2P(a), X2_PAGE);
                else if (!page_zero(a))
                    memset(X2P(a), 0, X2_PAGE);
            }
        }
    }
    pthread_mutex_unlock(&heap_lock);
    pthread_mutex_unlock(&vm_lock);
    return ok;
}
