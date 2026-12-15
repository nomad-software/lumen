# Lumen Allocators Guide

Lumen provides explicit, composable allocators without lifetime annotations, garbage collection, or extra generic parameters on containers. Every heap container uses the global allocator by default and accepts a shared `Allocator` handle when you want custom allocation behavior.

This guide explains how Lumen's allocator model works, documents every built-in allocator in the prelude and `std.alloc`, and shows when to choose and compose them.

---

## 1. How Allocators Work in Lumen

### 1.1 The `Allocator` Handle

`Allocator` is a predeclared, thread-safe (`Send`), reference-counted handle to an allocator implementation:

```lumen
Allocator.global() -> Allocator
func clone(self: in Allocator) -> Allocator
```

- **Zero overhead for the global allocator:** `Allocator.global()` carries a `NULL` control pointer and skips all atomic reference counting and vtable dispatch, calling C `malloc` / `realloc` / `free` directly.
- **No lifetime annotations or allocator generics:** A `List!(i32)` allocated from an `Arena` has the exact same type `List!(i32)` as one allocated from the global heap. Each container stores a cloned `Allocator` handle alongside its data pointer, keeping the underlying allocator alive until every container allocated from it has been dropped.
- **Thread safety:** Because `Allocator` is unconditionally `Send`, all built-in allocators synchronize internal state safely across `scope`/`spawn` tasks. Reference-count overflow traps rather than wrapping.

### 1.2 Passing Allocators to Containers

Built-in containers and `std.collections` types accept an `Allocator` via `*NewIn` / `newIn` constructors:

| Type | Default constructor | Custom allocator constructor |
|---|---|---|
| `Alloc!(T)` | `Alloc.new!(T)(val)` | `Alloc.newIn!(T)(alloc, val)` |
| `List!(T)` | `List.new!(T)()` | `List.newIn!(T)(alloc)` |
| `String` | `String.new()` / `String.from(s)` | `String.newIn(alloc)` / `String.fromIn(alloc, s)` |
| `Map!(K, V)` | `collections.Map.new!(K, V)()` | `collections.Map.newIn!(K, V)(alloc)` |
| `Set!(T)` | `collections.Set.new!(T)()` | `collections.Set.newIn!(T)(alloc)` |
| `IndexedMap!(K, V)` | `collections.IndexedMap.new!(K, V)()` | `collections.IndexedMap.newIn!(K, V)(alloc)` |
| `IndexedSet!(T)` | `collections.IndexedSet.new!(T)()` | `collections.IndexedSet.newIn!(T)(alloc)` |
| `Deque!(T)` | `collections.Deque.new!(T)()` | `collections.Deque.newIn!(T)(alloc)` |
| `BinaryHeap!(T)` | `collections.BinaryHeap.new!(T)()` | `collections.BinaryHeap.newIn!(T)(alloc)` |
| `BitSet` | `collections.BitSet.new()` | `collections.BitSet.newIn(alloc)` |
| `BTreeMap!(K, V)` | `collections.BTreeMap.new!(K, V)()` | `collections.BTreeMap.newIn!(K, V)(alloc)` |
| `BTreeSet!(T)` | `collections.BTreeSet.new!(T)()` | `collections.BTreeSet.newIn!(T)(alloc)` |
| `LruCache!(K, V)` | `collections.LruCache.new!(K, V)(cap)` | `collections.LruCache.newIn!(K, V)(alloc, cap)` |
| `Pool!(T)` | `collections.Pool.new!(T)()` | `collections.Pool.newIn!(T)(alloc)` |

All `std.collections` containers also expose `c.allocator() -> Allocator` to retrieve a clone of their backing allocator.

### 1.3 Safe `reset()` and `dispose()`

Bump allocators (`Arena` and `FixedBufferAllocator`) reclaim all memory at once via `reset()`. Because Lumen guarantees memory safety without lifetimes, `reset()` checks at runtime that the allocator's reference count is `1` (meaning no containers or cloned `Allocator` handles are still alive).

If any container allocated from the bump allocator is still in scope, call `dispose(container)` first—otherwise `reset()` traps:

```lumen
var arena = Arena.new();
var items = List.newIn!(i32)(arena.allocator());
items.push(10);
items.push(20);

dispose(items); // drops `items` and releases its Allocator handle
arena.reset();  // safe: refcount == 1
```

Similarly, `withFixedBuffer(buf, f)` checks that no container or `Allocator` handle escaped the callback `f` before returning, trapping if the reference count is greater than `1`.

### 1.4 Out-of-Memory Handling (`AllocError!(V)`)

By default, allocation methods such as `List.push` and `String.pushStr` **trap** on out-of-memory (never returning or dereferencing `NULL`).

When working with bounded allocators like `FixedBufferAllocator`, use fallible `try*` methods (such as `List.tryPush` or `Map.tryInsert`). On failure they return `Err(AllocError!(V))`, returning ownership of the rejected value in `err.value`:

```lumen
import std.alloc.{FixedBufferAllocator, allocator};

func tryAdd() {
    var fba = FixedBufferAllocator.owned(16usize);
    var list = List.newIn!(i64)(fba.allocator());

    match list.tryPush(42i64) {
        Ok(_) => {}
        Err(e) => {
            // Allocation failed; `e.value` gives back 42i64
            let rejected = e.value;
            let _ = rejected;
        }
    }
    dispose(list);
}
```

---

## 2. Quick Selection Guide

| Allocator | Module | Backing store | Reclaims individual `free`? | Bulk `reset()`? | Sync mechanism | Best for |
|---|---|---|---|---|---|---|
| `Allocator.global()` | Prelude | C `malloc`/`free` | Yes | No | libc allocator | General-purpose, long-lived, mixed-lifetime data |
| `Arena` | Prelude & `std.alloc` | Growable `malloc` chunks | No (no-op) | Yes | Mutex | Phase/request/AST graphs with unbounded size freed together |
| `FixedBufferAllocator` | `std.alloc` | Caller `[u8]` slice or owned heap buffer | No (no-op; in-place tail `realloc`) | Yes | Lock-free atomic CAS | Hot per-request/per-frame scratch memory, stack buffers, hard caps |
| `AlignedAllocator` | `std.alloc` | Parent `Allocator` | Delegates to parent | No | Delegates to parent | Cache-line (64B), SIMD (16/32/64B), or page-aligned buffers |
| `FreeListAllocator` | `std.alloc` | `malloc` + recycled block list | Yes (caches freed blocks) | No | Mutex | Repetitive alloc/free of similar-sized blocks (see caveats in §3.5) |
| `FallbackAllocator` | `std.alloc` | Primary + secondary `Allocator` | Routes to owning allocator | Via primary* | Delegates to children | Fast stack/fixed primary buffer that gracefully spills to heap |
| `TrackingAllocator` | `std.alloc` | Parent `Allocator` | Delegates to parent | No | Mutex | Leak checks in tests, peak memory profiling, `std.testing.bench` |

\* `FallbackAllocator` itself does not have a `reset()` method; if its primary is a `FixedBufferAllocator` or `Arena`, you can reset the primary only after all containers (and the `FallbackAllocator` itself) have been disposed.

---

## 3. Available Allocators

### 3.1 Global Allocator (`Allocator.global()`)

**What it is:**  
The default process-wide heap allocator, backed directly by the C standard library's `malloc`, `realloc`, and `free`. Its handle has `ctrl == NULL`, so passing or dropping it incurs zero atomic reference-counting overhead and zero vtable indirection.

**API:**
```lumen
Allocator.global() -> Allocator
```

**When to use it:**
- Default choice for general-purpose application data with independent, dynamic lifetimes.
- When you need to pass a standard heap allocator into a generic helper or as the secondary/parent allocator of a `FallbackAllocator`, `AlignedAllocator`, or `TrackingAllocator`.
- Note: You can swap the underlying system allocator at link time (e.g., `-lmimalloc` or `-ljemalloc` via `lumen build -l` or `lumen.toml`) without changing Lumen code.

**When not to use it:**
- Tight inner loops creating and discarding many temporary containers per request or per frame (prefer `FixedBufferAllocator` or `Arena`).
- When you require alignment stricter than C's `max_align_t` (wrap with `AlignedAllocator`).

---

### 3.2 `Arena`

**What it is:**  
A growable, chunked bump allocator. Allocations advance a pointer inside the current chunk; when a chunk fills up, `Arena` allocates a new chunk (at least `default_cap`, minimum 4096 bytes, or large enough to fit the request). Individual `free` calls are no-ops, and all memory is reclaimed in bulk on `reset()` or drop.

`Arena` is both predeclared in the prelude and re-exported from `std.alloc`.

**API:**
```lumen
Arena.new() -> Arena                        // default chunk size: 4096 bytes
Arena.withCap(initial_cap: usize) -> Arena  // minimum 4096 bytes
func allocator(self: in Arena) -> Allocator
func reset(self: inout Arena)               // retains first chunk, frees extra chunks
```

**Behavior details:**
- `reset()` sets the first chunk's cursor back to `0` (so the next round reuses it without calling `malloc`) and frees any overflow chunks allocated since the previous reset.
- `realloc` allocates a new block and copies the old bytes (previous space is reclaimed on `reset()` or drop).
- Traps if `reset()` is called while any container or cloned `Allocator` handle is still live.

**When to use it:**
- Request-scoped, frame-scoped, or compiler-pass data where many objects share the same lifetime and the total size isn't known upfront (ASTs, IR graphs, JSON documents, HTTP request handlers).
- Building tree/graph structures (`List`, `String`, `Alloc`, `Map`) that you want to tear down in $O(1)$ chunks rather than freeing hundreds of individual blocks.

**When not to use it:**
- Long-lived loops that repeatedly grow/shrink containers *without* calling `reset()`—because individual frees are no-ops, memory will grow monotonically until `reset()` or drop.
- Fixed upper-bound hot loops where you want zero heap allocations entirely (prefer `FixedBufferAllocator`).

**Example:**
```lumen
func processBatch() {
    var arena = Arena.withCap(65536usize);

    for round in 0..100 {
        var names = List.newIn!(String)(arena.allocator());
        for i in 0..50 {
            var s = String.fromIn(arena.allocator(), "item");
            names.push(s);
        }
        // ... use `names` ...
        dispose(names);
        arena.reset(); // reuses the 64 KiB chunk with zero malloc calls
    }
}
```

---

### 3.3 `FixedBufferAllocator`

**What it is:**  
A lock-free bump allocator over a fixed-size byte buffer—either a caller-owned slice (commonly a stack array via `withFixedBuffer`) or a single owned heap buffer (`FixedBufferAllocator.owned`). Once the buffer is full, allocations fail (trapping on `push`, or returning `Err(AllocError)` on `tryPush`) until `reset()` is called.

**API (`std.alloc`):**
```lumen
pub struct FixedBufferAllocator

pub func withFixedBuffer(buf: inout [u8], f: inout func(inout FixedBufferAllocator))
pub func FixedBufferAllocator.owned(cap: usize) -> FixedBufferAllocator
pub func allocator(self: in FixedBufferAllocator) -> Allocator
pub func reset(self: inout FixedBufferAllocator)
pub func used(self: in FixedBufferAllocator) -> usize
```

**Behavior details:**
- Uses an atomic CAS bump loop—no mutex lock on allocation.
- **In-place tail `realloc` optimization:** If the most recently allocated block grows (common when pushing into a single `List` or `String`), `FixedBufferAllocator` extends it in place without copying or wasting buffer space.
- `withFixedBuffer` traps when `f` returns if any container or cloned `Allocator` handle escaped the callback (preventing dangling pointers into the borrowed slice).
- `reset()` resets `used()` to `0` and traps if any allocation or cloned `Allocator` handle is still live.
- Note that the small control block (`lm_fixed_alloc_ctrl`) is allocated once when creating the `FixedBufferAllocator`, while all subsequent container allocations inside the loop come purely from `buf` with zero heap traffic.

**When to use it:**
- High-throughput per-request or per-frame scratch allocation where an upper bound is known (e.g., a 64–256 KiB stack buffer reused across thousands of iterations).
- Parallel worker threads (`scope`/`spawn`) where each worker keeps its own stack buffer—eliminating all global allocator contention.
- Hard memory budgets or deterministic OOM testing (combined with `tryPush` / `tryInsert`).
- As the `primary` allocator inside a `FallbackAllocator` (stack fast path + heap spillover).

**When not to use it:**
- Unbounded data where exhaustion shouldn't fail (pair with `FallbackAllocator` or use `Arena`).
- Long-lived workloads with frequent alloc/free churn without resets (individual `free` is a no-op).

**Example (stack-backed scratch buffer with `reset`):**
```lumen
import std.alloc.{FixedBufferAllocator, withFixedBuffer, allocator, reset, used};

func runScratch() {
    var buf: [65536]u8 = [0u8; 65536];
    withFixedBuffer(buf, func(fba: inout FixedBufferAllocator) {
        for _ in 0..1000 {
            var tmp = List.newIn!(u64)(fba.allocator());
            for i in 0u64..128u64 {
                tmp.push(i * 2u64);
            }
            let _ = fba.used();
            dispose(tmp);
            fba.reset();
        }
    });
}
```

---

### 3.4 `AlignedAllocator`

**What it is:**  
An allocator adapter wrapping any parent `Allocator` that guarantees every returned pointer is aligned to at least `min_align` bytes (rounded up to the next power of two, minimum `sizeof(void*)`).

**API (`std.alloc`):**
```lumen
pub struct AlignedAllocator

pub func AlignedAllocator.new(parent: in Allocator, min_align: usize) -> AlignedAllocator
pub func allocator(self: in AlignedAllocator) -> Allocator
```

**Behavior details:**
- Over-allocates from `parent` by `req_align + sizeof(void*)`, aligns the returned pointer, and stores the original raw pointer immediately before the aligned address so `free` can return the exact block to `parent`.
- `realloc` allocates a new aligned block, copies the payload, and frees the old block via `parent`.

**When to use it:**
- Avoiding false sharing across threads by aligning per-thread data to cache lines (`64usize` or `128usize`).
- SIMD / vectorized buffers (`16usize`, `32usize`, `64usize`) or C FFI / DMA / direct-I/O buffers requiring strict alignment beyond `malloc`'s default alignment.

**When not to use it:**
- Normal Lumen structs and primitives—standard alignment is already handled automatically by `List`, `Alloc`, and `Arena`.
- Huge numbers of tiny allocations, because every allocation pays `req_align + sizeof(void*)` bytes of padding overhead.

**Example:**
```lumen
import std.alloc.{AlignedAllocator, allocator};

func makeCacheAligned() -> List!(u64) {
    let aligned = AlignedAllocator.new(Allocator.global(), 64usize);
    var data = List.newIn!(u64)(aligned.allocator());
    data.push(1u64);
    data.push(2u64);
    return data; // `data` keeps the AlignedAllocator handle alive safely
}
```

---

### 3.5 `FreeListAllocator`

**What it is:**  
A heap-backed allocator that caches freed blocks on an internal mutex-guarded intrusive free list and recycles them on subsequent allocations instead of immediately returning them to `free()`. All cached blocks are freed when the `FreeListAllocator` (and all containers holding handles to it) are dropped.

**API (`std.alloc`):**
```lumen
pub struct FreeListAllocator

pub func FreeListAllocator.new(initial_cap: usize) -> FreeListAllocator
pub func allocator(self: in FreeListAllocator) -> Allocator
```

**When to use it:**
- Workloads that repeatedly allocate and drop containers of **uniform or very similar sizes** within a scoped subsystem, where you want to recycle freed blocks without hitting `malloc`/`free` on every cycle and without doing a full `Arena.reset()`.

**Current implementation caveats (important):**
- **Linear first-fit scan:** Allocation walks the free list linearly (`O(n)` in the number of cached free blocks) under a mutex and returns the first block with `block.capacity >= need` that also satisfies the requested alignment, falling back to a fresh over-aligned heap allocation.
- **No splitting or coalescing:** If a large freed block (e.g., 4096 bytes) is reused for a small request (e.g., 32 bytes), its full original capacity is preserved when returned to the free list (never shrunk), though excess bytes are not split off for concurrent smaller requests. Avoid mixing widely varying allocation sizes in the same `FreeListAllocator`.
- **Alignment:** Honors arbitrary power-of-two alignments (including alignments stricter than `max_align_t`).
- **`initial_cap` parameter:** Accepted by `FreeListAllocator.new(initial_cap)` for API compatibility, though the current runtime allocates blocks on demand.

**Example:**
```lumen
import std.alloc.{FreeListAllocator, allocator};

func recycleBuffers() {
    let fl = FreeListAllocator.new(4096usize);

    var a = List.newIn!(u64)(fl.allocator());
    for i in 0u64..32u64 { a.push(i); }
    dispose(a); // block is pushed onto `fl`'s free list

    var b = List.newIn!(u64)(fl.allocator());
    for i in 0u64..32u64 { b.push(i * 10u64); } // reuses the recycled block
    dispose(b);
}
```

---

### 3.6 `FallbackAllocator`

**What it is:**  
A composite allocator that tries `primary` first and automatically delegates to `secondary` whenever `primary` returns OOM. Each allocation is tagged with a small header recording which allocator served it so `free` routes back to the right one.

**API (`std.alloc`):**
```lumen
pub struct FallbackAllocator

pub func FallbackAllocator.new(primary: in Allocator, secondary: in Allocator) -> FallbackAllocator
pub func allocator(self: in FallbackAllocator) -> Allocator
```

**Behavior details:**
- Prepends an alignment-preserving tag (`max(align, sizeof(size_t))` rounded up to a power of two) to every allocation to record whether it came from `primary` or `secondary`.
- `realloc` allocates a fresh block (trying `primary`, then `secondary`), copies the bytes, and frees the old block on its original allocator.

**When to use it:**
- **"Fast path on stack, safe spillover on heap":** Pair a stack-backed `FixedBufferAllocator` (`primary`) with `Allocator.global()` or an `Arena` (`secondary`). Typical small inputs never touch the heap, while unexpectedly large inputs still succeed cleanly instead of failing.

**When not to use it:**
- Tiny allocations where the per-allocation header padding matters, or when you *want* hard failure on OOM (use `FixedBufferAllocator` directly with `try*` methods).

**Example:**
```lumen
import std.alloc.{FixedBufferAllocator, FallbackAllocator, withFixedBuffer, allocator};

func parseWithStackFastPath(n: usize) -> usize {
    var stack_buf: [4096]u8 = [0u8; 4096];
    var count: usize = 0usize;

    withFixedBuffer(stack_buf, func(primary: inout FixedBufferAllocator) {
        let fb = FallbackAllocator.new(primary.allocator(), Allocator.global());
        var items = List.newIn!(u64)(fb.allocator());
        for i in 0usize..n {
            items.push(cast!(u64)(i)); // uses stack_buf until full, then spills to heap
        }
        count = items.len();
        dispose(items);
        dispose(fb); // release FallbackAllocator's handle to `primary` before leaving scope
    });
    return count;
}
```

---

### 3.7 `TrackingAllocator` and `TrackingStats`

**What it is:**  
An instrumenting wrapper around any parent `Allocator` that records allocation counts, deallocation counts, cumulative bytes allocated/freed, current live bytes, and peak live bytes.

**API (`std.alloc`):**
```lumen
pub struct TrackingStats {
    pub alloc_count: u64,
    pub free_count: u64,
    pub bytes_allocated: u64,
    pub bytes_freed: u64,
    pub live_bytes: u64,
    pub peak_bytes: u64,
}

pub struct TrackingAllocator

pub func TrackingAllocator.new(parent: in Allocator) -> TrackingAllocator
pub func TrackingAllocator.global() -> TrackingAllocator
pub func allocator(self: in TrackingAllocator) -> Allocator
pub func stats(self: in TrackingAllocator) -> TrackingStats
```

**Behavior details:**
- Wraps `alloc`, `realloc` (counting the old size as freed and new size as allocated), and `free` under a mutex.
- `peak_bytes` preserves the high-water mark even after all memory is freed (`live_bytes == 0`).
- Also powers `std.testing.bench.measureTracked`, `measureTrackedBytes`, and `Runner.runTracked` to report `B/op` and `allocs/op` in benchmarks without hidden global hooks.

**When to use it:**
- Unit tests asserting zero leaks (`tr.stats().live_bytes == 0u64`) or zero allocations on hot paths (`tr.stats().alloc_count == 0u64`).
- Profiling peak memory usage and allocation churn of a specific subsystem or algorithm.
- Verifying that a wrapper allocator (such as `AlignedAllocator` or `FallbackAllocator`) properly delegates frees to its parent.

**When not to use it:**
- Contended multi-threaded production hot paths (every allocation acquires a mutex to update counters).

**Example:**
```lumen
import std.alloc.{TrackingAllocator, allocator, stats};
import std.testing.assert;

@test
func test_no_leaks_and_bounded_peak() {
    let tr = TrackingAllocator.global();

    var data = List.newIn!(u64)(tr.allocator());
    for i in 0u64..100u64 {
        data.push(i);
    }
    assert.isTrue(tr.stats().live_bytes >= 800u64, "allocated buffer is live");

    dispose(data);
    let s = tr.stats();
    assert.eqI64(cast!(i64)(s.live_bytes), 0i64, "no memory leaked");
    assert.isTrue(s.peak_bytes >= 800u64, "peak_bytes preserved after free");
}
```

---

## 4. Common Composition Patterns

Because `AlignedAllocator`, `FallbackAllocator`, and `TrackingAllocator` all wrap any `Allocator`, they can be stacked cleanly:

1. **Stack fast path + tracked heap spillover (verify how often spillover happens):**
   ```lumen
   withFixedBuffer(buf, func(primary: inout FixedBufferAllocator) {
       let heap_tracker = TrackingAllocator.global();
       let fb = FallbackAllocator.new(primary.allocator(), heap_tracker.allocator());
       // ... allocate from fb.allocator() ...
       // heap_tracker.stats().alloc_count tells you how many allocations spilled to heap
   });
   ```

2. **Tracked aligned allocations:**
   ```lumen
   let tr = TrackingAllocator.global();
   let aligned = AlignedAllocator.new(tr.allocator(), 64usize);
   // `tr.stats()` observes the true underlying bytes allocated (including alignment padding)
   ```

3. **Contention-free parallel scratch allocation:**  
   Inside `scope { spawn { ... } }`, give each spawned worker its own stack array `[N]u8` and `withFixedBuffer(...)`. Each thread bumps and resets its own local buffer with zero cross-thread sharing or global allocator lock contention (see [benchmarks/lumen/arena_parallel.lm](../benchmarks/lumen/arena_parallel.lm)).

---

## 5. Related Pooling Types (Not `Allocator`s)

Two standard-library types are often confused with allocators because they manage object reuse, but they are typed containers rather than `Allocator` implementations:

- **`std.collections.Pool!(T)` & `Handle!(T)`:** A generational arena storing values of a single type `T` and returning `Copy` generational handles (`Handle!(T)`) that safely reject stale/removed indices. Ideal for entity/component storage, graphs, and scene nodes where you want handle-based indexing. `Pool!(T)` itself accepts an `Allocator` via `Pool.newIn!(T)(alloc)`.
- **`std.sync.ReusePool!(T: Send)`:** A thread-safe bounded/unbounded object cache (`get()` / `put()`) for reusing expensive-to-construct owned objects (such as pre-sized `String` or `List!(u8)` buffers) across threads, similar to Go's `sync.Pool`.

---

## 6. Notes & Current Limitations

- **Closed allocator set:** All built-in `Allocator` implementations currently live in the C11 runtime ([runtime/lumen_rt.h](../runtime/lumen_rt.h)); there is not yet a pure-Lumen interface for constructing custom `Allocator` handles from user code.
- **`Arena` backing store:** `Arena` currently allocates its chunks directly via `malloc` and does not yet have a parent-backed `Arena.newIn(parent)` constructor.
- **`Rc!(T)`:** `Rc.new!(T)(val)` currently uses the global allocator only.
- **Dispose before reset or leaving `withFixedBuffer`:** Remember to `dispose()` every container—and any composite allocator wrapper like `FallbackAllocator`—that holds a clone of an `Arena` or `FixedBufferAllocator` handle before calling `reset()` or returning from `withFixedBuffer`.
