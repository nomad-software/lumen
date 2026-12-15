#ifndef LUMEN_RT_H
#define LUMEN_RT_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <math.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <pthread.h>
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <time.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <unistd.h>

/* =========================================================================
 * Compiler attributes and traps/panics/UB-prevention helpers
 * ========================================================================= */

#if defined(__GNUC__) || defined(__clang__)
#define LM_UNUSED __attribute__((unused))
#define LM_COLD __attribute__((cold))
#define LM_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define LM_UNUSED
#define LM_COLD
#define LM_UNLIKELY(x) (x)
#endif

static inline LM_COLD _Noreturn void lm_trap_at(const char *msg, const char *file, int line) {
    fprintf(stderr, "lumen trap at %s:%d: %s\n", file, line, msg);
    fflush(stderr);
    abort();
}

static inline LM_COLD _Noreturn void lm_panic_at(const uint8_t *ptr, size_t len, const char *file, int line) {
    fprintf(stderr, "lumen panic at %s:%d: ", file, line);
    if (len > 0 && ptr != NULL) {
        fwrite(ptr, 1, len, stderr);
    }
    fputc('\n', stderr);
    fflush(stderr);
    abort();
}

static inline void lm_loop_barrier(void) {
#if defined(__GNUC__) || defined(__clang__)
    __asm__ volatile("");
#else
    volatile int b = 0;
    (void)b;
#endif
}

static inline void lm_memcpy(void *dst, const void *src, size_t n) {
    if (n > 0) {
        memcpy(dst, src, n);
    }
}

static inline void lm_memmove(void *dst, const void *src, size_t n) {
    if (n > 0) {
        memmove(dst, src, n);
    }
}

static inline void lm_bounds_check(size_t idx, size_t len, const char *file, int line) {
    if (LM_UNLIKELY(idx >= len)) {
        lm_trap_at("index out of bounds", file, line);
    }
}

static inline void lm_slice_check(size_t start, size_t end, size_t len, const char *file, int line) {
    if (LM_UNLIKELY(start > end || end > len)) {
        lm_trap_at("slice range out of bounds", file, line);
    }
}

/* Zero-sized type placeholder (valid C11, avoids empty struct extension) */
typedef struct {
    uint8_t _zst;
} lm_zst;

static inline lm_zst lm_zst_val(void) {
    lm_zst z = {0};
    return z;
}

/* =========================================================================
 * Built-in string and byte-slice types
 * ========================================================================= */

typedef struct {
    const uint8_t *ptr;
    size_t len;
} lm_str;

typedef const char *lm_cstr;

typedef struct {
    const uint8_t *ptr;
    size_t len;
} lm_slice_const_u8;

typedef struct {
    uint8_t *ptr;
    size_t len;
} lm_slice_mut_u8;

static inline lm_str lm_str_lit(const char *s, size_t len) {
    lm_str r;
    r.ptr = (const uint8_t *)s;
    r.len = len;
    return r;
}

static inline bool lm_str_eq(lm_str a, lm_str b) {
    if (a.len != b.len) return false;
    if (a.len == 0) return true;
    return memcmp(a.ptr, b.ptr, a.len) == 0;
}

static inline bool lm_str_is_char_boundary(lm_str s, size_t idx) {
    if (idx == 0 || idx == s.len) return true;
    if (idx > s.len) return false;
    return (s.ptr[idx] & 0xC0u) != 0x80u;
}

static inline lm_str lm_str_slice(lm_str s, size_t start, size_t end, const char *file, int line) {
    if (start > end || end > s.len) {
        lm_trap_at("str slice range out of bounds", file, line);
    }
    if (!lm_str_is_char_boundary(s, start) || !lm_str_is_char_boundary(s, end)) {
        lm_trap_at("str slice not on UTF-8 character boundary", file, line);
    }
    lm_str r;
    r.ptr = (end > start) ? (s.ptr + start) : (const uint8_t *)"";
    r.len = end - start;
    return r;
}

static inline lm_slice_const_u8 lm_str_bytes(lm_str s) {
    lm_slice_const_u8 r;
    r.ptr = s.ptr;
    r.len = s.len;
    return r;
}

static inline size_t lm_cstr_len(lm_cstr s) {
    return s ? strlen(s) : 0;
}

static inline bool lm_char_from_u32(uint32_t cp, uint32_t *out) {
    if (cp <= 0x10FFFFu && !(cp >= 0xD800u && cp <= 0xDFFFu)) {
        *out = cp;
        return true;
    }
    return false;
}

static inline int lm_utf8_validate(const uint8_t *p, size_t len) {
    size_t i = 0;
    while (i < len) {
        if (p[i] < 0x80u) {
            /* 16-byte / 8-byte SWAR ASCII fast-path */
            while (i + 16 <= len) {
                uint64_t w0, w1;
                memcpy(&w0, p + i, 8);
                memcpy(&w1, p + i + 8, 8);
                if (((w0 | w1) & UINT64_C(0x8080808080808080)) != 0) break;
                i += 16;
            }
            while (i + 8 <= len) {
                uint64_t w;
                memcpy(&w, p + i, 8);
                if ((w & UINT64_C(0x8080808080808080)) != 0) break;
                i += 8;
            }
            while (i < len && p[i] < 0x80u) {
                i += 1;
            }
            if (i >= len) break;
        }
        uint8_t b0 = p[i];
        if (b0 < 0xC0u) {
            return 1; /* InvalidByte */
        } else if (b0 < 0xE0u) {
            if (i + 1 >= len) return 2; /* UnexpectedEof */
            uint8_t b1 = p[i + 1];
            if ((b1 & 0xC0u) != 0x80u) return 1;
            uint32_t cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(b1 & 0x3Fu);
            if (cp < 0x80u) return 3; /* Overlong */
            i += 2;
        } else if (b0 < 0xF0u) {
            if (i + 2 >= len) return 2;
            uint8_t b1 = p[i + 1], b2 = p[i + 2];
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) return 1;
            uint32_t cp = ((uint32_t)(b0 & 0x0Fu) << 12) | ((uint32_t)(b1 & 0x3Fu) << 6) | (uint32_t)(b2 & 0x3Fu);
            if (cp < 0x800u) return 3;
            if (cp >= 0xD800u && cp <= 0xDFFFu) return 4; /* Surrogate */
            i += 3;
        } else if (b0 < 0xF8u) {
            if (i + 3 >= len) return 2;
            uint8_t b1 = p[i + 1], b2 = p[i + 2], b3 = p[i + 3];
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) return 1;
            uint32_t cp = ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(b1 & 0x3Fu) << 12) |
                          ((uint32_t)(b2 & 0x3Fu) << 6) | (uint32_t)(b3 & 0x3Fu);
            if (cp < 0x10000u) return 3;
            if (cp > 0x10FFFFu) return 5; /* OutOfRange */
            i += 4;
        } else {
            return 1;
        }
    }
    return 0;
}

int32_t lm_rt_utf8_validate(const uint8_t *p, size_t len);

static inline uint64_t lm_f64_to_bits(double x) {
    uint64_t u = 0;
    memcpy(&u, &x, sizeof(u));
    return u;
}

static inline double lm_f64_from_bits(uint64_t u) {
    double x = 0.0;
    memcpy(&x, &u, sizeof(x));
    return x;
}

static inline uint32_t lm_f32_to_bits(float x) {
    uint32_t u = 0;
    memcpy(&u, &x, sizeof(u));
    return u;
}

static inline float lm_f32_from_bits(uint32_t u) {
    float x = 0.0f;
    memcpy(&x, &u, sizeof(x));
    return x;
}

/* =========================================================================
 * UB-free integer arithmetic, shift, division, and float-to-int casts
 * ========================================================================= */

#define LM_DEFINE_SIGNED_OPS(T, UT, SUF, TMIN, TMAX, BITS) \
static inline T lm_wrap_add_##SUF(T a, T b) { \
    return (T)((UT)a + (UT)b); \
} \
static inline T lm_wrap_sub_##SUF(T a, T b) { \
    return (T)((UT)a - (UT)b); \
} \
static inline T lm_wrap_mul_##SUF(T a, T b) { \
    return (T)((uint64_t)(UT)a * (uint64_t)(UT)b); \
} \
static inline T lm_wrap_neg_##SUF(T a) { \
    return (T)(0 - (UT)a); \
} \
static inline T lm_chk_add_##SUF(T a, T b, const char *file, int line) { \
    if ((b > 0 && a > (TMAX) - b) || (b < 0 && a < (TMIN) - b)) { \
        lm_trap_at("signed integer addition overflow", file, line); \
    } \
    return (T)((UT)a + (UT)b); \
} \
static inline T lm_chk_sub_##SUF(T a, T b, const char *file, int line) { \
    if ((b < 0 && a > (TMAX) + b) || (b > 0 && a < (TMIN) + b)) { \
        lm_trap_at("signed integer subtraction overflow", file, line); \
    } \
    return (T)((UT)a - (UT)b); \
} \
static inline T lm_chk_mul_##SUF(T a, T b, const char *file, int line) { \
    if (a > 0) { \
        if (b > 0) { if (a > (TMAX) / b) lm_trap_at("signed integer multiplication overflow", file, line); } \
        else if (b < 0) { if (b < (TMIN) / a) lm_trap_at("signed integer multiplication overflow", file, line); } \
    } else if (a < 0) { \
        if (b > 0) { if (a < (TMIN) / b) lm_trap_at("signed integer multiplication overflow", file, line); } \
        else if (b < 0) { if (a < (TMAX) / b) lm_trap_at("signed integer multiplication overflow", file, line); } \
    } \
    return (T)((uint64_t)(UT)a * (uint64_t)(UT)b); \
} \
static inline T lm_chk_neg_##SUF(T a, const char *file, int line) { \
    if (a == (TMIN)) lm_trap_at("signed integer negation overflow", file, line); \
    return (T)(0 - (UT)a); \
} \
static inline T lm_div_##SUF(T a, T b, const char *file, int line) { \
    if (b == 0) lm_trap_at("division by zero", file, line); \
    if (a == (TMIN) && b == (T)-1) lm_trap_at("signed integer division overflow", file, line); \
    return (T)(a / b); \
} \
static inline T lm_rem_##SUF(T a, T b, const char *file, int line) { \
    if (b == 0) lm_trap_at("remainder by zero", file, line); \
    if (a == (TMIN) && b == (T)-1) lm_trap_at("signed integer remainder overflow", file, line); \
    return (T)(a % b); \
} \
static inline T lm_shl_##SUF(T a, T b, bool chk, const char *file, int line) { \
    if (chk && (b < 0 || b >= (T)(BITS))) lm_trap_at("shift amount out of range", file, line); \
    unsigned sh = (unsigned)((UT)b & ((UT)(BITS) - 1u)); \
    return (T)((uint64_t)(UT)a << sh); \
} \
static inline T lm_shr_##SUF(T a, T b, bool chk, const char *file, int line) { \
    if (chk && (b < 0 || b >= (T)(BITS))) lm_trap_at("shift amount out of range", file, line); \
    unsigned sh = (unsigned)((UT)b & ((UT)(BITS) - 1u)); \
    if (a >= 0 || sh == 0) return (T)((UT)a >> sh); \
    return (T)((UT)(((UT)a >> sh) | (UT)(~((uint64_t)0) << ((BITS) - sh)))); \
}

#define LM_DEFINE_UNSIGNED_OPS(UT, SUF, UMAX, BITS) \
static inline UT lm_wrap_add_##SUF(UT a, UT b) { return (UT)(a + b); } \
static inline UT lm_wrap_sub_##SUF(UT a, UT b) { return (UT)(a - b); } \
static inline UT lm_wrap_mul_##SUF(UT a, UT b) { return (UT)((uint64_t)a * (uint64_t)b); } \
static inline UT lm_chk_add_##SUF(UT a, UT b, const char *file, int line) { \
    if (b > (UMAX) - a) lm_trap_at("unsigned integer addition overflow", file, line); \
    return (UT)(a + b); \
} \
static inline UT lm_chk_sub_##SUF(UT a, UT b, const char *file, int line) { \
    if (b > a) lm_trap_at("unsigned integer subtraction underflow", file, line); \
    return (UT)(a - b); \
} \
static inline UT lm_chk_mul_##SUF(UT a, UT b, const char *file, int line) { \
    if (b != 0 && a > (UMAX) / b) lm_trap_at("unsigned integer multiplication overflow", file, line); \
    return (UT)((uint64_t)a * (uint64_t)b); \
} \
static inline UT lm_div_##SUF(UT a, UT b, const char *file, int line) { \
    if (b == 0) lm_trap_at("division by zero", file, line); \
    return (UT)(a / b); \
} \
static inline UT lm_rem_##SUF(UT a, UT b, const char *file, int line) { \
    if (b == 0) lm_trap_at("remainder by zero", file, line); \
    return (UT)(a % b); \
} \
static inline UT lm_shl_##SUF(UT a, UT b, bool chk, const char *file, int line) { \
    if (chk && b >= (UT)(BITS)) lm_trap_at("shift amount out of range", file, line); \
    unsigned sh = (unsigned)(b & ((UT)(BITS) - 1u)); \
    return (UT)((uint64_t)a << sh); \
} \
static inline UT lm_shr_##SUF(UT a, UT b, bool chk, const char *file, int line) { \
    if (chk && b >= (UT)(BITS)) lm_trap_at("shift amount out of range", file, line); \
    unsigned sh = (unsigned)(b & ((UT)(BITS) - 1u)); \
    return (UT)(a >> sh); \
}

LM_DEFINE_SIGNED_OPS(int8_t, uint8_t, i8, INT8_MIN, INT8_MAX, 8)
LM_DEFINE_SIGNED_OPS(int16_t, uint16_t, i16, INT16_MIN, INT16_MAX, 16)
LM_DEFINE_SIGNED_OPS(int32_t, uint32_t, i32, INT32_MIN, INT32_MAX, 32)
LM_DEFINE_SIGNED_OPS(int64_t, uint64_t, i64, INT64_MIN, INT64_MAX, 64)
LM_DEFINE_SIGNED_OPS(intptr_t, uintptr_t, isize, INTPTR_MIN, INTPTR_MAX, (sizeof(intptr_t) * 8))

LM_DEFINE_UNSIGNED_OPS(uint8_t, u8, UINT8_MAX, 8)
LM_DEFINE_UNSIGNED_OPS(uint16_t, u16, UINT16_MAX, 16)
LM_DEFINE_UNSIGNED_OPS(uint32_t, u32, UINT32_MAX, 32)
LM_DEFINE_UNSIGNED_OPS(uint64_t, u64, UINT64_MAX, 64)
LM_DEFINE_UNSIGNED_OPS(size_t, usize, SIZE_MAX, (sizeof(size_t) * 8))

/* Saturating float -> integer conversions (NaN -> 0, out-of-range -> MIN/MAX) */
static inline int8_t lm_f64_to_i8(double x) {
    if (isnan(x)) return 0;
    if (x <= -128.0) return INT8_MIN;
    if (x >= 127.0) return INT8_MAX;
    return (int8_t)x;
}
static inline int16_t lm_f64_to_i16(double x) {
    if (isnan(x)) return 0;
    if (x <= -32768.0) return INT16_MIN;
    if (x >= 32767.0) return INT16_MAX;
    return (int16_t)x;
}
static inline int32_t lm_f64_to_i32(double x) {
    if (isnan(x)) return 0;
    if (x <= -2147483648.0) return INT32_MIN;
    if (x >= 2147483647.0) return INT32_MAX;
    return (int32_t)x;
}
static inline int64_t lm_f64_to_i64(double x) {
    if (isnan(x)) return 0;
    if (x < -9223372036854775808.0) return INT64_MIN;
    if (x >= 9223372036854775808.0) return INT64_MAX;
    return (int64_t)x;
}
static inline intptr_t lm_f64_to_isize(double x) {
    return (sizeof(intptr_t) == 8) ? (intptr_t)lm_f64_to_i64(x) : (intptr_t)lm_f64_to_i32(x);
}
static inline uint8_t lm_f64_to_u8(double x) {
    if (isnan(x) || x <= 0.0) return 0;
    if (x >= 255.0) return UINT8_MAX;
    return (uint8_t)x;
}
static inline uint16_t lm_f64_to_u16(double x) {
    if (isnan(x) || x <= 0.0) return 0;
    if (x >= 65535.0) return UINT16_MAX;
    return (uint16_t)x;
}
static inline uint32_t lm_f64_to_u32(double x) {
    if (isnan(x) || x <= 0.0) return 0;
    if (x >= 4294967295.0) return UINT32_MAX;
    return (uint32_t)x;
}
static inline uint64_t lm_f64_to_u64(double x) {
    if (isnan(x) || x <= 0.0) return 0;
    if (x >= 18446744073709551616.0) return UINT64_MAX;
    return (uint64_t)x;
}
static inline size_t lm_f64_to_usize(double x) {
    return (sizeof(size_t) == 8) ? (size_t)lm_f64_to_u64(x) : (size_t)lm_f64_to_u32(x);
}

/* =========================================================================
 * Allocator & Arena (thread-safe ref-counted handle; NULL == global heap)
 * ========================================================================= */

typedef struct lm_alloc_ctrl lm_alloc_ctrl;

typedef struct {
    void *(*alloc_fn)(lm_alloc_ctrl *ctrl, size_t size, size_t align);
    void *(*realloc_fn)(lm_alloc_ctrl *ctrl, void *ptr, size_t old_size, size_t new_size, size_t align);
    void (*free_fn)(lm_alloc_ctrl *ctrl, void *ptr, size_t size, size_t align);
    void (*destroy_fn)(lm_alloc_ctrl *ctrl);
} lm_alloc_vtable;

struct lm_alloc_ctrl {
    const lm_alloc_vtable *vt;
    atomic_size_t refcount;
};

typedef struct {
    lm_alloc_ctrl *ctrl; /* NULL => global allocator (zero RC overhead) */
} lm_allocator;

static inline lm_allocator lm_allocator_global(void) {
    lm_allocator a = {NULL};
    return a;
}

static inline lm_allocator lm_allocator_clone(lm_allocator a) {
    if (a.ctrl != NULL) {
        size_t cur = atomic_load_explicit(&a.ctrl->refcount, memory_order_relaxed);
        for (;;) {
            if (cur == SIZE_MAX) {
                lm_trap_at("Allocator reference count overflow", __FILE__, __LINE__);
            }
            if (atomic_compare_exchange_weak_explicit(
                    &a.ctrl->refcount, &cur, cur + 1,
                    memory_order_relaxed, memory_order_relaxed)) {
                break;
            }
        }
    }
    return a;
}

static inline void lm_allocator_drop(lm_allocator *a) {
    if (a->ctrl != NULL) {
        lm_alloc_ctrl *c = a->ctrl;
        a->ctrl = NULL;
        if (atomic_fetch_sub_explicit(&c->refcount, 1, memory_order_acq_rel) == 1) {
            c->vt->destroy_fn(c);
        }
    }
}

static inline size_t lm_next_pow2(size_t n) {
    if (n <= 1) return 1;
    if (n > (SIZE_MAX >> 1) + 1) return 0;
    n--;
    n |= n >> 1;
    n |= n >> 2;
    n |= n >> 4;
    n |= n >> 8;
    n |= n >> 16;
#if SIZE_MAX > 0xFFFFFFFFu
    n |= n >> 32;
#endif
    return n + 1;
}

static inline void *lm_global_alloc_overaligned(size_t size, size_t align) {
    size_t req_align = lm_next_pow2(align);
    if (req_align < sizeof(void *)) req_align = sizeof(void *);
    if (req_align == 0 || req_align > SIZE_MAX - sizeof(void *) ||
        size > SIZE_MAX - req_align - sizeof(void *)) {
        return NULL;
    }
    void *raw = malloc(size + req_align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + req_align - 1) & ~(uintptr_t)(req_align - 1);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static inline void lm_global_free_overaligned(void *ptr) {
    free(((void **)ptr)[-1]);
}

static inline void *lm_global_realloc_overaligned(void *ptr, size_t old_size, size_t new_size, size_t align) {
    void *np = lm_global_alloc_overaligned(new_size, align);
    if (!np) return NULL;
    if (ptr != NULL) {
        size_t cp = old_size < new_size ? old_size : new_size;
        lm_memcpy(np, ptr, cp);
        lm_global_free_overaligned(ptr);
    }
    return np;
}

static inline void *lm_alloc_raw(lm_allocator a, size_t size, size_t align) {
    if (size == 0) return NULL;
    void *p = NULL;
    if (a.ctrl == NULL) {
        if (align <= _Alignof(max_align_t)) {
            p = malloc(size);
        } else {
            p = lm_global_alloc_overaligned(size, align);
        }
    } else {
        p = a.ctrl->vt->alloc_fn(a.ctrl, size, align);
    }
    if (!p) lm_trap_at("out of memory", __FILE__, __LINE__);
    return p;
}

static inline void *lm_try_alloc_raw(lm_allocator a, size_t size, size_t align) {
    if (size == 0) return NULL;
    if (a.ctrl == NULL) {
        if (align <= _Alignof(max_align_t)) return malloc(size);
        return lm_global_alloc_overaligned(size, align);
    }
    return a.ctrl->vt->alloc_fn(a.ctrl, size, align);
}

static inline void lm_free_raw(lm_allocator a, void *ptr, size_t size, size_t align) {
    if (ptr == NULL) return;
    if (a.ctrl == NULL) {
        if (align <= _Alignof(max_align_t)) free(ptr);
        else lm_global_free_overaligned(ptr);
    } else {
        a.ctrl->vt->free_fn(a.ctrl, ptr, size, align);
    }
}

static inline void *lm_try_realloc_raw(lm_allocator a, void *ptr, size_t old_size, size_t new_size, size_t align) {
    if (new_size == 0) {
        lm_free_raw(a, ptr, old_size, align);
        return NULL;
    }
    if (a.ctrl == NULL) {
        if (align <= _Alignof(max_align_t)) return realloc(ptr, new_size);
        return lm_global_realloc_overaligned(ptr, old_size, new_size, align);
    }
    return a.ctrl->vt->realloc_fn(a.ctrl, ptr, old_size, new_size, align);
}

static inline void *lm_realloc_raw(lm_allocator a, void *ptr, size_t old_size, size_t new_size, size_t align) {
    if (new_size == 0) {
        lm_free_raw(a, ptr, old_size, align);
        return NULL;
    }
    void *p = NULL;
    if (a.ctrl == NULL) {
        if (align <= _Alignof(max_align_t)) p = realloc(ptr, new_size);
        else p = lm_global_realloc_overaligned(ptr, old_size, new_size, align);
    } else {
        p = a.ctrl->vt->realloc_fn(a.ctrl, ptr, old_size, new_size, align);
    }
    if (!p) lm_trap_at("out of memory", __FILE__, __LINE__);
    return p;
}

uint8_t *lm_alloc_try_bytes(const lm_allocator *a, size_t size, size_t align);
void lm_alloc_free_bytes(const lm_allocator *a, uint8_t *ptr, size_t size, size_t align);
void lm_bytes_zero(uint8_t *dst, size_t n);
int32_t lm_rt_memcmp(const uint8_t *a, const uint8_t *b, size_t n);
bool lm_rt_memeq(const uint8_t *a, const uint8_t *b, size_t n);
size_t lm_rt_memchr(const uint8_t *h, size_t len, uint8_t b);
size_t lm_rt_memrchr(const uint8_t *h, size_t len, uint8_t b);
size_t lm_rt_memfind(const uint8_t *h, size_t h_len, const uint8_t *n, size_t n_len);
size_t lm_rt_memrfind(const uint8_t *h, size_t h_len, const uint8_t *n, size_t n_len);

/* Built-in Arena backed by lm_alloc_ctrl */
typedef struct lm_arena_chunk {
    struct lm_arena_chunk *next;
    size_t cap;
    size_t used;
    uint8_t data[];
} lm_arena_chunk;

typedef struct {
    lm_alloc_ctrl base;
    pthread_mutex_t mu;
    lm_arena_chunk *head;
    lm_arena_chunk *first;
    size_t default_cap;
} lm_arena_ctrl;

extern const lm_alloc_vtable lm_arena_vtable;

typedef struct {
    lm_allocator handle;
} lm_arena;

static inline lm_arena lm_arena_new(size_t initial_cap) {
    if (initial_cap < 4096) initial_cap = 4096;
    lm_arena_ctrl *ac = (lm_arena_ctrl *)malloc(sizeof(lm_arena_ctrl));
    if (!ac) lm_trap_at("out of memory", __FILE__, __LINE__);
    ac->base.vt = &lm_arena_vtable;
    atomic_init(&ac->base.refcount, 1);
    if (pthread_mutex_init(&ac->mu, NULL) != 0) {
        free(ac);
        lm_trap_at("pthread_mutex_init failed", __FILE__, __LINE__);
    }
    ac->head = NULL;
    ac->first = NULL;
    ac->default_cap = initial_cap;
    lm_arena a;
    a.handle.ctrl = &ac->base;
    return a;
}

static inline lm_allocator lm_arena_allocator(const lm_arena *a) {
    return lm_allocator_clone(a->handle);
}

static inline void lm_arena_reset(lm_arena *a) {
    if (!a->handle.ctrl) return;
    lm_arena_ctrl *ac = (lm_arena_ctrl *)a->handle.ctrl;
    if (atomic_load_explicit(&ac->base.refcount, memory_order_acquire) != 1) {
        lm_trap_at("cannot reset Arena while allocations or Allocator handles are still live", __FILE__, __LINE__);
    }
    pthread_mutex_lock(&ac->mu);
    lm_arena_chunk *first = ac->first;
    lm_arena_chunk *ch = ac->head;
    while (ch) {
        lm_arena_chunk *next = ch->next;
        if (ch != first) {
            free(ch);
        }
        ch = next;
    }
    if (first) {
        first->used = 0;
        first->next = NULL;
        ac->head = first;
    } else {
        ac->head = NULL;
    }
    pthread_mutex_unlock(&ac->mu);
}

static inline void lm_arena_drop(lm_arena *a) {
    lm_allocator_drop(&a->handle);
}

/* =========================================================================
 * Built-in String (owned growable UTF-8 string)
 * ========================================================================= */

typedef struct {
    uint8_t *ptr;
    size_t len;
    size_t cap;
    lm_allocator alloc;
} lm_string;

static inline lm_string lm_string_new_in(lm_allocator alloc) {
    lm_string s;
    s.ptr = NULL;
    s.len = 0;
    s.cap = 0;
    s.alloc = alloc;
    return s;
}

static inline lm_string lm_string_new(void) {
    return lm_string_new_in(lm_allocator_global());
}

static inline lm_string lm_string_with_cap(size_t cap) {
    lm_string s = lm_string_new();
    if (cap > 0) {
        s.ptr = (uint8_t *)lm_alloc_raw(s.alloc, cap, 1);
        s.cap = cap;
    }
    return s;
}

static inline void lm_string_reserve(lm_string *s, size_t extra) {
    if (extra > SIZE_MAX - s->len) {
        lm_trap_at("string capacity overflow", __FILE__, __LINE__);
    }
    size_t need = s->len + extra;
    if (need <= s->cap) return;
    size_t ncap = (s->cap > SIZE_MAX / 2) ? need : (s->cap ? s->cap * 2 : 16);
    if (ncap < need) ncap = need;
    s->ptr = (uint8_t *)lm_realloc_raw(s->alloc, s->ptr, s->cap, ncap, 1);
    s->cap = ncap;
}

static inline void lm_string_push_str(lm_string *s, lm_str add) {
    if (add.len == 0) return;
    lm_string_reserve(s, add.len);
    lm_memcpy(s->ptr + s->len, add.ptr, add.len);
    s->len += add.len;
}

static inline size_t lm_utf8_encode_cp(uint32_t cp, uint8_t buf[4]) {
    if (cp <= 0x7Fu) {
        buf[0] = (uint8_t)cp;
        return 1;
    } else if (cp <= 0x7FFu) {
        buf[0] = (uint8_t)(0xC0u | (cp >> 6));
        buf[1] = (uint8_t)(0x80u | (cp & 0x3Fu));
        return 2;
    } else if (cp <= 0xFFFFu) {
        buf[0] = (uint8_t)(0xE0u | (cp >> 12));
        buf[1] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
        buf[2] = (uint8_t)(0x80u | (cp & 0x3Fu));
        return 3;
    } else {
        buf[0] = (uint8_t)(0xF0u | (cp >> 18));
        buf[1] = (uint8_t)(0x80u | ((cp >> 12) & 0x3Fu));
        buf[2] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
        buf[3] = (uint8_t)(0x80u | (cp & 0x3Fu));
        return 4;
    }
}

static inline void lm_string_push_char(lm_string *s, uint32_t cp) {
    uint8_t buf[4];
    size_t n = lm_utf8_encode_cp(cp, buf);
    lm_string_reserve(s, n);
    lm_memcpy(s->ptr + s->len, buf, n);
    s->len += n;
}

static inline lm_string lm_string_from_in(lm_allocator alloc, lm_str src) {
    lm_string s = lm_string_new_in(alloc);
    lm_string_push_str(&s, src);
    return s;
}

static inline lm_string lm_string_from(lm_str src) {
    return lm_string_from_in(lm_allocator_global(), src);
}

static inline lm_str lm_string_as_str(const lm_string *s) {
    lm_str r;
    r.ptr = s->ptr ? s->ptr : (const uint8_t *)"";
    r.len = s->len;
    return r;
}

static inline lm_string lm_string_clone(const lm_string *s) {
    return lm_string_from_in(lm_allocator_clone(s->alloc), lm_string_as_str(s));
}

static inline void lm_string_clear(lm_string *s) {
    s->len = 0;
}

static inline void lm_string_drop(lm_string *s) {
    if (s->ptr != NULL) {
        lm_free_raw(s->alloc, s->ptr, s->cap, 1);
        s->ptr = NULL;
    }
    s->len = 0;
    s->cap = 0;
    lm_allocator_drop(&s->alloc);
}

/* =========================================================================
 * Built-in Rc header (non-atomic, traps on overflow)
 * ========================================================================= */

typedef struct {
    size_t count;
    lm_allocator alloc;
} lm_rc_hdr;

static inline void lm_rc_inc(lm_rc_hdr *h) {
    if (h->count == SIZE_MAX) {
        lm_trap_at("Rc reference count overflow", __FILE__, __LINE__);
    }
    h->count++;
}

/* =========================================================================
 * Swappable Concurrency Shim (OS pthreads vs deterministic scheduler)
 * ========================================================================= */

/* Shared Channel node & destructor function pointer */
typedef struct lm_chan_node {
    struct lm_chan_node *next;
    _Alignas(max_align_t) uint8_t data[];
} lm_chan_node;

typedef void (*lm_drop_fn)(void *);

#ifdef LUMEN_DETERMINISTIC
#include "lumen_conc_det.h"
#else
#include "lumen_conc_os.h"
#endif

/* =========================================================================
 * Built-in compile-time-checked formatting helpers (sprintf/bprintf/printf)
 * ========================================================================= */

typedef struct {
    uint8_t *ptr;
    size_t len;
    size_t pos;
    bool overflow;
} lm_fmt_buf;

typedef struct { lm_string *out; } lm_fmt_str_w;
typedef struct { lm_fmt_buf *buf; } lm_fmt_buf_w;
typedef struct { FILE *fp; } lm_fmt_file_w;

static inline void lm_fmt_buf_write(lm_fmt_buf *b, lm_str s) {
    if (b->overflow || s.len == 0) return;
    if (s.len > b->len - b->pos) {
        b->overflow = true;
        return;
    }
    lm_memcpy(b->ptr + b->pos, s.ptr, s.len);
    b->pos += s.len;
}

static inline void lm_fmt_file_write(FILE *f, lm_str s) {
    if (s.len > 0 && s.ptr) fwrite(s.ptr, 1, s.len, f);
}

static LM_UNUSED const char lm_dec_digits2[201] =
    "0001020304050607080910111213141516171819"
    "2021222324252627282930313233343536373839"
    "4041424344454647484950515253545556575859"
    "6061626364656667686970717273747576777879"
    "8081828384858687888990919293949596979899";

static inline char *lm_fmt_u64_into(uint64_t v, char *end) {
    char *p = end;
    while (v >= 100u) {
        uint64_t q = v / 100u;
        size_t r = (size_t)(v - q * 100u) * 2u;
        v = q;
        p -= 2;
        p[0] = lm_dec_digits2[r];
        p[1] = lm_dec_digits2[r + 1u];
    }
    if (v >= 10u) {
        size_t r = (size_t)v * 2u;
        p -= 2;
        p[0] = lm_dec_digits2[r];
        p[1] = lm_dec_digits2[r + 1u];
    } else {
        *--p = (char)('0' + v);
    }
    return p;
}

static inline lm_str lm_fmt_u64_buf(uint64_t v, char buf[32]) {
    char *end = buf + 32;
    char *p = lm_fmt_u64_into(v, end);
    return lm_str_lit(p, (size_t)(end - p));
}

static inline lm_str lm_fmt_i64_buf(int64_t v, char buf[32]) {
    char *end = buf + 32;
    if (v >= 0) {
        char *p = lm_fmt_u64_into((uint64_t)v, end);
        return lm_str_lit(p, (size_t)(end - p));
    }
    uint64_t uv = (uint64_t)0 - (uint64_t)v;
    char *p = lm_fmt_u64_into(uv, end);
    *--p = '-';
    return lm_str_lit(p, (size_t)(end - p));
}

static inline lm_str lm_fmt_hex_buf(uint64_t v, bool upper, char buf[32]) {
    const char *hex = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char *end = buf + 32;
    char *p = end;
    do {
        *--p = hex[v & 0xFu];
        v >>= 4;
    } while (v != 0u);
    return lm_str_lit(p, (size_t)(end - p));
}

static inline lm_str lm_fmt_f64_buf(double v, char buf[64]) {
    int n = snprintf(buf, 64, "%g", v);
    size_t len = 0;
    if (n > 0) {
        len = (size_t)n >= 64 ? 63 : (size_t)n;
    }
    return lm_str_lit(buf, len);
}

static inline lm_str lm_fmt_bool_str(bool v) {
    return v ? lm_str_lit("true", 4) : lm_str_lit("false", 5);
}

static inline lm_str lm_fmt_char_buf(uint32_t cp, char buf[4]) {
    size_t n = lm_utf8_encode_cp(cp, (uint8_t *)buf);
    return lm_str_lit(buf, n);
}

/* =========================================================================
 * Process argv storage initialized by generated main()
 * ========================================================================= */

extern int lm_g_argc;
extern char **lm_g_argv;

static inline void lm_sys_init_args(int argc, char **argv) {
    lm_g_argc = argc;
    lm_g_argv = argv;
}

/* =========================================================================
 * Public Runtime Function Declarations (single-TU & multi-TU safe)
 * ========================================================================= */

/* Custom Allocators (std.alloc) */
lm_allocator lm_alloc_fixed_new(uint8_t *buf, size_t cap);
lm_allocator lm_alloc_fixed_owned_new(size_t cap);
void lm_alloc_fixed_reset(const lm_allocator *a);
void lm_alloc_fixed_check_unique(const lm_allocator *a);
size_t lm_alloc_fixed_used(const lm_allocator *a);
lm_allocator lm_alloc_aligned_new(const lm_allocator *parent, size_t min_align);
lm_allocator lm_alloc_freelist_new(size_t initial_cap);
lm_allocator lm_alloc_fallback_new(const lm_allocator *primary, const lm_allocator *secondary);
lm_allocator lm_alloc_tracking_new(const lm_allocator *parent);
void lm_alloc_tracking_stats(const lm_allocator *a, uint64_t *allocs, uint64_t *frees,
                             uint64_t *b_alloc, uint64_t *b_freed, uint64_t *live, uint64_t *peak);

/* POSIX / OS / I/O / FS / Time / Process / Signal / Net / Crypto Runtime Helpers */
int32_t lm_rt_errno(void);
void lm_rt_strerror(int32_t err, lm_string *out);
int64_t lm_rt_fd_read(int32_t fd, lm_slice_mut_u8 buf);
int64_t lm_rt_fd_write(int32_t fd, lm_slice_const_u8 data);
int64_t lm_rt_sock_write(int32_t fd, lm_slice_const_u8 data);
int32_t lm_rt_fd_close(int32_t fd);
int64_t lm_rt_fd_seek(int32_t fd, int64_t off, int32_t whence);
int32_t lm_rt_fd_sync(int32_t fd);
int32_t lm_rt_fd_truncate(int32_t fd, uint64_t size);
int32_t lm_rt_fd_flush_stdio(int32_t fd);
int32_t lm_rt_poll_two_fds(int32_t fd1, int32_t fd2);
int32_t lm_rt_fs_open(lm_slice_const_u8 path, int32_t mode);
int32_t lm_rt_fs_stat(lm_slice_const_u8 path, bool follow, uint64_t *out_size, uint32_t *out_mode,
                      int64_t *out_mtime, bool *out_is_file, bool *out_is_dir, bool *out_is_symlink);
int32_t lm_rt_fs_fstat(int32_t fd, uint64_t *out_size, uint32_t *out_mode,
                       int64_t *out_mtime, bool *out_is_file, bool *out_is_dir);
bool lm_rt_fs_exists(lm_slice_const_u8 path);
int32_t lm_rt_fs_mkdir(lm_slice_const_u8 path, uint32_t mode);
int32_t lm_rt_fs_remove(lm_slice_const_u8 path);
int32_t lm_rt_fs_rename(lm_slice_const_u8 old_p, lm_slice_const_u8 new_p);
int32_t lm_rt_fs_symlink(lm_slice_const_u8 target, lm_slice_const_u8 link_p);
int32_t lm_rt_fs_readlink(lm_slice_const_u8 path, lm_string *out);
int32_t lm_rt_fs_chmod(lm_slice_const_u8 path, uint32_t mode);
int32_t lm_rt_fs_readdir_nul(lm_slice_const_u8 path, lm_string *out);
uint8_t *lm_rt_fs_mmap(int32_t fd, size_t len, bool writable);
int32_t lm_rt_fs_munmap(uint8_t *ptr, size_t len);
int32_t lm_rt_fs_mktemp(lm_slice_const_u8 prefix, lm_string *out_path);
int32_t lm_rt_argc(void);
bool lm_rt_argv(int32_t idx, lm_string *out);
bool lm_rt_getenv(lm_slice_const_u8 key, lm_string *out);
int32_t lm_rt_setenv(lm_slice_const_u8 key, lm_slice_const_u8 val);
bool lm_rt_cwd(lm_string *out);
int64_t lm_rt_pid(void);
int32_t lm_rt_getrandom(lm_slice_mut_u8 dst);
uint64_t lm_rt_monotonic_ns(void);
int64_t lm_rt_realtime_secs(void);
void lm_rt_sleep_ns(uint64_t ns);
void lm_rt_black_box(const uint8_t *p);
int64_t lm_rt_proc_spawn(lm_slice_const_u8 args_nul, lm_slice_const_u8 env_nul, bool clear_env,
                         lm_slice_const_u8 cwd_s, bool pipe_in, bool pipe_out, bool pipe_err,
                         int32_t *out_stdin_fd, int32_t *out_stdout_fd, int32_t *out_stderr_fd);
int32_t lm_rt_proc_wait(int64_t pid, int32_t *out_code, int32_t *out_sig);
int32_t lm_rt_proc_try_wait(int64_t pid, int32_t *out_code, int32_t *out_sig);
int32_t lm_rt_proc_kill(int64_t pid, int32_t sig);
int32_t lm_rt_sig_num(int32_t which);
int32_t lm_rt_sig_listen(int32_t sig, int32_t *out_read_fd, int32_t *out_write_fd);
int32_t lm_rt_sig_recv(int32_t read_fd);
void lm_rt_sig_close(int32_t sig, int32_t read_fd, int32_t write_fd);
int32_t lm_rt_sig_raise_self(int32_t sig);
size_t lm_rt_cpu_count(void);
lm_str lm_rt_os_name(void);
lm_str lm_rt_arch_name(void);
bool lm_rt_parse_f64(lm_slice_const_u8 s, double *out);
bool lm_rt_parse_f32(lm_slice_const_u8 s, float *out);
void lm_rt_fmt_f64(double v, lm_string *out);
int64_t lm_rt_fmt_f64_buf(double v, lm_slice_mut_u8 dst);
int64_t lm_rt_fork_quiet(void);
void lm_rt_exit_raw(int32_t code);
bool lm_rt_wait_trapped(int64_t pid);
void lm_rt_zeroize(lm_slice_mut_u8 buf);
bool lm_rt_consttime_equal(lm_slice_const_u8 a, lm_slice_const_u8 b);
uint8_t lm_rt_consttime_select_u8(uint8_t cond, uint8_t a, uint8_t b);
uint64_t lm_rt_realtime_ms(void);
int32_t lm_rt_net_resolve(lm_slice_const_u8 host, lm_string *out_lines);
int32_t lm_rt_tcp_connect(lm_slice_const_u8 host, uint16_t port);
int32_t lm_rt_tcp_bind(lm_slice_const_u8 host, uint16_t port);
int32_t lm_rt_tcp_accept(int32_t listen_fd);
uint16_t lm_rt_sock_local_port(int32_t fd);
int32_t lm_rt_sock_set_timeout_ms(int32_t fd, uint64_t ms);
int32_t lm_rt_udp_bind(lm_slice_const_u8 host, uint16_t port);
int64_t lm_rt_udp_send_to(int32_t fd, lm_slice_const_u8 data, lm_slice_const_u8 host, uint16_t port);
int64_t lm_rt_udp_recv_from(int32_t fd, lm_slice_mut_u8 buf, lm_string *out_host, uint16_t *out_port);

/* =========================================================================
 * Runtime Implementation (define LUMEN_RT_IMPLEMENTATION in exactly one TU)
 * ========================================================================= */
#ifdef LUMEN_RT_IMPLEMENTATION

int lm_g_argc = 0;
char **lm_g_argv = NULL;

int32_t lm_rt_utf8_validate(const uint8_t *p, size_t len) {
    return (int32_t)lm_utf8_validate(p, len);
}

uint8_t *lm_alloc_try_bytes(const lm_allocator *a, size_t size, size_t align) {
    return (uint8_t *)lm_try_alloc_raw(*a, size, align);
}

void lm_alloc_free_bytes(const lm_allocator *a, uint8_t *ptr, size_t size, size_t align) {
    lm_free_raw(*a, ptr, size, align);
}

void lm_bytes_zero(uint8_t *dst, size_t n) {
    if (n > 0) memset(dst, 0, n);
}

int32_t lm_rt_memcmp(const uint8_t *a, const uint8_t *b, size_t n) {
    if (n == 0) return 0;
    int r = memcmp(a, b, n);
    return (r < 0) ? -1 : (r > 0 ? 1 : 0);
}

bool lm_rt_memeq(const uint8_t *a, const uint8_t *b, size_t n) {
    if (n == 0) return true;
    return memcmp(a, b, n) == 0;
}

size_t lm_rt_memchr(const uint8_t *h, size_t len, uint8_t b) {
    if (len == 0) return len;
    const uint8_t *found = (const uint8_t *)memchr(h, (int)b, len);
    return found ? (size_t)(found - h) : len;
}

size_t lm_rt_memrchr(const uint8_t *h, size_t len, uint8_t b) {
    size_t i = len;
    while (i > 0) {
        i -= 1;
        if (h[i] == b) return i;
    }
    return len;
}

size_t lm_rt_memfind(const uint8_t *h, size_t h_len, const uint8_t *n, size_t n_len) {
    if (n_len == 0) return 0;
    if (n_len > h_len) return h_len;
    if (n_len == 1) return lm_rt_memchr(h, h_len, n[0]);
    uint8_t first = n[0];
    uint8_t last = n[n_len - 1];
    size_t max_start = h_len - n_len;
    size_t pos = 0;
    while (pos <= max_start) {
        const uint8_t *m = (const uint8_t *)memchr(h + pos, (int)first, max_start - pos + 1);
        if (!m) return h_len;
        size_t off = (size_t)(m - h);
        if (h[off + n_len - 1] == last &&
            (n_len == 2 || memcmp(m + 1, n + 1, n_len - 2) == 0)) {
            return off;
        }
        pos = off + 1;
    }
    return h_len;
}

size_t lm_rt_memrfind(const uint8_t *h, size_t h_len, const uint8_t *n, size_t n_len) {
    if (n_len == 0 || n_len > h_len) return h_len;
    if (n_len == 1) return lm_rt_memrchr(h, h_len, n[0]);
    uint8_t first = n[0];
    uint8_t last = n[n_len - 1];
    size_t i = h_len - n_len + 1;
    while (i > 0) {
        i -= 1;
        if (h[i] == first && h[i + n_len - 1] == last &&
            (n_len == 2 || memcmp(h + i + 1, n + 1, n_len - 2) == 0)) {
            return i;
        }
    }
    return h_len;
}

/* Built-in Arena vtable implementation */
static void *lm_arena_alloc_fn(lm_alloc_ctrl *c, size_t size, size_t align) {
    lm_arena_ctrl *ac = (lm_arena_ctrl *)c;
    if (align < sizeof(void *)) align = sizeof(void *);
    align = lm_next_pow2(align);
    if (align == 0 || size > SIZE_MAX - align) return NULL;
    pthread_mutex_lock(&ac->mu);
    lm_arena_chunk *ch = ac->head;
    if (ch != NULL) {
        uintptr_t cur = (uintptr_t)(ch->data + ch->used);
        if (cur <= UINTPTR_MAX - (align - 1)) {
            uintptr_t aligned = (cur + align - 1) & ~(uintptr_t)(align - 1);
            size_t pad = (size_t)(aligned - cur);
            if (pad <= ch->cap - ch->used && size <= ch->cap - ch->used - pad) {
                void *p = ch->data + ch->used + pad;
                ch->used += pad + size;
                pthread_mutex_unlock(&ac->mu);
                return p;
            }
        }
    }
    size_t need = size + align;
    size_t cap = ac->default_cap;
    if (cap < need) cap = need;
    if (cap > SIZE_MAX - sizeof(lm_arena_chunk)) {
        pthread_mutex_unlock(&ac->mu);
        return NULL;
    }
    lm_arena_chunk *nch = (lm_arena_chunk *)malloc(sizeof(lm_arena_chunk) + cap);
    if (!nch) {
        pthread_mutex_unlock(&ac->mu);
        return NULL;
    }
    uintptr_t base_addr = (uintptr_t)nch->data;
    if (base_addr > UINTPTR_MAX - (align - 1)) {
        free(nch);
        pthread_mutex_unlock(&ac->mu);
        return NULL;
    }
    uintptr_t aligned = (base_addr + align - 1) & ~(uintptr_t)(align - 1);
    size_t pad = (size_t)(aligned - base_addr);
    nch->next = ac->head;
    nch->cap = cap;
    nch->used = pad + size;
    ac->head = nch;
    if (!ac->first) ac->first = nch;
    void *p = nch->data + pad;
    pthread_mutex_unlock(&ac->mu);
    return p;
}

static void *lm_arena_realloc_fn(lm_alloc_ctrl *c, void *ptr, size_t old_size, size_t new_size, size_t align) {
    void *np = lm_arena_alloc_fn(c, new_size, align);
    if (!np) return NULL;
    if (ptr != NULL) {
        size_t cp = old_size < new_size ? old_size : new_size;
        lm_memcpy(np, ptr, cp);
    }
    return np;
}

static void lm_arena_free_fn(lm_alloc_ctrl *c, void *ptr, size_t size, size_t align) {
    (void)c; (void)ptr; (void)size; (void)align;
}

static void lm_arena_destroy_fn(lm_alloc_ctrl *c) {
    lm_arena_ctrl *ac = (lm_arena_ctrl *)c;
    lm_arena_chunk *ch = ac->head;
    while (ch) {
        lm_arena_chunk *next = ch->next;
        free(ch);
        ch = next;
    }
    pthread_mutex_destroy(&ac->mu);
    free(ac);
}

const lm_alloc_vtable lm_arena_vtable = {
    lm_arena_alloc_fn,
    lm_arena_realloc_fn,
    lm_arena_free_fn,
    lm_arena_destroy_fn
};

/* Custom Allocators (std.alloc) */
typedef struct {
    lm_alloc_ctrl base;
    uint8_t *buf;
    size_t cap;
    _Atomic size_t used;
    bool owns_buf;
} lm_fixed_alloc_ctrl;

static void *lm_fixed_alloc_fn(lm_alloc_ctrl *c, size_t size, size_t align) {
    lm_fixed_alloc_ctrl *fc = (lm_fixed_alloc_ctrl *)c;
    if (LM_UNLIKELY(!fc->buf)) return NULL;
    if (align < 1) align = 1;
    if (LM_UNLIKELY((align & (align - 1)) != 0)) {
        align = lm_next_pow2(align);
        if (align == 0) return NULL;
    }
    size_t cur = atomic_load_explicit(&fc->used, memory_order_relaxed);
    for (;;) {
        uintptr_t base_addr = (uintptr_t)(fc->buf + cur);
        if (LM_UNLIKELY(base_addr > UINTPTR_MAX - (align - 1))) {
            return NULL;
        }
        uintptr_t aligned = (base_addr + align - 1) & ~(uintptr_t)(align - 1);
        size_t pad = (size_t)(aligned - base_addr);
        if (LM_UNLIKELY(pad > fc->cap - cur || size > fc->cap - cur - pad)) {
            return NULL;
        }
        size_t next = cur + pad + size;
        if (atomic_compare_exchange_weak_explicit(
                &fc->used, &cur, next, memory_order_acq_rel, memory_order_relaxed)) {
            return fc->buf + cur + pad;
        }
    }
}

static void *lm_fixed_realloc_fn(lm_alloc_ctrl *c, void *ptr, size_t old_size, size_t new_size, size_t align) {
    lm_fixed_alloc_ctrl *fc = (lm_fixed_alloc_ctrl *)c;
    if (ptr != NULL && fc->buf != NULL && new_size >= old_size) {
        size_t a = align < 1 ? 1 : align;
        if ((a & (a - 1)) == 0 && ((uintptr_t)ptr & (a - 1)) == 0) {
            uintptr_t p_addr = (uintptr_t)ptr;
            uintptr_t b_addr = (uintptr_t)fc->buf;
            if (p_addr >= b_addr && p_addr - b_addr <= fc->cap) {
                size_t off = (size_t)(p_addr - b_addr);
                if (old_size <= fc->cap - off) {
                    size_t expect = off + old_size;
                    size_t delta = new_size - old_size;
                    if (delta <= fc->cap - expect) {
                        size_t cur = expect;
                        if (atomic_compare_exchange_strong_explicit(
                                &fc->used, &cur, expect + delta,
                                memory_order_acq_rel, memory_order_relaxed)) {
                            return ptr;
                        }
                    }
                }
            }
        }
    }
    void *np = lm_fixed_alloc_fn(c, new_size, align);
    if (!np) return NULL;
    if (ptr != NULL) {
        size_t cp = old_size < new_size ? old_size : new_size;
        lm_memcpy(np, ptr, cp);
    }
    return np;
}

static void lm_fixed_free_fn(lm_alloc_ctrl *c, void *ptr, size_t size, size_t align) {
    (void)c; (void)ptr; (void)size; (void)align;
}

static void lm_fixed_destroy_fn(lm_alloc_ctrl *c) {
    lm_fixed_alloc_ctrl *fc = (lm_fixed_alloc_ctrl *)c;
    if (fc->owns_buf && fc->buf) {
        free(fc->buf);
    }
    free(fc);
}

static const lm_alloc_vtable lm_fixed_vtable = {
    lm_fixed_alloc_fn, lm_fixed_realloc_fn, lm_fixed_free_fn, lm_fixed_destroy_fn
};

lm_allocator lm_alloc_fixed_new(uint8_t *buf, size_t cap) {
    lm_fixed_alloc_ctrl *fc = (lm_fixed_alloc_ctrl *)malloc(sizeof(lm_fixed_alloc_ctrl));
    if (!fc) lm_trap_at("out of memory", __FILE__, __LINE__);
    fc->base.vt = &lm_fixed_vtable;
    atomic_init(&fc->base.refcount, 1);
    fc->buf = buf;
    fc->cap = cap;
    atomic_init(&fc->used, 0);
    fc->owns_buf = false;
    lm_allocator a;
    a.ctrl = &fc->base;
    return a;
}

lm_allocator lm_alloc_fixed_owned_new(size_t cap) {
    uint8_t *buf = NULL;
    if (cap > 0) {
        buf = (uint8_t *)malloc(cap);
        if (!buf) lm_trap_at("out of memory", __FILE__, __LINE__);
    }
    lm_fixed_alloc_ctrl *fc = (lm_fixed_alloc_ctrl *)malloc(sizeof(lm_fixed_alloc_ctrl));
    if (!fc) {
        free(buf);
        lm_trap_at("out of memory", __FILE__, __LINE__);
    }
    fc->base.vt = &lm_fixed_vtable;
    atomic_init(&fc->base.refcount, 1);
    fc->buf = buf;
    fc->cap = cap;
    atomic_init(&fc->used, 0);
    fc->owns_buf = true;
    lm_allocator a;
    a.ctrl = &fc->base;
    return a;
}

void lm_alloc_fixed_reset(const lm_allocator *a) {
    if (!a || !a->ctrl || a->ctrl->vt != &lm_fixed_vtable) return;
    lm_fixed_alloc_ctrl *fc = (lm_fixed_alloc_ctrl *)a->ctrl;
    if (atomic_load_explicit(&fc->base.refcount, memory_order_acquire) != 1) {
        lm_trap_at("cannot reset FixedBufferAllocator while allocations or Allocator handles are still live", __FILE__, __LINE__);
    }
    atomic_store_explicit(&fc->used, 0, memory_order_release);
}

void lm_alloc_fixed_check_unique(const lm_allocator *a) {
    if (!a || !a->ctrl || a->ctrl->vt != &lm_fixed_vtable) return;
    lm_fixed_alloc_ctrl *fc = (lm_fixed_alloc_ctrl *)a->ctrl;
    if (atomic_load_explicit(&fc->base.refcount, memory_order_acquire) != 1) {
        lm_trap_at("FixedBufferAllocator handle or allocation escaped withFixedBuffer scope", __FILE__, __LINE__);
    }
}

size_t lm_alloc_fixed_used(const lm_allocator *a) {
    if (!a || !a->ctrl || a->ctrl->vt != &lm_fixed_vtable) return 0;
    lm_fixed_alloc_ctrl *fc = (lm_fixed_alloc_ctrl *)a->ctrl;
    return atomic_load_explicit(&fc->used, memory_order_acquire);
}

typedef struct {
    lm_alloc_ctrl base;
    lm_allocator parent;
    size_t min_align;
} lm_aligned_alloc_ctrl;

static void *lm_aligned_alloc_fn(lm_alloc_ctrl *c, size_t size, size_t align) {
    lm_aligned_alloc_ctrl *ac = (lm_aligned_alloc_ctrl *)c;
    size_t req_align = align > ac->min_align ? align : ac->min_align;
    if (req_align < sizeof(void *)) req_align = sizeof(void *);
    req_align = lm_next_pow2(req_align);
    if (req_align == 0 || req_align > SIZE_MAX - sizeof(void *) || size > SIZE_MAX - req_align - sizeof(void *)) {
        return NULL;
    }
    size_t total = size + req_align + sizeof(void *);
    void *raw = lm_try_alloc_raw(ac->parent, total, 1);
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + req_align - 1) & ~(uintptr_t)(req_align - 1);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void lm_aligned_free_fn(lm_alloc_ctrl *c, void *ptr, size_t size, size_t align) {
    lm_aligned_alloc_ctrl *ac = (lm_aligned_alloc_ctrl *)c;
    size_t req_align = align > ac->min_align ? align : ac->min_align;
    if (req_align < sizeof(void *)) req_align = sizeof(void *);
    req_align = lm_next_pow2(req_align);
    size_t total = size + req_align + sizeof(void *);
    void *raw = ((void **)ptr)[-1];
    lm_free_raw(ac->parent, raw, total, 1);
}

static void *lm_aligned_realloc_fn(lm_alloc_ctrl *c, void *ptr, size_t old_size, size_t new_size, size_t align) {
    void *np = lm_aligned_alloc_fn(c, new_size, align);
    if (!np) return NULL;
    if (ptr) {
        size_t cp = old_size < new_size ? old_size : new_size;
        lm_memcpy(np, ptr, cp);
        lm_aligned_free_fn(c, ptr, old_size, align);
    }
    return np;
}

static void lm_aligned_destroy_fn(lm_alloc_ctrl *c) {
    lm_aligned_alloc_ctrl *ac = (lm_aligned_alloc_ctrl *)c;
    lm_allocator_drop(&ac->parent);
    free(ac);
}

static const lm_alloc_vtable lm_aligned_vtable = {
    lm_aligned_alloc_fn, lm_aligned_realloc_fn, lm_aligned_free_fn, lm_aligned_destroy_fn
};

lm_allocator lm_alloc_aligned_new(const lm_allocator *parent, size_t min_align) {
    if (min_align < sizeof(void *)) min_align = sizeof(void *);
    size_t pow2 = lm_next_pow2(min_align);
    if (pow2 == 0) lm_trap_at("alignment overflow", __FILE__, __LINE__);
    min_align = pow2;
    lm_aligned_alloc_ctrl *ac = (lm_aligned_alloc_ctrl *)malloc(sizeof(lm_aligned_alloc_ctrl));
    if (!ac) lm_trap_at("out of memory", __FILE__, __LINE__);
    ac->base.vt = &lm_aligned_vtable;
    atomic_init(&ac->base.refcount, 1);
    ac->parent = lm_allocator_clone(*parent);
    ac->min_align = min_align;
    lm_allocator a;
    a.ctrl = &ac->base;
    return a;
}

typedef struct lm_fl_hdr {
    struct lm_fl_hdr *next;
    void *raw;
    size_t capacity;
} lm_fl_hdr;

typedef struct {
    lm_alloc_ctrl base;
    pthread_mutex_t mu;
    lm_fl_hdr *free_list;
} lm_freelist_ctrl;

static void *lm_freelist_alloc_fn(lm_alloc_ctrl *c, size_t size, size_t align) {
    lm_freelist_ctrl *fc = (lm_freelist_ctrl *)c;
    size_t req_align = align < _Alignof(lm_fl_hdr) ? _Alignof(lm_fl_hdr) : align;
    req_align = lm_next_pow2(req_align);
    if (req_align == 0 || req_align > SIZE_MAX - sizeof(lm_fl_hdr) ||
        size > SIZE_MAX - req_align - sizeof(lm_fl_hdr)) {
        return NULL;
    }
    pthread_mutex_lock(&fc->mu);
    lm_fl_hdr **pp = &fc->free_list;
    while (*pp) {
        lm_fl_hdr *n = *pp;
        void *payload = (void *)(n + 1);
        if (n->capacity >= size && (((uintptr_t)payload) & (req_align - 1)) == 0) {
            *pp = n->next;
            n->next = NULL;
            pthread_mutex_unlock(&fc->mu);
            return payload;
        }
        pp = &n->next;
    }
    pthread_mutex_unlock(&fc->mu);
    size_t total = size + req_align + sizeof(lm_fl_hdr);
    void *raw = malloc(total);
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(lm_fl_hdr);
    uintptr_t aligned = (start + req_align - 1) & ~(uintptr_t)(req_align - 1);
    lm_fl_hdr *hdr = ((lm_fl_hdr *)aligned) - 1;
    hdr->next = NULL;
    hdr->raw = raw;
    hdr->capacity = (size_t)(((uint8_t *)raw + total) - (uint8_t *)aligned);
    return (void *)aligned;
}

static void lm_freelist_free_fn(lm_alloc_ctrl *c, void *ptr, size_t size, size_t align) {
    lm_freelist_ctrl *fc = (lm_freelist_ctrl *)c;
    (void)size;
    (void)align;
    if (!ptr) return;
    lm_fl_hdr *hdr = ((lm_fl_hdr *)ptr) - 1;
    pthread_mutex_lock(&fc->mu);
    hdr->next = fc->free_list;
    fc->free_list = hdr;
    pthread_mutex_unlock(&fc->mu);
}

static void *lm_freelist_realloc_fn(lm_alloc_ctrl *c, void *ptr, size_t old_size, size_t new_size, size_t align) {
    if (ptr != NULL) {
        size_t req_align = align < _Alignof(lm_fl_hdr) ? _Alignof(lm_fl_hdr) : align;
        req_align = lm_next_pow2(req_align);
        if (req_align == 0) return NULL;
        lm_fl_hdr *hdr = ((lm_fl_hdr *)ptr) - 1;
        if (new_size <= hdr->capacity && (((uintptr_t)ptr) & (req_align - 1)) == 0) {
            return ptr;
        }
    }
    void *np = lm_freelist_alloc_fn(c, new_size, align);
    if (!np) return NULL;
    if (ptr) {
        size_t cp = old_size < new_size ? old_size : new_size;
        lm_memcpy(np, ptr, cp);
        lm_freelist_free_fn(c, ptr, old_size, align);
    }
    return np;
}

static void lm_freelist_destroy_fn(lm_alloc_ctrl *c) {
    lm_freelist_ctrl *fc = (lm_freelist_ctrl *)c;
    lm_fl_hdr *n = fc->free_list;
    while (n) {
        lm_fl_hdr *next = n->next;
        free(n->raw);
        n = next;
    }
    pthread_mutex_destroy(&fc->mu);
    free(fc);
}

static const lm_alloc_vtable lm_freelist_vtable = {
    lm_freelist_alloc_fn, lm_freelist_realloc_fn, lm_freelist_free_fn, lm_freelist_destroy_fn
};

lm_allocator lm_alloc_freelist_new(size_t initial_cap) {
    (void)initial_cap;
    lm_freelist_ctrl *fc = (lm_freelist_ctrl *)malloc(sizeof(lm_freelist_ctrl));
    if (!fc) lm_trap_at("out of memory", __FILE__, __LINE__);
    fc->base.vt = &lm_freelist_vtable;
    atomic_init(&fc->base.refcount, 1);
    if (pthread_mutex_init(&fc->mu, NULL) != 0) {
        free(fc);
        lm_trap_at("pthread_mutex_init failed", __FILE__, __LINE__);
    }
    fc->free_list = NULL;
    lm_allocator a;
    a.ctrl = &fc->base;
    return a;
}

typedef struct {
    lm_alloc_ctrl base;
    lm_allocator primary;
    lm_allocator secondary;
} lm_fallback_ctrl;

static void *lm_fallback_alloc_fn(lm_alloc_ctrl *c, size_t size, size_t align) {
    lm_fallback_ctrl *fb = (lm_fallback_ctrl *)c;
    size_t hdr = sizeof(size_t);
    size_t pad = align > hdr ? align : hdr;
    pad = lm_next_pow2(pad);
    if (pad == 0 || size > SIZE_MAX - pad) return NULL;
    size_t total = size + pad;
    void *raw = lm_try_alloc_raw(fb->primary, total, pad);
    size_t which = 0;
    if (!raw) {
        raw = lm_try_alloc_raw(fb->secondary, total, pad);
        which = 1;
    }
    if (!raw) return NULL;
    uint8_t *p = (uint8_t *)raw + pad;
    ((size_t *)p)[-1] = which;
    return p;
}

static void lm_fallback_free_fn(lm_alloc_ctrl *c, void *ptr, size_t size, size_t align) {
    lm_fallback_ctrl *fb = (lm_fallback_ctrl *)c;
    size_t hdr = sizeof(size_t);
    size_t pad = align > hdr ? align : hdr;
    pad = lm_next_pow2(pad);
    size_t which = ((size_t *)ptr)[-1];
    void *raw = (uint8_t *)ptr - pad;
    if (which == 0) lm_free_raw(fb->primary, raw, size + pad, pad);
    else lm_free_raw(fb->secondary, raw, size + pad, pad);
}

static void *lm_fallback_realloc_fn(lm_alloc_ctrl *c, void *ptr, size_t old_size, size_t new_size, size_t align) {
    void *np = lm_fallback_alloc_fn(c, new_size, align);
    if (!np) return NULL;
    if (ptr) {
        size_t cp = old_size < new_size ? old_size : new_size;
        lm_memcpy(np, ptr, cp);
        lm_fallback_free_fn(c, ptr, old_size, align);
    }
    return np;
}

static void lm_fallback_destroy_fn(lm_alloc_ctrl *c) {
    lm_fallback_ctrl *fb = (lm_fallback_ctrl *)c;
    lm_allocator_drop(&fb->primary);
    lm_allocator_drop(&fb->secondary);
    free(fb);
}

static const lm_alloc_vtable lm_fallback_vtable = {
    lm_fallback_alloc_fn, lm_fallback_realloc_fn, lm_fallback_free_fn, lm_fallback_destroy_fn
};

lm_allocator lm_alloc_fallback_new(const lm_allocator *primary, const lm_allocator *secondary) {
    lm_fallback_ctrl *fb = (lm_fallback_ctrl *)malloc(sizeof(lm_fallback_ctrl));
    if (!fb) lm_trap_at("out of memory", __FILE__, __LINE__);
    fb->base.vt = &lm_fallback_vtable;
    atomic_init(&fb->base.refcount, 1);
    fb->primary = lm_allocator_clone(*primary);
    fb->secondary = lm_allocator_clone(*secondary);
    lm_allocator a;
    a.ctrl = &fb->base;
    return a;
}

typedef struct {
    lm_alloc_ctrl base;
    pthread_mutex_t mu;
    lm_allocator parent;
    uint64_t alloc_count;
    uint64_t free_count;
    uint64_t bytes_allocated;
    uint64_t bytes_freed;
    uint64_t live_bytes;
    uint64_t peak_bytes;
} lm_tracking_ctrl;

static void *lm_tracking_alloc_fn(lm_alloc_ctrl *c, size_t size, size_t align) {
    lm_tracking_ctrl *tc = (lm_tracking_ctrl *)c;
    void *p = lm_try_alloc_raw(tc->parent, size, align);
    if (p) {
        pthread_mutex_lock(&tc->mu);
        tc->alloc_count++;
        tc->bytes_allocated += size;
        tc->live_bytes += size;
        if (tc->live_bytes > tc->peak_bytes) tc->peak_bytes = tc->live_bytes;
        pthread_mutex_unlock(&tc->mu);
    }
    return p;
}

static void *lm_tracking_realloc_fn(lm_alloc_ctrl *c, void *ptr, size_t old_size, size_t new_size, size_t align) {
    lm_tracking_ctrl *tc = (lm_tracking_ctrl *)c;
    if (new_size == 0) {
        if (ptr) {
            pthread_mutex_lock(&tc->mu);
            tc->free_count++;
            tc->bytes_freed += old_size;
            if (tc->live_bytes >= old_size) tc->live_bytes -= old_size;
            else tc->live_bytes = 0;
            pthread_mutex_unlock(&tc->mu);
            lm_free_raw(tc->parent, ptr, old_size, align);
        }
        return NULL;
    }
    void *p = lm_try_realloc_raw(tc->parent, ptr, old_size, new_size, align);
    if (p) {
        pthread_mutex_lock(&tc->mu);
        if (ptr) {
            tc->free_count++;
            tc->bytes_freed += old_size;
            if (tc->live_bytes >= old_size) tc->live_bytes -= old_size;
            else tc->live_bytes = 0;
        }
        tc->alloc_count++;
        tc->bytes_allocated += new_size;
        tc->live_bytes += new_size;
        if (tc->live_bytes > tc->peak_bytes) tc->peak_bytes = tc->live_bytes;
        pthread_mutex_unlock(&tc->mu);
    }
    return p;
}

static void lm_tracking_free_fn(lm_alloc_ctrl *c, void *ptr, size_t size, size_t align) {
    lm_tracking_ctrl *tc = (lm_tracking_ctrl *)c;
    if (ptr) {
        pthread_mutex_lock(&tc->mu);
        tc->free_count++;
        tc->bytes_freed += size;
        if (tc->live_bytes >= size) tc->live_bytes -= size;
        else tc->live_bytes = 0;
        pthread_mutex_unlock(&tc->mu);
    }
    lm_free_raw(tc->parent, ptr, size, align);
}

static void lm_tracking_destroy_fn(lm_alloc_ctrl *c) {
    lm_tracking_ctrl *tc = (lm_tracking_ctrl *)c;
    lm_allocator_drop(&tc->parent);
    pthread_mutex_destroy(&tc->mu);
    free(tc);
}

static const lm_alloc_vtable lm_tracking_vtable = {
    lm_tracking_alloc_fn, lm_tracking_realloc_fn, lm_tracking_free_fn, lm_tracking_destroy_fn
};

lm_allocator lm_alloc_tracking_new(const lm_allocator *parent) {
    lm_tracking_ctrl *tc = (lm_tracking_ctrl *)malloc(sizeof(lm_tracking_ctrl));
    if (!tc) lm_trap_at("out of memory", __FILE__, __LINE__);
    tc->base.vt = &lm_tracking_vtable;
    atomic_init(&tc->base.refcount, 1);
    if (pthread_mutex_init(&tc->mu, NULL) != 0) {
        free(tc);
        lm_trap_at("pthread_mutex_init failed", __FILE__, __LINE__);
    }
    tc->parent = lm_allocator_clone(*parent);
    tc->alloc_count = 0;
    tc->free_count = 0;
    tc->bytes_allocated = 0;
    tc->bytes_freed = 0;
    tc->live_bytes = 0;
    tc->peak_bytes = 0;
    lm_allocator a;
    a.ctrl = &tc->base;
    return a;
}

void lm_alloc_tracking_stats(const lm_allocator *a, uint64_t *allocs, uint64_t *frees,
                             uint64_t *b_alloc, uint64_t *b_freed, uint64_t *live, uint64_t *peak) {
    if (!a || !a->ctrl || a->ctrl->vt != &lm_tracking_vtable) return;
    lm_tracking_ctrl *tc = (lm_tracking_ctrl *)a->ctrl;
    pthread_mutex_lock(&tc->mu);
    *allocs = tc->alloc_count;
    *frees = tc->free_count;
    *b_alloc = tc->bytes_allocated;
    *b_freed = tc->bytes_freed;
    *live = tc->live_bytes;
    *peak = tc->peak_bytes;
    pthread_mutex_unlock(&tc->mu);
}

/* =========================================================================
 * Standard Library POSIX / OS Runtime Helpers (std.io, std.fs, std.os,
 * std.time, std.process, std.signal, std.runtime, std.parse, std.fmt)
 * ========================================================================= */

static void lm_rt_set_cloexec(int fd) {
    if (fd < 0) return;
    int fl = fcntl(fd, F_GETFD, 0);
    if (fl >= 0) {
        (void)fcntl(fd, F_SETFD, fl | FD_CLOEXEC);
    }
}

static void lm_rt_set_nosigpipe(int fd) {
#ifdef SO_NOSIGPIPE
    int opt = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &opt, sizeof(opt));
#else
    (void)fd;
#endif
}

static char *lm_rt_cstr_dup(lm_slice_const_u8 s) {
    char *p = (char *)malloc(s.len + 1);
    if (!p) lm_trap_at("out of memory", __FILE__, __LINE__);
    lm_memcpy(p, s.ptr, s.len);
    p[s.len] = '\0';
    return p;
}

static bool lm_rt_has_nul(lm_slice_const_u8 s) {
    if (s.len == 0 || !s.ptr) return false;
    return memchr(s.ptr, '\0', s.len) != NULL;
}

int32_t lm_rt_errno(void) {
    return (int32_t)errno;
}

void lm_rt_strerror(int32_t err, lm_string *out) {
    char buf[256];
    buf[0] = '\0';
    lm_string_clear(out);
#if defined(__GLIBC__) && defined(_GNU_SOURCE)
    const char *msg = strerror_r((int)err, buf, sizeof(buf));
    if (msg != NULL && msg[0] != '\0') {
        lm_string_push_str(out, lm_str_lit(msg, strlen(msg)));
    }
#else
    if (strerror_r((int)err, buf, sizeof(buf)) == 0 && buf[0] != '\0') {
        lm_string_push_str(out, lm_str_lit(buf, strlen(buf)));
    }
#endif
}

/* --- Low-level FD I/O --- */
int64_t lm_rt_fd_read(int32_t fd, lm_slice_mut_u8 buf) {
    if (buf.len == 0) return 0;
    ssize_t n = read((int)fd, buf.ptr, buf.len);
    return (int64_t)n;
}

int64_t lm_rt_fd_write(int32_t fd, lm_slice_const_u8 data) {
    if (data.len == 0) return 0;
    ssize_t n = write((int)fd, data.ptr, data.len);
    return (int64_t)n;
}

int64_t lm_rt_sock_write(int32_t fd, lm_slice_const_u8 data) {
    if (data.len == 0) return 0;
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags = MSG_NOSIGNAL;
#endif
    ssize_t n = send((int)fd, data.ptr, data.len, flags);
    return (int64_t)n;
}

int32_t lm_rt_fd_close(int32_t fd) {
    return (int32_t)close((int)fd);
}

int64_t lm_rt_fd_seek(int32_t fd, int64_t off, int32_t whence) {
    int w = SEEK_SET;
    if (whence == 1) w = SEEK_CUR;
    else if (whence == 2) w = SEEK_END;
    off_t r = lseek((int)fd, (off_t)off, w);
    return (int64_t)r;
}

int32_t lm_rt_fd_sync(int32_t fd) {
    return (int32_t)fsync((int)fd);
}

int32_t lm_rt_fd_truncate(int32_t fd, uint64_t size) {
    return (int32_t)ftruncate((int)fd, (off_t)size);
}

int32_t lm_rt_fd_flush_stdio(int32_t fd) {
    if (fd == 1) return (int32_t)fflush(stdout);
    if (fd == 2) return (int32_t)fflush(stderr);
    return 0;
}

int32_t lm_rt_poll_two_fds(int32_t fd1, int32_t fd2) {
    struct pollfd pfds[2];
    nfds_t nf = 0;
    int idx1 = -1;
    int idx2 = -1;
    if (fd1 >= 0) {
        idx1 = (int)nf;
        pfds[nf].fd = (int)fd1;
        pfds[nf].events = POLLIN;
        pfds[nf].revents = 0;
        nf++;
    }
    if (fd2 >= 0) {
        idx2 = (int)nf;
        pfds[nf].fd = (int)fd2;
        pfds[nf].events = POLLIN;
        pfds[nf].revents = 0;
        nf++;
    }
    if (nf == 0) return 0;
    int rc;
    do {
        rc = poll(pfds, nf, -1);
    } while (rc < 0 && errno == EINTR);
    if (rc < 0) return -1;
    int32_t mask = 0;
    if (idx1 >= 0 && pfds[idx1].revents != 0) mask |= 1;
    if (idx2 >= 0 && pfds[idx2].revents != 0) mask |= 2;
    return mask;
}

/* --- Filesystem --- */
int32_t lm_rt_fs_open(lm_slice_const_u8 path, int32_t mode) {
    if (lm_rt_has_nul(path)) { errno = EINVAL; return -1; }
    char *p = lm_rt_cstr_dup(path);
    int flags = O_RDONLY;
    if (mode == 1) flags = O_WRONLY | O_CREAT | O_TRUNC;
    else if (mode == 2) flags = O_WRONLY | O_CREAT | O_APPEND;
    else if (mode == 3) flags = O_RDWR | O_CREAT;
    else if (mode == 4) flags = O_RDWR;
#ifdef O_CLOEXEC
    flags |= O_CLOEXEC;
#endif
    int fd = open(p, flags, 0644);
    free(p);
#ifndef O_CLOEXEC
    lm_rt_set_cloexec(fd);
#endif
    return (int32_t)fd;
}

int32_t lm_rt_fs_stat(lm_slice_const_u8 path, bool follow, uint64_t *out_size, uint32_t *out_mode,
                      int64_t *out_mtime, bool *out_is_file, bool *out_is_dir, bool *out_is_symlink) {
    if (lm_rt_has_nul(path)) { errno = EINVAL; return -1; }
    char *p = lm_rt_cstr_dup(path);
    struct stat st;
    int rc = follow ? stat(p, &st) : lstat(p, &st);
    free(p);
    if (rc != 0) return -1;
    *out_size = (uint64_t)st.st_size;
    *out_mode = (uint32_t)(st.st_mode & 07777u);
    *out_mtime = (int64_t)st.st_mtime;
    *out_is_file = S_ISREG(st.st_mode);
    *out_is_dir = S_ISDIR(st.st_mode);
    *out_is_symlink = S_ISLNK(st.st_mode);
    return 0;
}

int32_t lm_rt_fs_fstat(int32_t fd, uint64_t *out_size, uint32_t *out_mode,
                       int64_t *out_mtime, bool *out_is_file, bool *out_is_dir) {
    struct stat st;
    if (fstat((int)fd, &st) != 0) return -1;
    *out_size = (uint64_t)st.st_size;
    *out_mode = (uint32_t)(st.st_mode & 07777u);
    *out_mtime = (int64_t)st.st_mtime;
    *out_is_file = S_ISREG(st.st_mode);
    *out_is_dir = S_ISDIR(st.st_mode);
    return 0;
}

bool lm_rt_fs_exists(lm_slice_const_u8 path) {
    if (lm_rt_has_nul(path)) return false;
    char *p = lm_rt_cstr_dup(path);
    struct stat st;
    bool ok = (stat(p, &st) == 0);
    free(p);
    return ok;
}

int32_t lm_rt_fs_mkdir(lm_slice_const_u8 path, uint32_t mode) {
    if (lm_rt_has_nul(path)) { errno = EINVAL; return -1; }
    char *p = lm_rt_cstr_dup(path);
    int rc = mkdir(p, (mode_t)mode);
    free(p);
    return (int32_t)rc;
}

int32_t lm_rt_fs_remove(lm_slice_const_u8 path) {
    if (lm_rt_has_nul(path)) { errno = EINVAL; return -1; }
    char *p = lm_rt_cstr_dup(path);
    int rc = remove(p);
    free(p);
    return (int32_t)rc;
}

int32_t lm_rt_fs_rename(lm_slice_const_u8 old_p, lm_slice_const_u8 new_p) {
    if (lm_rt_has_nul(old_p) || lm_rt_has_nul(new_p)) { errno = EINVAL; return -1; }
    char *op = lm_rt_cstr_dup(old_p);
    char *np = lm_rt_cstr_dup(new_p);
    int rc = rename(op, np);
    free(op);
    free(np);
    return (int32_t)rc;
}

int32_t lm_rt_fs_symlink(lm_slice_const_u8 target, lm_slice_const_u8 link_p) {
    if (lm_rt_has_nul(target) || lm_rt_has_nul(link_p)) { errno = EINVAL; return -1; }
    char *tp = lm_rt_cstr_dup(target);
    char *lp = lm_rt_cstr_dup(link_p);
    int rc = symlink(tp, lp);
    free(tp);
    free(lp);
    return (int32_t)rc;
}

int32_t lm_rt_fs_readlink(lm_slice_const_u8 path, lm_string *out) {
    if (lm_rt_has_nul(path)) { errno = EINVAL; return -1; }
    char *p = lm_rt_cstr_dup(path);
    size_t cap = 4096;
    char *buf = (char *)malloc(cap);
    if (!buf) { free(p); lm_trap_at("out of memory", __FILE__, __LINE__); }
    ssize_t n = -1;
    for (;;) {
        n = readlink(p, buf, cap);
        if (n < 0) break;
        if ((size_t)n < cap) break;
        if (cap > SIZE_MAX / 2) { errno = ENAMETOOLONG; n = -1; break; }
        cap *= 2;
        char *nbuf = (char *)realloc(buf, cap);
        if (!nbuf) { free(buf); free(p); lm_trap_at("out of memory", __FILE__, __LINE__); }
        buf = nbuf;
    }
    free(p);
    if (n < 0) { free(buf); return -1; }
    lm_string_clear(out);
    lm_string_push_str(out, lm_str_lit(buf, (size_t)n));
    free(buf);
    return 0;
}

int32_t lm_rt_fs_chmod(lm_slice_const_u8 path, uint32_t mode) {
    if (lm_rt_has_nul(path)) { errno = EINVAL; return -1; }
    char *p = lm_rt_cstr_dup(path);
    int rc = chmod(p, (mode_t)mode);
    free(p);
    return (int32_t)rc;
}

int32_t lm_rt_fs_readdir_nul(lm_slice_const_u8 path, lm_string *out) {
    if (lm_rt_has_nul(path)) { errno = EINVAL; return -1; }
    char *p = lm_rt_cstr_dup(path);
    DIR *d = opendir(p);
    free(p);
    if (!d) return -1;
    lm_string_clear(out);
    struct dirent *ent;
    int read_err = 0;
    for (;;) {
        errno = 0;
        ent = readdir(d);
        if (!ent) {
            read_err = errno;
            break;
        }
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        lm_string_push_str(out, lm_str_lit(ent->d_name, strlen(ent->d_name)));
        lm_string_push_char(out, 0);
    }
    closedir(d);
    if (read_err != 0) {
        errno = read_err;
        return -1;
    }
    return 0;
}

uint8_t *lm_rt_fs_mmap(int32_t fd, size_t len, bool writable) {
    if (len == 0) return NULL;
    int prot = writable ? (PROT_READ | PROT_WRITE) : PROT_READ;
    void *p = mmap(NULL, len, prot, MAP_SHARED, (int)fd, 0);
    if (p == MAP_FAILED) return NULL;
    return (uint8_t *)p;
}

int32_t lm_rt_fs_munmap(uint8_t *ptr, size_t len) {
    if (!ptr || len == 0) return 0;
    return (int32_t)munmap(ptr, len);
}

int32_t lm_rt_fs_mktemp(lm_slice_const_u8 prefix, lm_string *out_path) {
    if (lm_rt_has_nul(prefix)) { errno = EINVAL; return -1; }
    if (prefix.len > SIZE_MAX - 7) { errno = ENAMETOOLONG; return -1; }
    char *tmpl = (char *)malloc(prefix.len + 7);
    if (!tmpl) lm_trap_at("out of memory", __FILE__, __LINE__);
    lm_memcpy(tmpl, prefix.ptr, prefix.len);
    lm_memcpy(tmpl + prefix.len, "XXXXXX", 7);
    int fd = mkstemp(tmpl);
    if (fd >= 0) {
        lm_rt_set_cloexec(fd);
        lm_string_clear(out_path);
        lm_string_push_str(out_path, lm_str_lit(tmpl, strlen(tmpl)));
    }
    free(tmpl);
    return (int32_t)fd;
}

/* --- OS --- */
int32_t lm_rt_argc(void) {
    return (int32_t)lm_g_argc;
}

bool lm_rt_argv(int32_t idx, lm_string *out) {
    if (idx < 0 || idx >= lm_g_argc || !lm_g_argv || !lm_g_argv[idx]) return false;
    lm_string_clear(out);
    const char *a = lm_g_argv[idx];
    lm_string_push_str(out, lm_str_lit(a, strlen(a)));
    return true;
}

bool lm_rt_getenv(lm_slice_const_u8 key, lm_string *out) {
    if (lm_rt_has_nul(key)) return false;
    char *k = lm_rt_cstr_dup(key);
    const char *v = getenv(k);
    free(k);
    if (!v) return false;
    lm_string_clear(out);
    lm_string_push_str(out, lm_str_lit(v, strlen(v)));
    return true;
}

int32_t lm_rt_setenv(lm_slice_const_u8 key, lm_slice_const_u8 val) {
    if (lm_rt_has_nul(key) || lm_rt_has_nul(val)) { errno = EINVAL; return -1; }
    char *k = lm_rt_cstr_dup(key);
    char *v = lm_rt_cstr_dup(val);
    int rc = setenv(k, v, 1);
    free(k);
    free(v);
    return (int32_t)rc;
}

bool lm_rt_cwd(lm_string *out) {
    size_t cap = 4096;
    char *buf = (char *)malloc(cap);
    if (!buf) lm_trap_at("out of memory", __FILE__, __LINE__);
    for (;;) {
        if (getcwd(buf, cap) != NULL) {
            lm_string_clear(out);
            lm_string_push_str(out, lm_str_lit(buf, strlen(buf)));
            free(buf);
            return true;
        }
        if (errno != ERANGE || cap > SIZE_MAX / 2) {
            free(buf);
            return false;
        }
        cap *= 2;
        char *nbuf = (char *)realloc(buf, cap);
        if (!nbuf) { free(buf); lm_trap_at("out of memory", __FILE__, __LINE__); }
        buf = nbuf;
    }
}

int64_t lm_rt_pid(void) {
    return (int64_t)getpid();
}

int32_t lm_rt_getrandom(lm_slice_mut_u8 dst) {
    if (dst.len == 0) return 0;
    int flags = O_RDONLY;
#ifdef O_CLOEXEC
    flags |= O_CLOEXEC;
#endif
    int fd = open("/dev/urandom", flags);
    if (fd < 0) return -1;
#ifndef O_CLOEXEC
    lm_rt_set_cloexec(fd);
#endif
    size_t got = 0;
    while (got < dst.len) {
        ssize_t n = read(fd, dst.ptr + got, dst.len - got);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            close(fd);
            return -1;
        }
        got += (size_t)n;
    }
    close(fd);
    return 0;
}

/* --- Time --- */
uint64_t lm_rt_monotonic_ns(void) {
    struct timespec ts = {0, 0};
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

int64_t lm_rt_realtime_secs(void) {
    struct timespec ts = {0, 0};
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) return 0;
    return (int64_t)ts.tv_sec;
}

void lm_rt_sleep_ns(uint64_t ns) {
    struct timespec req;
    req.tv_sec = (time_t)(ns / 1000000000ULL);
    req.tv_nsec = (long)(ns % 1000000000ULL);
    while (nanosleep(&req, &req) == -1 && errno == EINTR) {}
}

/* --- Benchmark Optimization Barrier --- */
void lm_rt_black_box(const uint8_t *p) {
#if defined(__GNUC__) || defined(__clang__)
    __asm__ volatile("" : : "r"(p) : "memory");
#else
    volatile const uint8_t *sink = p;
    (void)sink;
#endif
}

/* --- Process (strictly async-signal-safe between fork() and execve()) --- */
extern char **environ;

static void lm_rt_free_envp(char **envp) {
    if (!envp) return;
    for (size_t i = 0; envp[i] != NULL; i++) {
        free(envp[i]);
    }
    free(envp);
}

static char **lm_rt_build_envp(lm_slice_const_u8 env_nul, bool clear_env, bool *out_owned) {
    if (!clear_env && env_nul.len == 0) {
        *out_owned = false;
        return environ;
    }
    *out_owned = true;
    size_t count = 0;
    size_t cap = 16;
    if (!clear_env && environ != NULL) {
        while (environ[count] != NULL) count++;
        if (count + 16 > cap) cap = count + 16;
    }
    char **envp = (char **)malloc((cap + 1) * sizeof(char *));
    if (!envp) lm_trap_at("out of memory", __FILE__, __LINE__);
    size_t len = 0;
    if (!clear_env && environ != NULL) {
        for (size_t i = 0; i < count; i++) {
            size_t elen = strlen(environ[i]);
            char *copy = (char *)malloc(elen + 1);
            if (!copy) {
                envp[len] = NULL;
                lm_rt_free_envp(envp);
                lm_trap_at("out of memory", __FILE__, __LINE__);
            }
            memcpy(copy, environ[i], elen + 1);
            envp[len++] = copy;
        }
    }
    if (env_nul.len > 0) {
        char *ebuf = lm_rt_cstr_dup(env_nul);
        size_t pos = 0;
        while (pos < env_nul.len) {
            char *k = ebuf + pos;
            size_t kl = strlen(k);
            pos += kl + 1;
            if (pos >= env_nul.len) break;
            char *v = ebuf + pos;
            size_t vl = strlen(v);
            pos += vl + 1;
            if (kl == 0 || strchr(k, '=') != NULL) continue;
            char *entry = (char *)malloc(kl + 1 + vl + 1);
            if (!entry) {
                free(ebuf);
                envp[len] = NULL;
                lm_rt_free_envp(envp);
                lm_trap_at("out of memory", __FILE__, __LINE__);
            }
            memcpy(entry, k, kl);
            entry[kl] = '=';
            memcpy(entry + kl + 1, v, vl + 1);
            bool replaced = false;
            for (size_t j = 0; j < len; j++) {
                if (strncmp(envp[j], k, kl) == 0 && envp[j][kl] == '=') {
                    free(envp[j]);
                    envp[j] = entry;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) {
                if (len == cap) {
                    cap *= 2;
                    char **nenvp = (char **)realloc(envp, (cap + 1) * sizeof(char *));
                    if (!nenvp) {
                        free(entry);
                        free(ebuf);
                        envp[len] = NULL;
                        lm_rt_free_envp(envp);
                        lm_trap_at("out of memory", __FILE__, __LINE__);
                    }
                    envp = nenvp;
                }
                envp[len++] = entry;
            }
        }
        free(ebuf);
    }
    envp[len] = NULL;
    return envp;
}

static char *lm_rt_resolve_exec(const char *prog, char **envp, const char *cwd_c) {
    if (!prog || prog[0] == '\0' || strchr(prog, '/') != NULL) {
        return NULL;
    }
    const char *path_val = NULL;
    if (envp != NULL) {
        for (size_t i = 0; envp[i] != NULL; i++) {
            if (strncmp(envp[i], "PATH=", 5) == 0) {
                path_val = envp[i] + 5;
                break;
            }
        }
    }
    if (path_val == NULL) {
        path_val = "/bin:/usr/bin";
    }
    size_t prog_len = strlen(prog);
    const char *p = path_val;
    for (;;) {
        const char *colon = strchr(p, ':');
        size_t dlen = colon ? (size_t)(colon - p) : strlen(p);
        const char *dir = p;
        size_t dir_len = dlen;
        if (dir_len == 0) {
            dir = (cwd_c && cwd_c[0]) ? cwd_c : ".";
            dir_len = strlen(dir);
        }
        bool need_slash = (dir_len > 0 && dir[dir_len - 1] != '/');
        char *cand = (char *)malloc(dir_len + (need_slash ? 1 : 0) + prog_len + 1);
        if (!cand) lm_trap_at("out of memory", __FILE__, __LINE__);
        memcpy(cand, dir, dir_len);
        size_t off = dir_len;
        if (need_slash) cand[off++] = '/';
        memcpy(cand + off, prog, prog_len + 1);
        struct stat st;
        if (access(cand, X_OK) == 0 && stat(cand, &st) == 0 && !S_ISDIR(st.st_mode)) {
            return cand;
        }
        free(cand);
        if (!colon) break;
        p = colon + 1;
    }
    return NULL;
}

static int lm_rt_relocate_above_stdio(int fd) {
    if (fd < 0 || fd > 2) return fd;
    int nf = fcntl(fd, F_DUPFD, 3);
    if (nf < 0) _exit(127);
    close(fd);
    return nf;
}

int64_t lm_rt_proc_spawn(lm_slice_const_u8 args_nul, lm_slice_const_u8 env_nul, bool clear_env,
                         lm_slice_const_u8 cwd_s, bool pipe_in, bool pipe_out, bool pipe_err,
                         int32_t *out_stdin_fd, int32_t *out_stdout_fd, int32_t *out_stderr_fd) {
    *out_stdin_fd = -1;
    *out_stdout_fd = -1;
    *out_stderr_fd = -1;

    size_t argc = 0;
    for (size_t i = 0; i < args_nul.len; i++) {
        if (args_nul.ptr[i] == 0) argc++;
    }
    if (argc == 0) { errno = EINVAL; return -1; }
    char *abuf = lm_rt_cstr_dup(args_nul);
    char **argv = (char **)malloc((argc + 1) * sizeof(char *));
    if (!argv) { free(abuf); lm_trap_at("out of memory", __FILE__, __LINE__); }
    size_t idx = 0;
    char *cur = abuf;
    for (size_t i = 0; i < args_nul.len; i++) {
        if (abuf[i] == '\0') {
            argv[idx++] = cur;
            cur = abuf + i + 1;
        }
    }
    argv[idx] = NULL;

    int in_p[2] = {-1, -1}, out_p[2] = {-1, -1}, err_p[2] = {-1, -1};
    if (pipe_in) {
        if (pipe(in_p) != 0) { free(argv); free(abuf); return -1; }
        lm_rt_set_cloexec(in_p[0]); lm_rt_set_cloexec(in_p[1]);
    }
    if (pipe_out) {
        if (pipe(out_p) != 0) {
            if (pipe_in) { close(in_p[0]); close(in_p[1]); }
            free(argv); free(abuf); return -1;
        }
        lm_rt_set_cloexec(out_p[0]); lm_rt_set_cloexec(out_p[1]);
    }
    if (pipe_err) {
        if (pipe(err_p) != 0) {
            if (pipe_in) { close(in_p[0]); close(in_p[1]); }
            if (pipe_out) { close(out_p[0]); close(out_p[1]); }
            free(argv); free(abuf); return -1;
        }
        lm_rt_set_cloexec(err_p[0]); lm_rt_set_cloexec(err_p[1]);
    }

    char *cwd_c = cwd_s.len > 0 ? lm_rt_cstr_dup(cwd_s) : NULL;
    bool envp_owned = false;
    char **envp = lm_rt_build_envp(env_nul, clear_env, &envp_owned);
    char *resolved_exec = lm_rt_resolve_exec(argv[0], envp, cwd_c);
    const char *exec_path = resolved_exec ? resolved_exec : argv[0];
    char *empty_envp[1] = { NULL };
    char **child_envp = envp ? envp : empty_envp;

    pid_t pid = fork();
    if (pid < 0) {
        int saved = errno;
        if (pipe_in) { close(in_p[0]); close(in_p[1]); }
        if (pipe_out) { close(out_p[0]); close(out_p[1]); }
        if (pipe_err) { close(err_p[0]); close(err_p[1]); }
        free(resolved_exec);
        if (envp_owned) lm_rt_free_envp(envp);
        free(cwd_c); free(argv); free(abuf);
        errno = saved;
        return -1;
    }
    if (pid == 0) {
        /* Strictly async-signal-safe path: no malloc/setenv/environ mutation */
        if (pipe_in) close(in_p[1]);
        if (pipe_out) close(out_p[0]);
        if (pipe_err) close(err_p[0]);

        int c_in = pipe_in ? lm_rt_relocate_above_stdio(in_p[0]) : -1;
        int c_out = pipe_out ? lm_rt_relocate_above_stdio(out_p[1]) : -1;
        int c_err = pipe_err ? lm_rt_relocate_above_stdio(err_p[1]) : -1;

        if (c_in >= 0) { if (dup2(c_in, STDIN_FILENO) < 0) _exit(127); close(c_in); }
        if (c_out >= 0) { if (dup2(c_out, STDOUT_FILENO) < 0) _exit(127); close(c_out); }
        if (c_err >= 0) { if (dup2(c_err, STDERR_FILENO) < 0) _exit(127); close(c_err); }
        if (cwd_c && chdir(cwd_c) != 0) _exit(127);
        execve(exec_path, argv, child_envp);
        _exit(127);
    }
    if (pipe_in) { close(in_p[0]); *out_stdin_fd = in_p[1]; }
    if (pipe_out) { close(out_p[1]); *out_stdout_fd = out_p[0]; }
    if (pipe_err) { close(err_p[1]); *out_stderr_fd = err_p[0]; }
    free(resolved_exec);
    if (envp_owned) lm_rt_free_envp(envp);
    free(cwd_c); free(argv); free(abuf);
    return (int64_t)pid;
}

int32_t lm_rt_proc_wait(int64_t pid, int32_t *out_code, int32_t *out_sig) {
    int st = 0;
    pid_t r;
    do {
        r = waitpid((pid_t)pid, &st, 0);
    } while (r < 0 && errno == EINTR);
    if (r < 0) return -1;
    if (WIFEXITED(st)) { *out_code = WEXITSTATUS(st); *out_sig = 0; }
    else if (WIFSIGNALED(st)) { *out_code = 128 + WTERMSIG(st); *out_sig = WTERMSIG(st); }
    else { *out_code = 1; *out_sig = 0; }
    return 0;
}

int32_t lm_rt_proc_try_wait(int64_t pid, int32_t *out_code, int32_t *out_sig) {
    int st = 0;
    pid_t r = waitpid((pid_t)pid, &st, WNOHANG);
    if (r < 0) return -1;
    if (r == 0) return 0; /* still running */
    if (WIFEXITED(st)) { *out_code = WEXITSTATUS(st); *out_sig = 0; }
    else if (WIFSIGNALED(st)) { *out_code = 128 + WTERMSIG(st); *out_sig = WTERMSIG(st); }
    else { *out_code = 1; *out_sig = 0; }
    return 1; /* exited */
}

int32_t lm_rt_proc_kill(int64_t pid, int32_t sig) {
    return (int32_t)kill((pid_t)pid, (int)sig);
}

/* --- Signals (self-pipe trick for async-signal-safe buffered delivery) --- */
/* Stores (fd + 1) so zero-initialized array cleanly represents -1 (allows fd == 0). */
static atomic_int lm_sig_write_fds[64];

int32_t lm_rt_sig_num(int32_t which) {
    switch (which) {
        case 1: return SIGHUP;
        case 2: return SIGINT;
        case 3: return SIGTERM;
        case 4: return SIGUSR1;
        case 5: return SIGUSR2;
        default: return -1;
    }
}

static void lm_sig_handler(int sig) {
    int saved_errno = errno;
    if (sig > 0 && sig < 64) {
        int stored = atomic_load_explicit(&lm_sig_write_fds[sig], memory_order_relaxed);
        if (stored > 0) {
            int fd = stored - 1;
            uint8_t b = (uint8_t)sig;
            ssize_t _r = write(fd, &b, 1);
            (void)_r;
        }
    }
    errno = saved_errno;
}

int32_t lm_rt_sig_listen(int32_t sig, int32_t *out_read_fd, int32_t *out_write_fd) {
    if (sig <= 0 || sig >= 64) { errno = EINVAL; return -1; }
    int p[2];
    if (pipe(p) != 0) return -1;
    lm_rt_set_cloexec(p[0]);
    lm_rt_set_cloexec(p[1]);
    int fl = fcntl(p[1], F_GETFL, 0);
    if (fl >= 0) (void)fcntl(p[1], F_SETFL, fl | O_NONBLOCK);
    atomic_store_explicit(&lm_sig_write_fds[sig], p[1] + 1, memory_order_release);
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = lm_sig_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    if (sigaction((int)sig, &sa, NULL) != 0) {
        atomic_store_explicit(&lm_sig_write_fds[sig], 0, memory_order_release);
        close(p[0]); close(p[1]);
        return -1;
    }
    *out_read_fd = p[0];
    *out_write_fd = p[1];
    return 0;
}

int32_t lm_rt_sig_recv(int32_t read_fd) {
    uint8_t b = 0;
    for (;;) {
        ssize_t n = read((int)read_fd, &b, 1);
        if (n == 1) return (int32_t)b;
        if (n < 0 && errno == EINTR) continue;
        return -1;
    }
}

void lm_rt_sig_close(int32_t sig, int32_t read_fd, int32_t write_fd) {
    if (sig > 0 && sig < 64 && write_fd >= 0 &&
        atomic_load_explicit(&lm_sig_write_fds[sig], memory_order_acquire) == write_fd + 1) {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = SIG_DFL;
        sigemptyset(&sa.sa_mask);
        (void)sigaction((int)sig, &sa, NULL);
        atomic_store_explicit(&lm_sig_write_fds[sig], 0, memory_order_release);
    }
    if (read_fd >= 0) close((int)read_fd);
    if (write_fd >= 0) close((int)write_fd);
}

int32_t lm_rt_sig_raise_self(int32_t sig) {
    return (int32_t)raise((int)sig);
}

/* --- Runtime platform info --- */
size_t lm_rt_cpu_count(void) {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return (n > 0) ? (size_t)n : 1;
}

lm_str lm_rt_os_name(void) {
#if defined(__linux__)
    return lm_str_lit("linux", 5);
#elif defined(__APPLE__)
    return lm_str_lit("macos", 5);
#elif defined(_WIN32)
    return lm_str_lit("windows", 7);
#else
    return lm_str_lit("unknown", 7);
#endif
}

lm_str lm_rt_arch_name(void) {
#if defined(__x86_64__) || defined(_M_X64)
    return lm_str_lit("x86_64", 6);
#elif defined(__aarch64__) || defined(_M_ARM64)
    return lm_str_lit("aarch64", 7);
#elif defined(__riscv) && (__riscv_xlen == 64)
    return lm_str_lit("riscv64", 7);
#else
    return lm_str_lit("unknown", 7);
#endif
}

/* --- Float parse/format helpers (zero-alloc for inputs < 256 bytes) --- */
static bool lm_rt_is_ascii_space(uint8_t b) {
    return b == ' ' || b == '\t' || b == '\n' || b == '\r' || b == '\v' || b == '\f';
}

bool lm_rt_parse_f64(lm_slice_const_u8 s, double *out) {
    if (s.len == 0 || !s.ptr || lm_rt_is_ascii_space(s.ptr[0])) return false;
    char sbuf[256];
    char *p = sbuf;
    bool heap = false;
    if (s.len < sizeof(sbuf)) {
        memcpy(sbuf, s.ptr, s.len);
        sbuf[s.len] = '\0';
    } else {
        p = lm_rt_cstr_dup(s);
        heap = true;
    }
    char *end = NULL;
    errno = 0;
    double v = strtod(p, &end);
    bool ok = (end != p && (size_t)(end - p) == s.len);
    if (heap) free(p);
    if (!ok) return false;
    *out = v;
    return true;
}

bool lm_rt_parse_f32(lm_slice_const_u8 s, float *out) {
    if (s.len == 0 || !s.ptr || lm_rt_is_ascii_space(s.ptr[0])) return false;
    char sbuf[256];
    char *p = sbuf;
    bool heap = false;
    if (s.len < sizeof(sbuf)) {
        memcpy(sbuf, s.ptr, s.len);
        sbuf[s.len] = '\0';
    } else {
        p = lm_rt_cstr_dup(s);
        heap = true;
    }
    char *end = NULL;
    errno = 0;
    float v = strtof(p, &end);
    bool ok = (end != p && (size_t)(end - p) == s.len);
    if (heap) free(p);
    if (!ok) return false;
    *out = v;
    return true;
}

void lm_rt_fmt_f64(double v, lm_string *out) {
    char buf[64];
    int n = snprintf(buf, sizeof(buf), "%.17g", v);
    lm_string_clear(out);
    if (n > 0) {
        size_t len = (size_t)n >= sizeof(buf) ? sizeof(buf) - 1 : (size_t)n;
        lm_string_push_str(out, lm_str_lit(buf, len));
    }
}

int64_t lm_rt_fmt_f64_buf(double v, lm_slice_mut_u8 dst) {
    char buf[64];
    int n = snprintf(buf, sizeof(buf), "%.17g", v);
    if (n <= 0) return -1;
    size_t len = (size_t)n >= sizeof(buf) ? sizeof(buf) - 1 : (size_t)n;
    if (len > dst.len) return -1;
    lm_memcpy(dst.ptr, buf, len);
    return (int64_t)len;
}

/* --- Subprocess trap isolation helper for std.testing.expectTrap --- */
int64_t lm_rt_fork_quiet(void) {
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            if (devnull != STDERR_FILENO) {
                (void)dup2(devnull, STDERR_FILENO);
                close(devnull);
            }
        }
    }
    return (int64_t)pid;
}

void lm_rt_exit_raw(int32_t code) {
    _exit((int)code);
}

bool lm_rt_wait_trapped(int64_t pid) {
    int st = 0;
    pid_t r;
    do {
        r = waitpid((pid_t)pid, &st, 0);
    } while (r < 0 && errno == EINTR);
    if (r < 0) return false;
    if (WIFSIGNALED(st)) return true;
    if (WIFEXITED(st) && WEXITSTATUS(st) != 0) return true;
    return false;
}

/* --- Crypto volatile zeroize, constant-time ops, & wall-clock ms --- */
void lm_rt_zeroize(lm_slice_mut_u8 buf) {
    volatile uint8_t *p = (volatile uint8_t *)buf.ptr;
    for (size_t i = 0; i < buf.len; i++) {
        p[i] = 0;
    }
}

bool lm_rt_consttime_equal(lm_slice_const_u8 a, lm_slice_const_u8 b) {
    if (a.len != b.len) return false;
    volatile uint8_t diff = 0;
    for (size_t i = 0; i < a.len; i++) {
        diff |= (uint8_t)(a.ptr[i] ^ b.ptr[i]);
    }
    return diff == 0;
}

uint8_t lm_rt_consttime_select_u8(uint8_t cond, uint8_t a, uint8_t b) {
    volatile uint8_t c = (uint8_t)(cond != 0);
    uint8_t mask = (uint8_t)(0u - c);
    return (uint8_t)((a & mask) | (b & (uint8_t)(~mask)));
}

uint64_t lm_rt_realtime_ms(void) {
    struct timespec ts = {0, 0};
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0 || ts.tv_sec < 0) return 0;
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

/* --- POSIX TCP / UDP / DNS helpers (std.net) --- */
int32_t lm_rt_net_resolve(lm_slice_const_u8 host, lm_string *out_lines) {
    if (lm_rt_has_nul(host)) { errno = EINVAL; return -1; }
    char *h = lm_rt_cstr_dup(host);
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = NULL;
    int rc = getaddrinfo(h, NULL, &hints, &res);
    free(h);
    if (rc != 0 || !res) {
        if (errno == 0) errno = EHOSTUNREACH;
        return -1;
    }
    lm_string_clear(out_lines);
    for (struct addrinfo *p = res; p != NULL; p = p->ai_next) {
        char buf[INET6_ADDRSTRLEN];
        if (p->ai_family == AF_INET) {
            struct sockaddr_in *sin = (struct sockaddr_in *)p->ai_addr;
            if (inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf))) {
                lm_string_push_str(out_lines, lm_str_lit(buf, strlen(buf)));
                lm_string_push_char(out_lines, '\n');
            }
        } else if (p->ai_family == AF_INET6) {
            struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)p->ai_addr;
            if (inet_ntop(AF_INET6, &sin6->sin6_addr, buf, sizeof(buf))) {
                lm_string_push_str(out_lines, lm_str_lit(buf, strlen(buf)));
                lm_string_push_char(out_lines, '\n');
            }
        }
    }
    freeaddrinfo(res);
    return 0;
}

int32_t lm_rt_tcp_connect(lm_slice_const_u8 host, uint16_t port) {
    if (lm_rt_has_nul(host)) { errno = EINVAL; return -1; }
    char *h = lm_rt_cstr_dup(host);
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%u", (unsigned)port);
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = NULL;
    int rc = getaddrinfo(h, pstr, &hints, &res);
    free(h);
    if (rc != 0 || !res) {
        if (errno == 0) errno = EHOSTUNREACH;
        return -1;
    }
    int fd = -1;
    int last_err = 0;
    for (struct addrinfo *p = res; p != NULL; p = p->ai_next) {
        int s = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (s < 0) { last_err = errno; continue; }
        lm_rt_set_cloexec(s);
        lm_rt_set_nosigpipe(s);
        if (connect(s, p->ai_addr, p->ai_addrlen) == 0) {
            fd = s;
            break;
        }
        last_err = errno;
        close(s);
    }
    freeaddrinfo(res);
    if (fd < 0) errno = last_err ? last_err : ECONNREFUSED;
    return (int32_t)fd;
}

int32_t lm_rt_tcp_bind(lm_slice_const_u8 host, uint16_t port) {
    if (lm_rt_has_nul(host)) { errno = EINVAL; return -1; }
    char *h = lm_rt_cstr_dup(host);
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%u", (unsigned)port);
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    struct addrinfo *res = NULL;
    int rc = getaddrinfo(h[0] ? h : NULL, pstr, &hints, &res);
    free(h);
    if (rc != 0 || !res) {
        if (errno == 0) errno = EINVAL;
        return -1;
    }
    int fd = -1;
    int last_err = 0;
    for (struct addrinfo *p = res; p != NULL; p = p->ai_next) {
        int s = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (s < 0) { last_err = errno; continue; }
        lm_rt_set_cloexec(s);
        int opt = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        if (bind(s, p->ai_addr, p->ai_addrlen) == 0 && listen(s, 128) == 0) {
            fd = s;
            break;
        }
        last_err = errno;
        close(s);
    }
    freeaddrinfo(res);
    if (fd < 0) errno = last_err ? last_err : EADDRINUSE;
    return (int32_t)fd;
}

int32_t lm_rt_tcp_accept(int32_t listen_fd) {
    struct sockaddr_storage ss;
    socklen_t sl = sizeof(ss);
    int cfd = accept((int)listen_fd, (struct sockaddr *)&ss, &sl);
    if (cfd >= 0) {
        lm_rt_set_cloexec(cfd);
        lm_rt_set_nosigpipe(cfd);
    }
    return (int32_t)cfd;
}

uint16_t lm_rt_sock_local_port(int32_t fd) {
    struct sockaddr_storage ss;
    socklen_t sl = sizeof(ss);
    if (getsockname((int)fd, (struct sockaddr *)&ss, &sl) != 0) return 0;
    if (ss.ss_family == AF_INET) return ntohs(((struct sockaddr_in *)&ss)->sin_port);
    if (ss.ss_family == AF_INET6) return ntohs(((struct sockaddr_in6 *)&ss)->sin6_port);
    return 0;
}

int32_t lm_rt_sock_set_timeout_ms(int32_t fd, uint64_t ms) {
    struct timeval tv;
    tv.tv_sec = (time_t)(ms / 1000ULL);
    tv.tv_usec = (suseconds_t)((ms % 1000ULL) * 1000ULL);
    int r1 = setsockopt((int)fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    int r2 = setsockopt((int)fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    return (r1 == 0 && r2 == 0) ? 0 : -1;
}

int32_t lm_rt_udp_bind(lm_slice_const_u8 host, uint16_t port) {
    if (lm_rt_has_nul(host)) { errno = EINVAL; return -1; }
    char *h = lm_rt_cstr_dup(host);
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%u", (unsigned)port);
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_flags = AI_PASSIVE;
    struct addrinfo *res = NULL;
    int rc = getaddrinfo(h[0] ? h : NULL, pstr, &hints, &res);
    free(h);
    if (rc != 0 || !res) {
        if (errno == 0) errno = EINVAL;
        return -1;
    }
    int fd = -1;
    int last_err = 0;
    for (struct addrinfo *p = res; p != NULL; p = p->ai_next) {
        int s = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (s < 0) { last_err = errno; continue; }
        lm_rt_set_cloexec(s);
        int opt = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        if (bind(s, p->ai_addr, p->ai_addrlen) == 0) {
            fd = s;
            break;
        }
        last_err = errno;
        close(s);
    }
    freeaddrinfo(res);
    if (fd < 0) errno = last_err ? last_err : EADDRINUSE;
    return (int32_t)fd;
}

int64_t lm_rt_udp_send_to(int32_t fd, lm_slice_const_u8 data, lm_slice_const_u8 host, uint16_t port) {
    if (lm_rt_has_nul(host)) { errno = EINVAL; return -1; }
    char *h = lm_rt_cstr_dup(host);
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%u", (unsigned)port);
    struct sockaddr_storage local_ss;
    socklen_t local_sl = sizeof(local_ss);
    int family = AF_UNSPEC;
    if (getsockname((int)fd, (struct sockaddr *)&local_ss, &local_sl) == 0) {
        if (local_ss.ss_family == AF_INET || local_ss.ss_family == AF_INET6) {
            family = local_ss.ss_family;
        }
    }
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = family;
    hints.ai_socktype = SOCK_DGRAM;
    struct addrinfo *res = NULL;
    int rc = getaddrinfo(h, pstr, &hints, &res);
    free(h);
    if (rc != 0 || !res) {
        if (errno == 0) errno = EHOSTUNREACH;
        return -1;
    }
    uint8_t dummy = 0;
    const void *p = (data.len > 0 && data.ptr != NULL) ? (const void *)data.ptr : (const void *)&dummy;
    ssize_t n = sendto((int)fd, p, data.len, 0, res->ai_addr, res->ai_addrlen);
    int saved = errno;
    freeaddrinfo(res);
    if (n < 0) errno = saved;
    return (int64_t)n;
}

int64_t lm_rt_udp_recv_from(int32_t fd, lm_slice_mut_u8 buf, lm_string *out_host, uint16_t *out_port) {
    struct sockaddr_storage src;
    socklen_t sl = sizeof(src);
    uint8_t dummy = 0;
    void *p = (buf.len > 0 && buf.ptr != NULL) ? (void *)buf.ptr : (void *)&dummy;
    ssize_t n = recvfrom((int)fd, p, buf.len, 0, (struct sockaddr *)&src, &sl);
    if (n < 0) return -1;
    char ip[INET6_ADDRSTRLEN];
    lm_string_clear(out_host);
    if (src.ss_family == AF_INET) {
        struct sockaddr_in *sin = (struct sockaddr_in *)&src;
        if (inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip))) {
            lm_string_push_str(out_host, lm_str_lit(ip, strlen(ip)));
        }
        *out_port = ntohs(sin->sin_port);
    } else if (src.ss_family == AF_INET6) {
        struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)&src;
        if (inet_ntop(AF_INET6, &sin6->sin6_addr, ip, sizeof(ip))) {
            lm_string_push_str(out_host, lm_str_lit(ip, strlen(ip)));
        }
        *out_port = ntohs(sin6->sin6_port);
    } else {
        *out_port = 0;
    }
    return (int64_t)n;
}

#endif /* LUMEN_RT_IMPLEMENTATION */

#endif /* LUMEN_RT_H */
