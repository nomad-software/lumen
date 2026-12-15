#ifndef LUMEN_CONC_DET_H
#define LUMEN_CONC_DET_H

/* =========================================================================
 * Deterministic Concurrency Shim (for `lumen test --deterministic`)
 * Lock-step coordinator with seeded xorshift64* PRNG + deadlock detection.
 * ========================================================================= */

#define LM_DET_MAX_TASKS 1024

enum lm_det_task_state {
    LM_DET_UNUSED = 0,
    LM_DET_RUNNABLE = 1,
    LM_DET_RUNNING = 2,
    LM_DET_BLOCKED = 3,
    LM_DET_FINISHED = 4
};

typedef struct {
    pthread_cond_t cv;
    int state;
    void *blocked_on;
    bool cv_inited;
} lm_det_task;

extern pthread_mutex_t lm_det_mu;
extern lm_det_task lm_det_tasks[LM_DET_MAX_TASKS];
extern int lm_det_current;
extern uint64_t lm_det_seed;
extern uint64_t lm_det_rng;
extern bool lm_det_inited;
extern _Thread_local int lm_det_tid;

#ifdef LUMEN_RT_IMPLEMENTATION
pthread_mutex_t lm_det_mu = PTHREAD_MUTEX_INITIALIZER;
lm_det_task lm_det_tasks[LM_DET_MAX_TASKS];
int lm_det_current = -1;
uint64_t lm_det_seed = 1;
uint64_t lm_det_rng = 1;
bool lm_det_inited = false;
_Thread_local int lm_det_tid = -1;
#endif

static inline uint64_t lm_det_rand_locked(void) {
    uint64_t x = lm_det_rng;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    lm_det_rng = x;
    return x * 2685821657736338717ULL;
}

static inline void lm_det_ensure_init_locked(void) {
    if (!lm_det_inited) {
        const char *env = getenv("LUMEN_DET_SEED");
        if (env && env[0]) {
            uint64_t parsed = strtoull(env, NULL, 10);
            lm_det_seed = parsed ? parsed : 1;
        } else {
            lm_det_seed = 1;
        }
        lm_det_rng = lm_det_seed;
        for (int i = 0; i < LM_DET_MAX_TASKS; i++) {
            lm_det_tasks[i].state = LM_DET_UNUSED;
            lm_det_tasks[i].blocked_on = NULL;
            lm_det_tasks[i].cv_inited = false;
        }
        if (pthread_cond_init(&lm_det_tasks[0].cv, NULL) != 0) {
            pthread_mutex_unlock(&lm_det_mu);
            lm_trap_at("pthread_cond_init failed", __FILE__, __LINE__);
        }
        lm_det_tasks[0].cv_inited = true;
        lm_det_tasks[0].state = LM_DET_RUNNING;
        lm_det_current = 0;
        lm_det_tid = 0;
        lm_det_inited = true;
    }
    if (lm_det_tid < 0) {
        pthread_mutex_unlock(&lm_det_mu);
        lm_trap_at("unregistered thread entered deterministic scheduler", __FILE__, __LINE__);
    }
}

static inline void lm_conc_init(void) {
    pthread_mutex_lock(&lm_det_mu);
    lm_det_ensure_init_locked();
    pthread_mutex_unlock(&lm_det_mu);
}

static inline void lm_det_schedule_locked(int self_id) {
    int runnable[LM_DET_MAX_TASKS];
    int rcount = 0;
    int blocked = 0;
    for (int i = 0; i < LM_DET_MAX_TASKS; i++) {
        if (lm_det_tasks[i].state == LM_DET_RUNNABLE) {
            runnable[rcount++] = i;
        } else if (lm_det_tasks[i].state == LM_DET_BLOCKED) {
            blocked++;
        }
    }
    if (rcount == 0) {
        if (blocked > 0) {
            uint64_t seed = lm_det_seed;
            pthread_mutex_unlock(&lm_det_mu);
            fprintf(stderr,
                    "lumen deterministic deadlock detected (seed=%" PRIu64 ", blocked_tasks=%d)\n",
                    seed, blocked);
            fflush(stderr);
            abort();
        }
        lm_det_current = -1;
        return;
    }
    int chosen = runnable[lm_det_rand_locked() % (uint64_t)rcount];
    lm_det_tasks[chosen].state = LM_DET_RUNNING;
    lm_det_current = chosen;
    if (chosen != self_id) {
        pthread_cond_signal(&lm_det_tasks[chosen].cv);
    }
}

static inline void lm_det_wait_turn_locked(int self_id) {
    while (lm_det_current != self_id) {
        pthread_cond_wait(&lm_det_tasks[self_id].cv, &lm_det_mu);
    }
}

static inline void lm_det_wake_waiters_locked(void *wait_obj) {
    for (int i = 0; i < LM_DET_MAX_TASKS; i++) {
        if (lm_det_tasks[i].state == LM_DET_BLOCKED && lm_det_tasks[i].blocked_on == wait_obj) {
            lm_det_tasks[i].state = LM_DET_RUNNABLE;
            lm_det_tasks[i].blocked_on = NULL;
        }
    }
}

static inline void lm_det_yield_locked(int me) {
    lm_det_tasks[me].state = LM_DET_RUNNABLE;
    lm_det_schedule_locked(me);
    lm_det_wait_turn_locked(me);
}

static inline void lm_det_yield(void) {
    pthread_mutex_lock(&lm_det_mu);
    lm_det_ensure_init_locked();
    lm_det_yield_locked(lm_det_tid);
    pthread_mutex_unlock(&lm_det_mu);
}

/* Built-in Mutex (deterministic non-reentrant) */
typedef struct {
    bool locked;
    int owner;
} lm_mutex_base;

static inline void lm_mutex_init(lm_mutex_base *m) {
    m->locked = false;
    m->owner = -1;
}

static inline void lm_mutex_lock_raw(lm_mutex_base *m) {
    pthread_mutex_lock(&lm_det_mu);
    lm_det_ensure_init_locked();
    int me = lm_det_tid;
    lm_det_yield_locked(me);
    if (m->locked && m->owner == me) {
        pthread_mutex_unlock(&lm_det_mu);
        lm_trap_at("Mutex re-entrant lock or lock failure", __FILE__, __LINE__);
    }
    while (m->locked) {
        lm_det_tasks[me].state = LM_DET_BLOCKED;
        lm_det_tasks[me].blocked_on = (void *)m;
        lm_det_schedule_locked(me);
        lm_det_wait_turn_locked(me);
    }
    m->locked = true;
    m->owner = me;
    pthread_mutex_unlock(&lm_det_mu);
}

static inline void lm_mutex_unlock_raw(lm_mutex_base *m) {
    pthread_mutex_lock(&lm_det_mu);
    lm_det_ensure_init_locked();
    int me = lm_det_tid;
    m->locked = false;
    m->owner = -1;
    lm_det_wake_waiters_locked((void *)m);
    lm_det_yield_locked(me);
    pthread_mutex_unlock(&lm_det_mu);
}

static inline void lm_mutex_destroy(lm_mutex_base *m) {
    m->locked = false;
    m->owner = -1;
}

/* Built-in Channel (deterministic MPMC queue) */
typedef struct {
    lm_chan_node *head;
    lm_chan_node *tail;
    size_t elem_size;
    lm_drop_fn elem_drop;
    size_t senders;
    size_t receivers;
} lm_chan_state;

static inline lm_chan_state *lm_chan_create(size_t elem_size, lm_drop_fn elem_drop) {
    lm_chan_state *ch = (lm_chan_state *)malloc(sizeof(lm_chan_state));
    if (!ch) lm_trap_at("out of memory", __FILE__, __LINE__);
    ch->head = NULL;
    ch->tail = NULL;
    ch->elem_size = elem_size;
    ch->elem_drop = elem_drop;
    ch->senders = 1;
    ch->receivers = 1;
    return ch;
}

static inline void lm_chan_destroy_unlocked(lm_chan_state *ch) {
    lm_chan_node *n = ch->head;
    while (n) {
        lm_chan_node *next = n->next;
        if (ch->elem_drop) ch->elem_drop(n->data);
        free(n);
        n = next;
    }
    free(ch);
}

static inline void lm_chan_sender_clone(lm_chan_state *ch) {
    pthread_mutex_lock(&lm_det_mu);
    if (ch->senders == SIZE_MAX) {
        pthread_mutex_unlock(&lm_det_mu);
        lm_trap_at("channel sender refcount overflow", __FILE__, __LINE__);
    }
    ch->senders++;
    pthread_mutex_unlock(&lm_det_mu);
}

static inline void lm_chan_receiver_clone(lm_chan_state *ch) {
    pthread_mutex_lock(&lm_det_mu);
    if (ch->receivers == SIZE_MAX) {
        pthread_mutex_unlock(&lm_det_mu);
        lm_trap_at("channel receiver refcount overflow", __FILE__, __LINE__);
    }
    ch->receivers++;
    pthread_mutex_unlock(&lm_det_mu);
}

static inline void lm_chan_sender_drop(lm_chan_state **chp) {
    lm_chan_state *ch = *chp;
    if (!ch) return;
    *chp = NULL;
    pthread_mutex_lock(&lm_det_mu);
    ch->senders--;
    bool destroy = (ch->senders == 0 && ch->receivers == 0);
    if (ch->senders == 0) {
        lm_det_wake_waiters_locked((void *)ch);
    }
    pthread_mutex_unlock(&lm_det_mu);
    if (destroy) lm_chan_destroy_unlocked(ch);
}

static inline void lm_chan_receiver_drop(lm_chan_state **chp) {
    lm_chan_state *ch = *chp;
    if (!ch) return;
    *chp = NULL;
    pthread_mutex_lock(&lm_det_mu);
    ch->receivers--;
    bool destroy = (ch->senders == 0 && ch->receivers == 0);
    pthread_mutex_unlock(&lm_det_mu);
    if (destroy) lm_chan_destroy_unlocked(ch);
}

static inline bool lm_chan_send(lm_chan_state *ch, const void *elem) {
    pthread_mutex_lock(&lm_det_mu);
    lm_det_ensure_init_locked();
    int me = lm_det_tid;
    lm_det_yield_locked(me);
    if (ch->receivers == 0) {
        pthread_mutex_unlock(&lm_det_mu);
        return false;
    }
    lm_chan_node *n = (lm_chan_node *)malloc(sizeof(lm_chan_node) + ch->elem_size);
    if (!n) {
        pthread_mutex_unlock(&lm_det_mu);
        lm_trap_at("out of memory", __FILE__, __LINE__);
    }
    n->next = NULL;
    lm_memcpy(n->data, elem, ch->elem_size);
    if (ch->tail) ch->tail->next = n;
    else ch->head = n;
    ch->tail = n;
    lm_det_wake_waiters_locked((void *)ch);
    lm_det_yield_locked(me);
    pthread_mutex_unlock(&lm_det_mu);
    return true;
}

static inline bool lm_chan_recv(lm_chan_state *ch, void *out_elem) {
    pthread_mutex_lock(&lm_det_mu);
    lm_det_ensure_init_locked();
    int me = lm_det_tid;
    lm_det_yield_locked(me);
    while (ch->head == NULL && ch->senders > 0) {
        lm_det_tasks[me].state = LM_DET_BLOCKED;
        lm_det_tasks[me].blocked_on = (void *)ch;
        lm_det_schedule_locked(me);
        lm_det_wait_turn_locked(me);
    }
    if (ch->head == NULL) {
        pthread_mutex_unlock(&lm_det_mu);
        return false;
    }
    lm_chan_node *n = ch->head;
    ch->head = n->next;
    if (!ch->head) ch->tail = NULL;
    lm_memcpy(out_elem, n->data, ch->elem_size);
    free(n);
    pthread_mutex_unlock(&lm_det_mu);
    return true;
}

/* Built-in structured concurrency scope (deterministic spawn / join) */
typedef struct {
    pthread_t *threads;
    int *task_ids;
    size_t count;
    size_t cap;
    size_t active_count;
} lm_scope;

typedef struct {
    void *(*fn)(void *);
    void *arg;
    int task_id;
    lm_scope *scope;
} lm_det_spawn_arg;

extern void *lm_det_trampoline(void *raw);

#ifdef LUMEN_RT_IMPLEMENTATION
void *lm_det_trampoline(void *raw) {
    lm_det_spawn_arg *sa = (lm_det_spawn_arg *)raw;
    void *(*fn)(void *) = sa->fn;
    void *arg = sa->arg;
    int cid = sa->task_id;
    lm_scope *sc = sa->scope;
    free(sa);

    pthread_mutex_lock(&lm_det_mu);
    lm_det_tid = cid;
    lm_det_wait_turn_locked(cid);
    pthread_mutex_unlock(&lm_det_mu);

    fn(arg);

    pthread_mutex_lock(&lm_det_mu);
    lm_det_tasks[cid].state = LM_DET_FINISHED;
    if (sc->active_count > 0) sc->active_count--;
    if (sc->active_count == 0) {
        lm_det_wake_waiters_locked((void *)sc);
    }
    lm_det_schedule_locked(cid);
    pthread_mutex_unlock(&lm_det_mu);
    return NULL;
}
#endif

static inline void lm_scope_init(lm_scope *sc) {
    sc->threads = NULL;
    sc->task_ids = NULL;
    sc->count = 0;
    sc->cap = 0;
    sc->active_count = 0;
}

static inline void lm_scope_spawn(lm_scope *sc, void *(*fn)(void *), void *arg) {
    pthread_mutex_lock(&lm_det_mu);
    lm_det_ensure_init_locked();
    int me = lm_det_tid;

    int cid = -1;
    for (int i = 1; i < LM_DET_MAX_TASKS; i++) {
        if (lm_det_tasks[i].state == LM_DET_UNUSED) {
            cid = i;
            break;
        }
    }
    if (cid < 0) {
        pthread_mutex_unlock(&lm_det_mu);
        lm_trap_at("deterministic scheduler task limit exceeded", __FILE__, __LINE__);
    }
    if (!lm_det_tasks[cid].cv_inited) {
        if (pthread_cond_init(&lm_det_tasks[cid].cv, NULL) != 0) {
            pthread_mutex_unlock(&lm_det_mu);
            lm_trap_at("pthread_cond_init failed", __FILE__, __LINE__);
        }
        lm_det_tasks[cid].cv_inited = true;
    }
    lm_det_tasks[cid].state = LM_DET_RUNNABLE;
    lm_det_tasks[cid].blocked_on = NULL;

    if (sc->count == sc->cap) {
        if (sc->cap > SIZE_MAX / 2) {
            lm_det_tasks[cid].state = LM_DET_UNUSED;
            pthread_mutex_unlock(&lm_det_mu);
            lm_trap_at("scope capacity overflow", __FILE__, __LINE__);
        }
        size_t ncap = sc->cap ? sc->cap * 2 : 4;
        if (ncap > SIZE_MAX / sizeof(pthread_t) || ncap > SIZE_MAX / sizeof(int)) {
            lm_det_tasks[cid].state = LM_DET_UNUSED;
            pthread_mutex_unlock(&lm_det_mu);
            lm_trap_at("scope capacity overflow", __FILE__, __LINE__);
        }
        pthread_t *nt = (pthread_t *)realloc(sc->threads, ncap * sizeof(pthread_t));
        if (!nt) {
            lm_det_tasks[cid].state = LM_DET_UNUSED;
            pthread_mutex_unlock(&lm_det_mu);
            lm_trap_at("out of memory", __FILE__, __LINE__);
        }
        sc->threads = nt;
        int *ni = (int *)realloc(sc->task_ids, ncap * sizeof(int));
        if (!ni) {
            lm_det_tasks[cid].state = LM_DET_UNUSED;
            pthread_mutex_unlock(&lm_det_mu);
            lm_trap_at("out of memory", __FILE__, __LINE__);
        }
        sc->task_ids = ni;
        sc->cap = ncap;
    }

    lm_det_spawn_arg *sa = (lm_det_spawn_arg *)malloc(sizeof(lm_det_spawn_arg));
    if (!sa) {
        pthread_mutex_unlock(&lm_det_mu);
        lm_trap_at("out of memory", __FILE__, __LINE__);
    }
    sa->fn = fn;
    sa->arg = arg;
    sa->task_id = cid;
    sa->scope = sc;

    sc->task_ids[sc->count] = cid;
    sc->active_count++;
    int rc = pthread_create(&sc->threads[sc->count], NULL, lm_det_trampoline, sa);
    if (rc != 0) {
        free(sa);
        sc->active_count--;
        lm_det_tasks[cid].state = LM_DET_UNUSED;
        pthread_mutex_unlock(&lm_det_mu);
        lm_trap_at("failed to spawn thread", __FILE__, __LINE__);
    }
    sc->count++;
    lm_det_yield_locked(me);
    pthread_mutex_unlock(&lm_det_mu);
}

static inline void lm_scope_join(lm_scope *sc) {
    pthread_mutex_lock(&lm_det_mu);
    lm_det_ensure_init_locked();
    int me = lm_det_tid;
    while (sc->active_count > 0) {
        lm_det_tasks[me].state = LM_DET_BLOCKED;
        lm_det_tasks[me].blocked_on = (void *)sc;
        lm_det_schedule_locked(me);
        lm_det_wait_turn_locked(me);
    }
    pthread_mutex_unlock(&lm_det_mu);

    for (size_t i = 0; i < sc->count; i++) {
        pthread_join(sc->threads[i], NULL);
    }

    pthread_mutex_lock(&lm_det_mu);
    for (size_t i = 0; i < sc->count; i++) {
        int cid = sc->task_ids[i];
        if (cid > 0 && cid < LM_DET_MAX_TASKS) {
            lm_det_tasks[cid].state = LM_DET_UNUSED;
            lm_det_tasks[cid].blocked_on = NULL;
        }
    }
    pthread_mutex_unlock(&lm_det_mu);

    free(sc->threads);
    free(sc->task_ids);
    sc->threads = NULL;
    sc->task_ids = NULL;
    sc->count = 0;
    sc->cap = 0;
}

#endif /* LUMEN_CONC_DET_H */
