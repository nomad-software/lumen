#ifndef LUMEN_CONC_OS_H
#define LUMEN_CONC_OS_H

/* =========================================================================
 * OS Concurrency Shim (default pthreads + C11 atomics)
 * ========================================================================= */

static inline void lm_conc_init(void) {}
static inline void lm_det_yield(void) {}

/* Built-in Mutex (non-reentrant: traps on same-thread re-lock; heap-boxed pthread_mutex_t so moves never copy it) */
typedef struct {
    pthread_mutex_t *mu;
} lm_mutex_base;

static inline void lm_mutex_init(lm_mutex_base *m) {
    pthread_mutex_t *p = (pthread_mutex_t *)malloc(sizeof(pthread_mutex_t));
    if (!p) lm_trap_at("out of memory", __FILE__, __LINE__);
    pthread_mutexattr_t attr;
    if (pthread_mutexattr_init(&attr) != 0) {
        free(p);
        lm_trap_at("pthread_mutexattr_init failed", __FILE__, __LINE__);
    }
    if (pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_ERRORCHECK) != 0) {
        pthread_mutexattr_destroy(&attr);
        free(p);
        lm_trap_at("pthread_mutexattr_settype failed", __FILE__, __LINE__);
    }
    int rc = pthread_mutex_init(p, &attr);
    pthread_mutexattr_destroy(&attr);
    if (rc != 0) {
        free(p);
        lm_trap_at("pthread_mutex_init failed", __FILE__, __LINE__);
    }
    m->mu = p;
}

static inline void lm_mutex_lock_raw(lm_mutex_base *m) {
    int rc = pthread_mutex_lock(m->mu);
    if (rc != 0) {
        lm_trap_at("Mutex re-entrant lock or lock failure", __FILE__, __LINE__);
    }
}

static inline void lm_mutex_unlock_raw(lm_mutex_base *m) {
    pthread_mutex_unlock(m->mu);
}

static inline void lm_mutex_destroy(lm_mutex_base *m) {
    if (m->mu != NULL) {
        pthread_mutex_destroy(m->mu);
        free(m->mu);
        m->mu = NULL;
    }
}

/* Built-in Channel (unbounded synchronized MPMC queue) */
typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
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
    if (pthread_mutex_init(&ch->mu, NULL) != 0) {
        free(ch);
        lm_trap_at("pthread_mutex_init failed", __FILE__, __LINE__);
    }
    if (pthread_cond_init(&ch->cv, NULL) != 0) {
        pthread_mutex_destroy(&ch->mu);
        free(ch);
        lm_trap_at("pthread_cond_init failed", __FILE__, __LINE__);
    }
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
    pthread_cond_destroy(&ch->cv);
    pthread_mutex_destroy(&ch->mu);
    free(ch);
}

static inline void lm_chan_sender_clone(lm_chan_state *ch) {
    pthread_mutex_lock(&ch->mu);
    if (ch->senders == SIZE_MAX) lm_trap_at("channel sender refcount overflow", __FILE__, __LINE__);
    ch->senders++;
    pthread_mutex_unlock(&ch->mu);
}

static inline void lm_chan_receiver_clone(lm_chan_state *ch) {
    pthread_mutex_lock(&ch->mu);
    if (ch->receivers == SIZE_MAX) lm_trap_at("channel receiver refcount overflow", __FILE__, __LINE__);
    ch->receivers++;
    pthread_mutex_unlock(&ch->mu);
}

static inline void lm_chan_sender_drop(lm_chan_state **chp) {
    lm_chan_state *ch = *chp;
    if (!ch) return;
    *chp = NULL;
    pthread_mutex_lock(&ch->mu);
    ch->senders--;
    bool destroy = (ch->senders == 0 && ch->receivers == 0);
    if (ch->senders == 0) pthread_cond_broadcast(&ch->cv);
    pthread_mutex_unlock(&ch->mu);
    if (destroy) lm_chan_destroy_unlocked(ch);
}

static inline void lm_chan_receiver_drop(lm_chan_state **chp) {
    lm_chan_state *ch = *chp;
    if (!ch) return;
    *chp = NULL;
    pthread_mutex_lock(&ch->mu);
    ch->receivers--;
    bool destroy = (ch->senders == 0 && ch->receivers == 0);
    pthread_mutex_unlock(&ch->mu);
    if (destroy) lm_chan_destroy_unlocked(ch);
}

static inline bool lm_chan_send(lm_chan_state *ch, const void *elem) {
    pthread_mutex_lock(&ch->mu);
    if (ch->receivers == 0) {
        pthread_mutex_unlock(&ch->mu);
        return false;
    }
    lm_chan_node *n = (lm_chan_node *)malloc(sizeof(lm_chan_node) + ch->elem_size);
    if (!n) {
        pthread_mutex_unlock(&ch->mu);
        lm_trap_at("out of memory", __FILE__, __LINE__);
    }
    n->next = NULL;
    lm_memcpy(n->data, elem, ch->elem_size);
    if (ch->tail) ch->tail->next = n;
    else ch->head = n;
    ch->tail = n;
    pthread_cond_signal(&ch->cv);
    pthread_mutex_unlock(&ch->mu);
    return true;
}

static inline bool lm_chan_recv(lm_chan_state *ch, void *out_elem) {
    pthread_mutex_lock(&ch->mu);
    while (ch->head == NULL && ch->senders > 0) {
        pthread_cond_wait(&ch->cv, &ch->mu);
    }
    if (ch->head == NULL) {
        pthread_mutex_unlock(&ch->mu);
        return false;
    }
    lm_chan_node *n = ch->head;
    ch->head = n->next;
    if (!ch->head) ch->tail = NULL;
    lm_memcpy(out_elem, n->data, ch->elem_size);
    free(n);
    pthread_mutex_unlock(&ch->mu);
    return true;
}

/* Built-in structured concurrency scope (scope / spawn) */
typedef struct {
    pthread_t *threads;
    size_t count;
    size_t cap;
} lm_scope;

static inline void lm_scope_init(lm_scope *sc) {
    sc->threads = NULL;
    sc->count = 0;
    sc->cap = 0;
}

static inline void lm_scope_spawn(lm_scope *sc, void *(*fn)(void *), void *arg) {
    if (sc->count == sc->cap) {
        if (sc->cap > SIZE_MAX / 2) lm_trap_at("scope capacity overflow", __FILE__, __LINE__);
        size_t ncap = sc->cap ? sc->cap * 2 : 4;
        if (ncap > SIZE_MAX / sizeof(pthread_t)) lm_trap_at("scope capacity overflow", __FILE__, __LINE__);
        pthread_t *nt = (pthread_t *)realloc(sc->threads, ncap * sizeof(pthread_t));
        if (!nt) lm_trap_at("out of memory", __FILE__, __LINE__);
        sc->threads = nt;
        sc->cap = ncap;
    }
    int rc = pthread_create(&sc->threads[sc->count], NULL, fn, arg);
    if (rc != 0) lm_trap_at("failed to spawn thread", __FILE__, __LINE__);
    sc->count++;
}

static inline void lm_scope_join(lm_scope *sc) {
    for (size_t i = 0; i < sc->count; i++) {
        pthread_join(sc->threads[i], NULL);
    }
    free(sc->threads);
    sc->threads = NULL;
    sc->count = 0;
    sc->cap = 0;
}

#endif /* LUMEN_CONC_OS_H */
