/* kernel32: threads, critical sections, events, mutexes, semaphores, waits,
 * interlocked operations and TLS slots.
 *
 * All waitable objects share one lock. A blocked thread waits on its own
 * condition variable, listed with the handles it waits for; a state change
 * wakes the threads waiting on that object, which re-check their objects. */
#include <errno.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../core.h"

static pthread_mutex_t sync_lock = PTHREAD_MUTEX_INITIALIZER;

/* Blocked threads, each on its own condition variable with the handles it waits for: a
 * state change wakes only the threads waiting on that object. (With one condition variable
 * for every wait, each SetEvent woke every waiting thread: KOF XIII Climax's 13 job threads
 * spent most of a core each waking up to find nothing for them, and its fights ran at
 * ~50 fps on the tablet.) */
struct Event;
typedef struct Waiter {
    struct Waiter *next, *prev;
    const u32 *hs;
    u32 n;
    pthread_cond_t *cv;
    struct Event **ev; /* x2_sched_ready: the events and their pulse counts when the wait began */
    const u32 *seen;
    bool all;
} Waiter;
static Waiter *waiters; /* under sync_lock */
static void wake_all(void);
static void wake(u32 handle) {
    static int all = -1; /* X2_WAKE_ALL=1: every change wakes every waiter, as before (A/B) */
    if (all < 0) all = getenv("X2_WAKE_ALL") != NULL;
    if (all) {
        wake_all();
        return;
    }
    for (Waiter *w = waiters; w; w = w->next)
        for (u32 i = 0; i < w->n; i++)
            if (w->hs[i] == handle) {
                pthread_cond_signal(w->cv);
                break;
            }
}
static void wake_all(void) {
    for (Waiter *w = waiters; w; w = w->next) pthread_cond_signal(w->cv);
}

typedef struct Event {
    bool manual, signaled;
    u32 pulses;  /* PulseEvent count (manual-reset): releases the threads waiting at that moment */
    u32 waiters; /* threads blocked on it (PulseEvent on an auto-reset event frees one, if any) */
} Event;
typedef struct {
    u32 owner;  /* thread id, 0 = free */
    u32 count;
} Mutex;
typedef struct {
    s32 count, max;
} Semaphore;

#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 0x102
#define WAIT_FAILED 0xFFFFFFFFu
#define INFINITE 0xFFFFFFFFu

static void free_obj(X2Handle *h) { free(h->obj); }

/* ---- critical sections --------------------------------------------------- *
 * The guest CRITICAL_SECTION (24 bytes) stores our host mutex index in
 * LockSemaphore (+0x10) with a tag in SpinCount (+0x14). */
#define CS_TAG 0x58324353u /* 'X2CS' */
#define MAX_CS 4096
static pthread_mutex_t cs_mutex[MAX_CS];
static u32 ncs;
static u32 cs_free[MAX_CS], ncs_free; /* indices released by DeleteCriticalSection */
static pthread_mutex_t cs_alloc_lock = PTHREAD_MUTEX_INITIALIZER;

static pthread_mutex_t *cs_get(u32 cs) {
    if (RD32(cs + 0x14) != CS_TAG) {
        pthread_mutex_lock(&cs_alloc_lock);
        if (RD32(cs + 0x14) != CS_TAG) {  /* lazily initialize zeroed sections */
            u32 idx;
            if (ncs_free) {
                idx = cs_free[--ncs_free];
            } else {
                if (ncs >= MAX_CS) x2_fatal("out of critical sections");
                idx = ncs++;
                pthread_mutexattr_t a;
                pthread_mutexattr_init(&a);
                pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
                pthread_mutex_init(&cs_mutex[idx], &a);
                pthread_mutexattr_destroy(&a);
            }
            WR32(cs + 0x10, idx);
            WR32(cs + 0x14, CS_TAG);
        }
        pthread_mutex_unlock(&cs_alloc_lock);
    }
    return &cs_mutex[RD32(cs + 0x10)];
}

static void InitializeCriticalSection(X2Cpu *c) {
    u32 cs = ARG(0);
    memset(X2P(cs), 0, 24);
    WR32(cs + 4, 0xFFFFFFFFu);  /* LockCount */
    cs_get(cs);
}
/* games create and delete sections on the stack in loops: recycle the host mutex */
static void DeleteCriticalSection(X2Cpu *c) {
    u32 cs = ARG(0);
    pthread_mutex_lock(&cs_alloc_lock);
    u32 idx = RD32(cs + 0x10);
    if (RD32(cs + 0x14) == CS_TAG && idx < ncs && ncs_free < MAX_CS) {
        cs_free[ncs_free++] = idx;
        WR32(cs + 0x14, 0);
    }
    pthread_mutex_unlock(&cs_alloc_lock);
}
/* X2_CSPROF=1: log the critical sections threads wait on longest (every 5 s) */
static int csprof = -1;
static struct { u32 cs, caller, owner, waiter, n, owner_start; u64 ns, max; const char *act[4]; u32 actn[4]; } csp[64];
static pthread_mutex_t csp_lock = PTHREAD_MUTEX_INITIALIZER;
static void csprof_wait(X2Cpu *c, u32 cs, pthread_mutex_t *m) {
    u32 owner = RD32(cs + 0x0C), caller = RD32(c->esp), ostart = 0;
    extern const char *x2_thread_activity(u32 id, u32 *start);
    const char *act = x2_thread_activity(owner, &ostart); /* what the holder is doing now */
    u64 t0 = x2_time_ns();
    pthread_mutex_lock(m);
    u64 dt = x2_time_ns() - t0;
    static u64 last;
    pthread_mutex_lock(&csp_lock);
    int i = 0;
    while (i < 64 && csp[i].n && !(csp[i].cs == cs && csp[i].caller == caller)) i++;
    if (i < 64) {
        csp[i].cs = cs; csp[i].caller = caller; csp[i].owner = owner; csp[i].waiter = x2_self->id;
        csp[i].n++; csp[i].ns += dt; csp[i].owner_start = ostart;
        for (int a = 0; a < 4; a++)
            if (!csp[i].act[a] || csp[i].act[a] == act) { csp[i].act[a] = act; csp[i].actn[a]++; break; }
        if (dt > csp[i].max) csp[i].max = dt;
    }
    u64 now = x2_time_ns();
    if (now - last > 5000000000ull) {
        last = now;
        for (int k = 0; k < 6; k++) {
            int b = -1;
            for (int j = 0; j < 64; j++)
                if (csp[j].n && (b < 0 || csp[j].ns > csp[b].ns)) b = j;
            if (b < 0) break;
            x2_log("csprof: cs %08x from %08x thread %u waited %u times %.2f ms (max %.2f), owner %u (start %08x) in %s:%u %s:%u %s:%u",
                   csp[b].cs, csp[b].caller, csp[b].waiter, csp[b].n, csp[b].ns / 1e6, csp[b].max / 1e6, csp[b].owner,
                   csp[b].owner_start, csp[b].act[0] ? csp[b].act[0] : "-", csp[b].actn[0], csp[b].act[1] ? csp[b].act[1] : "-",
                   csp[b].actn[1], csp[b].act[2] ? csp[b].act[2] : "-", csp[b].actn[2]);
            csp[b].n = 0;
        }
        memset(csp, 0, sizeof csp);
    }
    pthread_mutex_unlock(&csp_lock);
}
static void EnterCriticalSection(X2Cpu *c) {
    u32 cs = ARG(0);
    pthread_mutex_t *m = cs_get(cs);
    if (csprof < 0) csprof = getenv("X2_CSPROF") != NULL;
    if (pthread_mutex_trylock(m)) { /* contended */
        X2Thread *st = x2_self;
        st->sched_cs = cs;
        st->sched_kind = 2;
        x2_sched(st, X2_SCHED_WAIT);
        x2_ss_cs_blocking(cs);
        if (csprof)
            csprof_wait(c, cs, m);
        else
            pthread_mutex_lock(m);
        x2_ss_cs_acquired();
        st->sched_kind = 0;
        x2_sched(st, X2_SCHED_GO);
    }
    WR32(cs + 0x0C, x2_self->id);  /* OwningThread, some code peeks at it */
    WR32(cs + 0x08, RD32(cs + 0x08) + 1);
    X2Thread *t = x2_self; /* save states: the sections each thread holds */
    if (t->ss_cs < 16) t->ss_held[t->ss_cs] = cs;
    t->ss_cs++;
}
static void LeaveCriticalSection(X2Cpu *c) {
    u32 cs = ARG(0);
    u32 rc = RD32(cs + 0x08);
    if (rc) WR32(cs + 0x08, rc - 1);
    if (rc <= 1) WR32(cs + 0x0C, 0);
    pthread_mutex_unlock(cs_get(cs));
    X2Thread *t = x2_self;
    if (t->ss_cs > 0) { /* take this section's latest entry out of the list */
        int n = t->ss_cs < 16 ? t->ss_cs : 16, k = n - 1;
        while (k >= 0 && t->ss_held[k] != cs) k--;
        if (k >= 0) memmove(&t->ss_held[k], &t->ss_held[k + 1], sizeof(u32) * (size_t)(n - 1 - k));
        t->ss_cs--;
    }
}

/* ---- events / mutexes / semaphores --------------------------------------- */
static u32 new_event(bool manual, bool initial) {
    Event *e = calloc(1, sizeof *e);
    e->manual = manual;
    e->signaled = initial;
    return x2_handle_new(H_EVENT, e, free_obj);
}
static void CreateEventA(X2Cpu *c) { RET(new_event(ARG(1) != 0, ARG(2) != 0)); }
static void CreateEventW(X2Cpu *c) { RET(new_event(ARG(1) != 0, ARG(2) != 0)); }

static void set_event(X2Cpu *c, bool v) {
    X2Handle *h = x2_handle_get(ARG(0), H_EVENT);
    if (!h) { RET(0); return; }
    pthread_mutex_lock(&sync_lock);
    ((Event *)h->obj)->signaled = v;
    if (v) wake(ARG(0));
    pthread_mutex_unlock(&sync_lock);
    RET(1);
}
static void SetEvent(X2Cpu *c) { set_event(c, true); }

u32 x2_create_event(bool manual, bool initial) { return new_event(manual, initial); }

bool x2_event_reset(u32 handle) {
    X2Handle *h = x2_handle_get(handle, H_EVENT);
    if (!h) return false;
    pthread_mutex_lock(&sync_lock);
    ((Event *)h->obj)->signaled = false;
    pthread_mutex_unlock(&sync_lock);
    return true;
}

/* host-side SetEvent, e.g. for DirectSound position notifications */
bool x2_event_set(u32 handle) {
    X2Handle *h = x2_handle_get(handle, H_EVENT);
    if (!h) return false;
    pthread_mutex_lock(&sync_lock);
    ((Event *)h->obj)->signaled = true;
    wake(handle);
    pthread_mutex_unlock(&sync_lock);
    return true;
}
static void ResetEvent(X2Cpu *c) { set_event(c, false); }
/* Release the threads waiting right now and leave the event reset: every
 * waiter of a manual-reset event, one waiter of an auto-reset event. Waiters
 * compare the pulse count with the one they started with, so a woken thread
 * that gets the lock late still sees its pulse (KOF '98 UM's sound threads
 * wait for the pulses of a 16 ms timer; setting and resetting the event
 * starved them). */
static void PulseEvent(X2Cpu *c) {
    X2Handle *h = x2_handle_get(ARG(0), H_EVENT);
    if (!h) { RET(0); return; }
    Event *e = h->obj;
    pthread_mutex_lock(&sync_lock);
    if (e->manual) {
        e->pulses++;
        e->signaled = false;
    } else {
        e->signaled = e->waiters > 0; /* the first waiter to look takes it */
    }
    wake(ARG(0));
    pthread_mutex_unlock(&sync_lock);
    RET(1);
}

static void CreateMutexA(X2Cpu *c) {
    Mutex *m = calloc(1, sizeof *m);
    if (ARG(1)) {
        m->owner = x2_self->id;
        m->count = 1;
    }
    RET(x2_handle_new(H_MUTEX, m, free_obj));
}
static void CreateMutexW(X2Cpu *c) { CreateMutexA(c); } /* names are not shared: one process */
static void ReleaseMutex(X2Cpu *c) {
    X2Handle *h = x2_handle_get(ARG(0), H_MUTEX);
    if (!h) { RET(0); return; }
    Mutex *m = h->obj;
    pthread_mutex_lock(&sync_lock);
    bool ok = m->owner == x2_self->id;
    if (ok && --m->count == 0) m->owner = 0;
    wake(ARG(0));
    pthread_mutex_unlock(&sync_lock);
    RET(ok);
}
static void CreateSemaphoreA(X2Cpu *c) {
    Semaphore *s = calloc(1, sizeof *s);
    s->count = (s32)ARG(1);
    s->max = (s32)ARG(2);
    RET(x2_handle_new(H_SEMAPHORE, s, free_obj));
}
static void ReleaseSemaphore(X2Cpu *c) {
    X2Handle *h = x2_handle_get(ARG(0), H_SEMAPHORE);
    if (!h) { RET(0); return; }
    Semaphore *s = h->obj;
    pthread_mutex_lock(&sync_lock);
    s32 prev = s->count;
    bool ok = s->count + (s32)ARG(1) <= s->max;
    if (ok) s->count += (s32)ARG(1);
    wake(ARG(0));
    pthread_mutex_unlock(&sync_lock);
    if (ARG(2)) WR32(ARG(2), (u32)prev);
    RET(ok);
}

/* under sync_lock: is the object signaled? if `take`, consume it */
static bool check(u32 handle, bool take) {
    X2Handle *h = x2_handle_get(handle, H_FREE);
    if (!h) return false;
    switch (h->type) {
        case H_EVENT: {
            Event *e = h->obj;
            if (!e->signaled) return false;
            if (take && !e->manual) e->signaled = false;
            return true;
        }
        case H_MUTEX: {
            Mutex *m = h->obj;
            if (m->owner && m->owner != x2_self->id) return false;
            if (take) {
                m->owner = x2_self->id;
                m->count++;
            }
            return true;
        }
        case H_SEMAPHORE: {
            Semaphore *s = h->obj;
            if (s->count <= 0) return false;
            if (take) s->count--;
            return true;
        }
        case H_THREAD:
            return ((X2Thread *)h->obj)->finished;
        default:
            return true;  /* files, comm ports: treat as always signaled */
    }
}

void x2_sync_wake_all(void) {
    pthread_mutex_lock(&sync_lock);
    wake_all();
    pthread_mutex_unlock(&sync_lock);
}

/* ---- save states ------------------------------------------------------------ *
 * The handle table as it was: events, mutexes and semaphores with their state, files
 * reopened at their offset (k32_file.c), slots freed. A slot that held another kind of object
 * then (a thread, a find or a port) refuses the load. An object a load replaces is not freed:
 * a stopped wait may still hold it. */
typedef struct {
    u8 type;
    u32 a, b;
} SsHandle;
static SsHandle ss_handle(X2Handle *h) {
    SsHandle r = {(u8)h->type, 0, 0};
    switch (h->type) {
    case H_EVENT:
        r.a = ((Event *)h->obj)->signaled;
        r.b = ((Event *)h->obj)->manual;
        break;
    case H_MUTEX:
        r.a = ((Mutex *)h->obj)->owner;
        r.b = ((Mutex *)h->obj)->count;
        break;
    case H_SEMAPHORE:
        r.a = (u32)((Semaphore *)h->obj)->count;
        r.b = (u32)((Semaphore *)h->obj)->max;
        break;
    case H_THREAD: r.a = ((X2Thread *)h->obj)->id; break;
    default: break;
    }
    return r;
}
/* kinds of object a load can put back in a slot, or take out of one */
static bool restorable(X2HType t) {
    return t == H_FREE || t == H_EVENT || t == H_MUTEX || t == H_SEMAPHORE || t == H_FILE;
}

void x2_sync_ss_save(X2SsBuf *b) {
    pthread_mutex_lock(&sync_lock);
    for (u32 i = 1; i < X2_MAX_HANDLES; i++) {
        X2Handle *h = x2_handle_slot(i, NULL);
        SsHandle r = ss_handle(h);
        X2_SS_PUT(b, r);
        if (h->type == H_FILE) {
            X2SsFile sf;
            x2_file_ss_info(h, &sf);
            X2_SS_PUT(b, sf);
        }
    }
    pthread_mutex_unlock(&sync_lock);
}

bool x2_sync_ss_load(X2SsBuf *b, bool apply) {
    bool ok = true;
    pthread_mutex_lock(&sync_lock);
    for (u32 i = 1; i < X2_MAX_HANDLES && ok; i++) {
        SsHandle r;
        X2SsFile sf;
        u32 value;
        X2Handle *h = x2_handle_slot(i, &value);
        SsHandle now = ss_handle(h);
        if (!X2_SS_GET(b, r) || (r.type == H_FILE && !X2_SS_GET(b, sf))) {
            ok = false;
            break;
        }
        bool same = r.type == now.type && !(r.type == H_THREAD && r.a != now.a) && !(r.type == H_EVENT && r.b != now.b);
        /* a finished thread's handle may go: the thread is not in the state */
        bool gone_thread = now.type == H_THREAD && ((X2Thread *)h->obj)->finished;
        if (!same && !(restorable((X2HType)r.type) && (restorable(h->type) || gone_thread))) {
            snprintf(x2_ss_error, sizeof x2_ss_error,
                     "handle %x is another kind of object now: load the state where it was saved", value);
            ok = false;
            break;
        }
        if (!apply) continue;
        if (same && r.type != H_FILE) {
            switch (h->type) {
            case H_EVENT: ((Event *)h->obj)->signaled = r.a != 0; break; /* pulses and waiters are live waits' */
            case H_MUTEX:
                ((Mutex *)h->obj)->owner = r.a;
                ((Mutex *)h->obj)->count = r.b;
                break;
            case H_SEMAPHORE: ((Semaphore *)h->obj)->count = (s32)r.a; break;
            default: break;
            }
            continue;
        }
        /* rebuild the slot as it was */
        if (h->type == H_FILE && h->close) h->close(h);
        *h = (X2Handle){H_FREE, NULL, NULL};
        switch (r.type) {
        case H_EVENT: {
            Event *e = calloc(1, sizeof *e);
            e->signaled = r.a != 0;
            e->manual = r.b != 0;
            *h = (X2Handle){H_EVENT, e, free_obj};
            break;
        }
        case H_MUTEX: {
            Mutex *m = calloc(1, sizeof *m);
            m->owner = r.a;
            m->count = r.b;
            *h = (X2Handle){H_MUTEX, m, free_obj};
            break;
        }
        case H_SEMAPHORE: {
            Semaphore *sm = calloc(1, sizeof *sm);
            sm->count = (s32)r.a;
            sm->max = (s32)r.b;
            *h = (X2Handle){H_SEMAPHORE, sm, free_obj};
            break;
        }
        case H_FILE:
            if (!x2_file_ss_open(h, &sf)) x2_log("state: cannot reopen %s; handle %x stays closed", sf.path, value);
            break;
        default: break;
        }
    }
    if (apply) wake_all();
    pthread_mutex_unlock(&sync_lock);
    return ok;
}

void x2_sync_broadcast(void) {
    pthread_mutex_lock(&sync_lock);
    wake_all(); /* a thread ended (its handle is waitable) */
    pthread_mutex_unlock(&sync_lock);
}

static u32 wait_many(u32 n, const u32 *hs, bool all, u32 ms) {
    extern void x2_dshow_poll(void);
    x2_dshow_poll(); /* a movie's end event, decided at this point of the thread's run (dshow.c) */
    /* a handle that is no object (never created, or 0) fails at once, as on Windows: KOF 2002
       UM tears down its NESiCAxLive client link, which was never opened, by waiting on its mutex.
       The current process / thread pseudo-handles (-1, -2) are waitable. */
    for (u32 i = 0; i < n && i < 64; i++)
        if (hs[i] < 0xFFFFFFFEu && !x2_handle_get(hs[i], H_FREE)) {
            static int said;
            if (!said++)
                x2_log("wait on %08x, which is no object: WAIT_FAILED (logged once; called from %08x)", hs[i],
                       x2_self ? RD32(x2_self->cpu.esp) : 0);
            x2_set_last_error(6); /* ERROR_INVALID_HANDLE */
            return 0xFFFFFFFFu;   /* WAIT_FAILED */
        }
    X2Thread *st = x2_self;
    struct timespec dl;
    if (ms != INFINITE) {
        clock_gettime(CLOCK_REALTIME, &dl);
        u64 ns = (u64)dl.tv_nsec + (u64)ms * 1000000ull;
        dl.tv_sec += (time_t)(ns / 1000000000ull);
        dl.tv_nsec = (long)(ns % 1000000000ull);
    }
    pthread_mutex_lock(&sync_lock);
    /* events: the pulse count when the wait began (see PulseEvent) */
    Event *ev[64] = {0};
    u32 seen[64] = {0};
    if (n > 64) n = 64;
    for (u32 i = 0; i < n; i++) {
        X2Handle *h = x2_handle_get(hs[i], H_EVENT);
        if (!h) continue;
        ev[i] = h->obj;
        seen[i] = ev[i]->pulses;
        ev[i]->waiters++;
    }
#define PULSED(i) (ev[i] && ev[i]->pulses != seen[i])
    static _Thread_local pthread_cond_t cv;
    static _Thread_local bool cv_ready;
    if (!cv_ready) {
        pthread_cond_init(&cv, NULL);
        cv_ready = true;
    }
    Waiter me = {waiters, NULL, hs, n, &cv, ev, seen, all};
    if (waiters) waiters->prev = &me;
    waiters = &me;
    if (st) {
        st->sched_obj = &me;
        st->sched_kind = 1;
        if (x2_sched_block) { /* registered first: the hook may ask x2_sched_ready */
            pthread_mutex_unlock(&sync_lock);
            x2_sched(st, X2_SCHED_WAIT);
            pthread_mutex_lock(&sync_lock);
        }
    }
    u32 rc;
    for (;;) {
        if (all) {
            bool ok = true;
            for (u32 i = 0; i < n && ok; i++) ok = PULSED(i) || check(hs[i], false);
            if (ok) {
                for (u32 i = 0; i < n; i++)
                    if (!PULSED(i)) check(hs[i], true);
                rc = WAIT_OBJECT_0;
                break;
            }
        } else {
            u32 i;
            for (i = 0; i < n; i++)
                if (PULSED(i) || check(hs[i], true)) break;
            if (i < n) {
                rc = WAIT_OBJECT_0 + i;
                break;
            }
        }
        if (ms == 0) { rc = WAIT_TIMEOUT; break; }
        if (ms == INFINITE) {
            /* threads finishing don't hold sync_lock; poll occasionally */
            struct timespec t;
            clock_gettime(CLOCK_REALTIME, &t);
            t.tv_nsec += 20000000;
            if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
            pthread_cond_timedwait(&cv, &sync_lock, &t);
            x2_ss_check("wait", &sync_lock);
        } else if (pthread_cond_timedwait(&cv, &sync_lock, &dl) == ETIMEDOUT) {
            /* one last check happens on the next loop iteration only if time remains */
            bool any = false;
            for (u32 i = 0; i < n && !any; i++) any = PULSED(i) || check(hs[i], false);
            if (!any || all) { rc = WAIT_TIMEOUT; break; }
        } else {
            x2_ss_check("wait", &sync_lock);
        }
    }
#undef PULSED
    if (me.prev)
        me.prev->next = me.next;
    else
        waiters = me.next;
    if (me.next) me.next->prev = me.prev;
    for (u32 i = 0; i < n; i++)
        if (ev[i]) ev[i]->waiters--;
    if (st) st->sched_kind = 0;
    pthread_mutex_unlock(&sync_lock);
    x2_sched(st, X2_SCHED_GO);
    return rc;
}
bool x2_sched_ready(X2Thread *t) {
    bool r = true; /* between the hook and the registration: about to go on */
    switch (__atomic_load_n(&t->sched_kind, __ATOMIC_RELAXED)) {
    case 1:
        pthread_mutex_lock(&sync_lock);
        if (t->sched_kind == 1) {
            const Waiter *w = t->sched_obj;
            r = w->all;
            for (u32 i = 0; i < w->n; i++) {
                bool ok = (w->ev[i] && w->ev[i]->pulses != w->seen[i]) || check(w->hs[i], false);
                if (ok != w->all) { r = ok; break; }
            }
            if (!w->n) r = false;
        }
        pthread_mutex_unlock(&sync_lock);
        break;
    case 2: r = RD32(t->sched_cs + 0x0C) == 0; break; /* owner cleared: free */
    case 3: r = __atomic_load_n(&t->suspend, __ATOMIC_RELAXED) <= 0; break;
    case 4: r = false; break; /* messages: woken by whoever posts */
    }
    return r;
}

static void WaitForSingleObject(X2Cpu *c) {
    u32 h = ARG(0);
    RET(wait_many(1, &h, false, ARG(1)));
}
/* ---- user APCs (ReadFileEx completions) ---------------------------------------- */
#define WAIT_IO_COMPLETION 0xC0u
void x2_queue_apc(X2Thread *t, u32 routine, u32 err, u32 bytes, u32 ov) {
    pthread_mutex_lock(&sync_lock);
    if (t->apc_tail - t->apc_head < 64) {
        u32 *a = t->apc[t->apc_tail++ % 64];
        a[0] = routine; a[1] = err; a[2] = bytes; a[3] = ov;
    }
    wake_all(); /* alertable waits: rare */
    pthread_mutex_unlock(&sync_lock);
}
bool x2_run_apcs(X2Cpu *c) {
    X2Thread *t = x2_self;
    bool ran = false;
    for (;;) {
        pthread_mutex_lock(&sync_lock);
        if (t->apc_head == t->apc_tail) { pthread_mutex_unlock(&sync_lock); break; }
        u32 a[4];
        memcpy(a, t->apc[t->apc_head++ % 64], sizeof a);
        pthread_mutex_unlock(&sync_lock);
        x2_guest_call(c, a[0], 3, a[1], a[2], a[3]); /* LPOVERLAPPED_COMPLETION_ROUTINE */
        ran = true;
    }
    return ran;
}

/* for user32 MsgWaitForMultipleObjects */
u32 x2_wait_many(u32 n, const u32 *hs, bool all, u32 ms) { return wait_many(n, hs, all, ms); }
static void WaitForMultipleObjects(X2Cpu *c) {
    u32 n = ARG(0);
    if (n > 64) { RET(WAIT_FAILED); return; }
    u32 hs[64];
    for (u32 i = 0; i < n; i++) hs[i] = RD32(ARG(1) + 4 * i);
    RET(wait_many(n, hs, ARG(2) != 0, ARG(3)));
}
static void SetThreadIdealProcessor(X2Cpu *c) { RET(0); }
static void WaitForMultipleObjectsEx(X2Cpu *c) {
    u32 n = ARG(0);
    if (ARG(4) && x2_run_apcs(c)) { RET(WAIT_IO_COMPLETION); return; }
    if (n > 64) { RET(WAIT_FAILED); return; }
    u32 hs[64];
    for (u32 i = 0; i < n; i++) hs[i] = RD32(ARG(1) + 4 * i);
    RET(wait_many(n, hs, ARG(2) != 0, ARG(3)));
}

/* ---- sleeping ------------------------------------------------------------ */
static void do_sleep(u32 ms) {
    if (ms == 0) {
        sched_yield();
        return;
    }
    /* long sleeps in slices, so a save state need not wait for them */
    while (ms) {
        u32 step = ms > 50 ? 50 : ms;
        struct timespec t = {0, (long)step * 1000000L};
        while (nanosleep(&t, &t) && errno == EINTR) {}
        ms -= step;
        if (ms) x2_ss_check("Sleep", NULL);
    }
}
static void Sleep(X2Cpu *c) { do_sleep(ARG(0)); }
/* Sleep for a thread of the runtime's own that runs guest code (dshow's feeder): through the guest's
 * Sleep, which netplay replaces to keep such threads on the game's clock (a 33 ms nanosleep let
 * the feeder hand frames over whenever the wall clock said, differently on each console). */
void x2_guest_sleep(X2Cpu *c, u32 ms) {
    void (*volatile fn)(X2Cpu *) = Sleep; /* a real call, never inlined: netplay patches Sleep's entry */
    c->esp -= 8;
    WR32(c->esp + 4, ms);
    fn(c);
    c->esp += 8;
}
static void SleepEx(X2Cpu *c) {
    if (ARG(1) && x2_run_apcs(c)) { RET(WAIT_IO_COMPLETION); return; }
    do_sleep(ARG(0));
    RET(ARG(1) && x2_run_apcs(c) ? WAIT_IO_COMPLETION : 0);
}
static void WaitForSingleObjectEx(X2Cpu *c) {
    if (ARG(2) && x2_run_apcs(c)) { RET(WAIT_IO_COMPLETION); return; }
    u32 h = ARG(0);
    RET(wait_many(1, &h, false, ARG(1)));
}
static void InitializeCriticalSectionAndSpinCount(X2Cpu *c) {
    InitializeCriticalSection(c);
    RET(1);
}
static void CreateSemaphoreW(X2Cpu *c) { CreateSemaphoreA(c); }

/* ---- threads ------------------------------------------------------------- */
static void CreateThread(X2Cpu *c) {
    u32 stack = ARG(1), start = ARG(2), param = ARG(3), flags = ARG(4), ptid = ARG(5);
    /* Windows writes *lpThreadId before the thread can run: KOF 2002 UM's NESiCAxLive threads find
       their table entry by the id _beginthreadex stored there, and one that ran first exited at
       once (the boot hung at server authentication about 1 time in 8). So: start it suspended. */
    X2Thread *t = x2_thread_create(start, param, stack, true);
    x2_log("CreateThread(start %08x, param %08x [%08x %08x]) -> thread %u", start, param, param ? RD32(param + 0x54) : 0, param ? RD32(param + 0x58) : 0, t->id);
    if (ptid) WR32(ptid, t->id);
    if (!(flags & 4)) x2_thread_resume(t); /* CREATE_SUSPENDED: ResumeThread does it */
    RET(t->handle);
}
static X2Thread *thread_of(u32 h) {
    if (h == 0xFFFFFFFEu) return x2_self;  /* pseudo handle from GetCurrentThread */
    X2Handle *e = x2_handle_get(h, H_THREAD);
    return e ? e->obj : NULL;
}
static void ResumeThread(X2Cpu *c) {
    X2Thread *t = thread_of(ARG(0));
    if (!t) { RET(0xFFFFFFFFu); return; }
    u32 prev = (u32)t->suspend;
    x2_thread_resume(t);
    RET(prev);
}
static void SuspendThread(X2Cpu *c) {
    X2Thread *t = thread_of(ARG(0));
    if (!t) {
        RET(0xFFFFFFFFu);
        return;
    }
    if (t != x2_self) {
        static int warned;
        if (!warned++) x2_log("SuspendThread on another thread is not supported; ignoring");
        RET(0);
        return;
    }
    RET((u32)x2_thread_suspend_self(t));
}
static void GetCurrentThread(X2Cpu *c) { RET(0xFFFFFFFEu); }
static void GetCurrentThreadId(X2Cpu *c) { RET(x2_self->id); }
static void SetThreadPriority(X2Cpu *c) {
    X2Thread *t = thread_of(ARG(0));
    if (!t) { RET(0); return; }
    if ((int)ARG(1) != t->priority) x2_log("SetThreadPriority(thread %u, %d)", t->id, (int)ARG(1));
    x2_thread_set_priority(t, (int)ARG(1));
    RET(1);
}
static void GetThreadPriority(X2Cpu *c) {
    X2Thread *t = thread_of(ARG(0));
    RET(t ? (u32)t->priority : 0);
}
static void SetThreadAffinityMask(X2Cpu *c) { RET(1); }
static void GetExitCodeThread(X2Cpu *c) {
    X2Thread *t = thread_of(ARG(0));
    if (!t) { RET(0); return; }
    WR32(ARG(1), t->finished ? t->exit_code : 0x103 /* STILL_ACTIVE */);
    RET(1);
}
void x2_exit_thread(u32 code) {
    X2Thread *t = x2_self;
    pthread_mutex_lock(&t->lock);
    t->exit_code = code;
    t->finished = true;
    pthread_cond_broadcast(&t->cond);
    pthread_mutex_unlock(&t->lock);
    x2_sync_broadcast();
    x2_vm_free(t->stack_base - t->stack_size); /* as in thread_main: the stack and thread block are dead */
    x2_vm_free(t->teb);
    pthread_exit(NULL);
    __builtin_unreachable(); /* MinGW's pthread_exit is not declared noreturn */
}
static void ExitThread(X2Cpu *c) { x2_exit_thread(ARG(0)); }

/* ---- interlocked --------------------------------------------------------- */
static void InterlockedIncrement(X2Cpu *c) { RET(__atomic_add_fetch((u32 *)X2P(ARG(0)), 1, __ATOMIC_SEQ_CST)); }
static void InterlockedDecrement(X2Cpu *c) { RET(__atomic_sub_fetch((u32 *)X2P(ARG(0)), 1, __ATOMIC_SEQ_CST)); }
static void InterlockedExchange(X2Cpu *c) { RET(__atomic_exchange_n((u32 *)X2P(ARG(0)), ARG(1), __ATOMIC_SEQ_CST)); }
static void InterlockedExchangeAdd(X2Cpu *c) { RET(__atomic_fetch_add((u32 *)X2P(ARG(0)), ARG(1), __ATOMIC_SEQ_CST)); }
static void InterlockedCompareExchange(X2Cpu *c) {
    u32 expected = ARG(2);
    __atomic_compare_exchange_n((u32 *)X2P(ARG(0)), &expected, ARG(1), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    RET(expected);
}

/* ---- TLS slots (TEB+0xE10) ----------------------------------------------- */
static u64 tls_used;
static void TlsAlloc(X2Cpu *c) {
    pthread_mutex_lock(&sync_lock);
    u32 i;
    for (i = 0; i < 64 && (tls_used >> i & 1); i++) {}
    if (i < 64) tls_used |= 1ull << i;
    pthread_mutex_unlock(&sync_lock);
    RET(i < 64 ? i : 0xFFFFFFFFu);
}
static void TlsFree(X2Cpu *c) {
    if (ARG(0) < 64) tls_used &= ~(1ull << ARG(0));
    RET(1);
}
static void TlsGetValue(X2Cpu *c) {
    x2_set_last_error(0);
    RET(ARG(0) < 64 ? RD32(x2_self->teb + 0xE10 + 4 * ARG(0)) : 0);
}
static void TlsSetValue(X2Cpu *c) {
    if (ARG(0) >= 64) { RET(0); return; }
    WR32(x2_self->teb + 0xE10 + 4 * ARG(0), ARG(1));
    RET(1);
}

const X2Hle x2_hle_k32_sync[] = {
    {"InitializeCriticalSection", InitializeCriticalSection, 1},
    {"DeleteCriticalSection", DeleteCriticalSection, 1},
    {"EnterCriticalSection", EnterCriticalSection, 1},
    {"LeaveCriticalSection", LeaveCriticalSection, 1},
    {"CreateEventA", CreateEventA, 4},
    {"CreateEventW", CreateEventW, 4},
    {"SetEvent", SetEvent, 1},
    {"ResetEvent", ResetEvent, 1},
    {"CreateMutexA", CreateMutexA, 3},
    {"CreateMutexW", CreateMutexW, 3},
    {"PulseEvent", PulseEvent, 1},
    {"WaitForMultipleObjects", WaitForMultipleObjects, 4},
    {"SetThreadIdealProcessor", SetThreadIdealProcessor, 2},
    {"ReleaseMutex", ReleaseMutex, 1},
    {"CreateSemaphoreA", CreateSemaphoreA, 4},
    {"ReleaseSemaphore", ReleaseSemaphore, 3},
    {"WaitForSingleObject", WaitForSingleObject, 2},
    {"WaitForMultipleObjectsEx", WaitForMultipleObjectsEx, 5},
    {"Sleep", Sleep, 1},
    {"SleepEx", SleepEx, 2},
    {"WaitForSingleObjectEx", WaitForSingleObjectEx, 3},
    {"InitializeCriticalSectionAndSpinCount", InitializeCriticalSectionAndSpinCount, 2},
    {"CreateSemaphoreW", CreateSemaphoreW, 4},
    {"CreateThread", CreateThread, 6},
    {"ResumeThread", ResumeThread, 1},
    {"SuspendThread", SuspendThread, 1},
    {"GetCurrentThread", GetCurrentThread, 0},
    {"GetCurrentThreadId", GetCurrentThreadId, 0},
    {"SetThreadPriority", SetThreadPriority, 2},
    {"GetThreadPriority", GetThreadPriority, 1},
    {"SetThreadAffinityMask", SetThreadAffinityMask, 2},
    {"GetExitCodeThread", GetExitCodeThread, 2},
    {"ExitThread", ExitThread, 1},
    {"InterlockedIncrement", InterlockedIncrement, 1},
    {"InterlockedDecrement", InterlockedDecrement, 1},
    {"InterlockedExchange", InterlockedExchange, 2},
    {"InterlockedExchangeAdd", InterlockedExchangeAdd, 2},
    {"InterlockedCompareExchange", InterlockedCompareExchange, 3},
    {"TlsAlloc", TlsAlloc, 0},
    {"TlsFree", TlsFree, 1},
    {"TlsGetValue", TlsGetValue, 1},
    {"TlsSetValue", TlsSetValue, 2},
    {NULL, NULL, 0},
};
