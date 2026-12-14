# Lumen Standard Library Specification

## 1. Overview

The Lumen standard library lives under the `std` namespace (bundled under `std/`, 91 modules) and follows [spec.md](spec.md) and [grammar.ebnf](grammar.ebnf).

### 1.1 Design conventions

- **Unified namespace:** All modules live under `std.*`. Modules that do not allocate or depend on OS services are noted as *freestanding*, and buffer-writing APIs use the `*Into` suffix (`inout [u8]` destination, returning bytes written).
- **Second-class references ([spec.md §7.3](spec.md)):** Library functions never return references. Borrowed parameters use `in T`, `inout T`, `in [T]`, `inout [T]`, and `in str`. Interior access uses non-escaping closure projections (`with`, `splitAt`, `splitOnce`), index bounds `(usize, usize)`, or `Option!(T)` copies/clones.
- **Explicit errors:** Fallible operations return `Result!(T, E)` or `Option!(T)`. Default heap allocations trap on OOM; fallible container operations use the `try*` prefix (`tryPush`, `tryInsert`, `tryAlloc`).
- **Type-qualified constructors ([spec.md §4.2](spec.md)):** Standard-library types expose their constructors and factories as type-qualified static functions (`Type.new`, `Type.newIn`, `Type.from*`, `Type.parse`, etc.), matching the built-in types (`List.new`, `String.from`, `Arena.new`, `Mutex.new`).
- **Explicit allocators ([spec.md §7.6](spec.md), [allocators.md](allocators.md)):** Heap containers default to the global allocator (`Type.new`) and accept a shared `Allocator` handle via `Type.newIn(alloc)`.
- **No dynamic dispatch ([spec.md §5.5](spec.md)):** Generic algorithms and I/O adapters are monomorphized over interface bounds (`!(R: Reader, W: Writer)`).

---

## 2. Prelude & Built-in Types

Predeclared names from [spec.md §2.4](spec.md) are available in every module without an `import`.

### 2.1 Core types & functions

```lumen
enum Option!(T) { Some(T), None }
enum Result!(T, E) { Ok(T), Err(E) }

func isSome!(T)(self: in Option!(T)) -> bool
func isNone!(T)(self: in Option!(T)) -> bool
func unwrapOr!(T)(self: own Option!(T), fallback: own T) -> T
func orPanic!(T)(self: own Option!(T), msg: in str) -> T
func map!(T, U)(self: own Option!(T), f: inout func(own T) -> U) -> Option!(U)

func isOk!(T, E)(self: in Result!(T, E)) -> bool
func isErr!(T, E)(self: in Result!(T, E)) -> bool
func unwrapOr!(T, E)(self: own Result!(T, E), fallback: own T) -> T
func orPanic!(T, E)(self: own Result!(T, E), msg: in str) -> T
func map!(T, U, E)(self: own Result!(T, E), f: inout func(own T) -> U) -> Result!(U, E)
func mapErr!(T, E, F)(self: own Result!(T, E), f: inout func(own E) -> F) -> Result!(T, F)

func panic(msg: in str)                   // diverges; aborts without unwinding
func dispose!(T)(x: own T)                // drops x immediately
func cast!(T)(x: ...) -> T                // explicit conversion (spec §6.2)
func char.fromU32(x: u32) -> Option!(char)
```

### 2.2 Core interfaces

`Send` and `Iterable!(T)` are in the prelude; the other foundational interfaces live in `std.cmp` (`Eq`, `Ord`), `std.mem` (`Clone`), `std.hash` (`Hasher`, `Hash`), and `std.fmt` (`Writer`, `Format`). Standard conformances for primitive types (`bool`, `char`, integer types, and floats for `Clone`) and `String` are provided in `std.cmp`, `std.mem`, and `std.hash`.

```lumen
interface Send {}

interface Iterable!(T) {
    func each(self: in Self, f: inout func(in T) -> bool);
}

interface Eq {
    func eq(self: in Self, other: in Self) -> bool;
}

interface Ord {
    func cmp(self: in Self, other: in Self) -> Ordering;
}

interface Clone {
    func clone(self: in Self) -> Self;
}

interface Hasher {
    func write(self: inout Self, bytes: in [u8]);
}

interface Hash {
    func hash!(H: Hasher)(self: in Self, h: inout H);
}

interface Format {
    func format!(W: fmt.Writer)(self: in Self, w: inout W) -> Result!(void, fmt.Error);
}
```

### 2.3 Strings, slices, and heap containers

#### `str` & `cstr` (built-in)
- `func len(self: in str) -> usize`, `func isEmpty(self: in str) -> bool`
- `s.bytes()` — built-in `in [u8]` slice projection (passes raw UTF-8 bytes directly to `in [u8]` parameters and supports byte sub-slicing, [spec.md §3.4](spec.md))
- `func ptr(self: cstr) -> *const u8`, `func len(self: cstr) -> usize`

#### `String` (owned growable UTF-8 string)
```lumen
String.new() -> String
String.newIn(alloc: Allocator) -> String
String.withCap(cap: usize) -> String
String.from(s: in str) -> String
String.fromIn(alloc: Allocator, s: in str) -> String
String.fromUtf8(bytes: in [u8]) -> Result!(String, utf8.Error)

func len(self: in String) -> usize
func isEmpty(self: in String) -> bool
func push(self: inout String, c: char)
func pushStr(self: inout String, s: in str)
func clear(self: inout String)
func clone(self: in String) -> String
```
Functions taking `in str` accept both `str` and borrowed `String` ([spec.md §3.1](spec.md)).

#### `List!(T)` (owned growable array)
```lumen
List.new!(T)() -> List!(T)
List.newIn!(T)(alloc: Allocator) -> List!(T)
List.withCap!(T)(cap: usize) -> List!(T)

func len!(T)(self: in List!(T)) -> usize
func isEmpty!(T)(self: in List!(T)) -> bool
func push!(T)(self: inout List!(T), item: own T)
func tryPush!(T)(self: inout List!(T), item: own T) -> Result!(void, alloc.AllocError!(T))
func pop!(T)(self: inout List!(T)) -> Option!(T)
func take!(T)(self: inout List!(T), i: usize) -> T                // removes and returns index i, shifting later elements
func swapRemove!(T)(self: inout List!(T), i: usize) -> T          // O(1) remove by swapping with last element
func replace!(T)(self: inout List!(T), i: usize, val: own T) -> T // stores val at i and returns previous element
func swap!(T)(self: inout List!(T), i: usize, j: usize)
func truncate!(T)(self: inout List!(T), newLen: usize)
func clear!(T)(self: inout List!(T))
func get!(T)(self: in List!(T), i: usize) -> Option!(T)           // Copy T
func with!(T)(self: inout List!(T), i: usize, f: inout func(inout T))
func withRef!(T)(self: in List!(T), i: usize, f: inout func(in T))
func splitAt!(T)(self: inout List!(T), mid: usize, f: inout func(inout [T], inout [T]))
```
`List!(T)` conforms to `Iterable!(T)`. Slices `in [T]` / `inout [T]` provide `len`, `isEmpty`, `swap`, and `splitAt`.

#### `Alloc!(T)`, `Rc!(T)`, and `Allocator`
```lumen
Alloc.new!(T)(val: own T) -> Alloc!(T)
Alloc.newIn!(T)(alloc: Allocator, val: own T) -> Alloc!(T)
func with!(T)(self: inout Alloc!(T), f: inout func(inout T))
func withRef!(T)(self: in Alloc!(T), f: inout func(in T))
func intoInner!(T)(self: own Alloc!(T)) -> T

Rc.new!(T)(val: own T) -> Rc!(T)
func clone!(T)(self: in Rc!(T)) -> Rc!(T)                       // non-atomic refcount; not Send
func with!(T)(self: in Rc!(T), f: inout func(in T))

Allocator.global() -> Allocator                                  // thread-safe ref-counted handle
func clone(self: in Allocator) -> Allocator
```

#### `Atomic!(T)`, `Mutex!(T)`, and `channel!(T)`
```lumen
Atomic.new!(T)(val: T) -> Atomic!(T)                             // bool, integer primitives, raw pointers
func load!(T)(self: in Atomic!(T)) -> T
func store!(T)(self: in Atomic!(T), val: T)
func swap!(T)(self: in Atomic!(T), val: T) -> T
func compareExchange!(T)(self: in Atomic!(T), expected: T, desired: T) -> bool
func fetchAdd!(T)(self: in Atomic!(T), delta: T) -> T            // integer T
func fetchSub!(T)(self: in Atomic!(T), delta: T) -> T            // integer T
// Ordered variants: loadWith, storeWith, swapWith, compareExchangeWith, fetchAddWith, ... taking sync.MemoryOrder

Mutex.new!(T: Send)(val: own T) -> Mutex!(T)
func lock!(T: Send)(self: in Mutex!(T), f: inout func(inout T))

func channel!(T: Send)() -> (Sender!(T), Receiver!(T))
func clone!(T: Send)(self: in Sender!(T)) -> Sender!(T)
func clone!(T: Send)(self: in Receiver!(T)) -> Receiver!(T)
func send!(T: Send)(self: in Sender!(T), val: own T) -> Result!(void, sync.SendError!(T))
func trySend!(T: Send)(self: in Sender!(T), val: own T) -> Result!(void, sync.TrySendError!(T))
func recv!(T: Send)(self: in Receiver!(T)) -> Option!(T)
func tryRecv!(T: Send)(self: in Receiver!(T)) -> Result!(T, sync.TryRecvError)
```

---

## 3. Core & Low-Level Modules

All modules in this section are freestanding (zero OS dependencies; `*Into` functions perform no heap allocation).

| Module | Key Types & Signatures | Description |
|---|---|---|
| `std.cmp` | `interface Eq`, `interface Ord`; `enum Ordering { Less, Equal, Greater }`; `reverse(self: Ordering) -> Ordering`; `then(self: Ordering, next: Ordering) -> Ordering`; `ofI64(a: i64, b: i64) -> Ordering` | Equality, ordering interfaces, and three-way comparison. |
| `std.mem` | `interface Clone`; `swap!(T)(a: inout T, b: inout T)`; `replace!(T)(dst: inout T, val: own T) -> T`; `forget!(T)(val: own T)`; `sizeOf!(T)() -> usize`; `alignOf!(T)() -> usize`; `struct MaybeUninit!(T)` (`uninit`, `new`, `write`, `asMutPtr`, `assumeInit` *(unsafe)*); `struct UnsafeCell!(T)` (`new`, `get`, `intoInner` *(unsafe)*) | Cloning, memory utilities, uninitialized storage, and interior mutability building blocks. |
| `std.ptr` | `null!(T)() -> *const T`; `nullMut!(T)() -> *inout T`; `isNull(self: *const T) -> bool`; `read`/`write`/`offset`/`copy`/`copyNonOverlapping` *(unsafe)* | Raw pointer helpers complementing [spec.md §3.7](spec.md) and [§9](spec.md). |
| `std.bits` | `leadingZeros`/`trailingZeros`/`countOnes`/`bitWidth`/`rotateLeft`/`rotateRight`/`reverseBytes`/`reverseBits`/`isPow2`/`nextPow2`/`alignUp`/`alignDown`; `addCarry`/`subBorrow`/`mulWide`; `struct Flags` (`empty`, `fromBits`, `has`, `set`, `clear`, `toggle`, `unionWith`, `intersectWith`); `struct Reader`, `struct Writer` (`readBits`, `writeBits`, `alignToByte`) | Bit manipulation, bitflags, and bitstream reading/writing. |
| `std.math` | Constants `PI`, `TAU`, `E`; `inf`/`negInf`/`nan`; `toBits`/`fromBits`; `abs`/`copySign`/`floor`/`ceil`/`trunc`/`round`/`roundEven`/`mod`/`remainder`/`mulAdd`/`minF64`/`maxF64`/`clampF64`/`hypot`/`lerp`; `isNaN`/`isInf`/`isFinite`/`isClose`/`nextUp`/`nextDown`; trig, hyperbolic, `sqrt`, `exp`, `log`, `pow` | IEEE-754 floating-point math. |
| `std.num` | `struct Wrapping!(T)` (`new`, `add`, `sub`, `mul`), `struct Saturating!(T)` (`new`, `add`, `sub`, `mul`) | Explicit wrapping and saturating integer wrappers. |
| `std.complex` | `struct Complex64`, `struct Complex32` (`new`, `fromPolar`, `add`, `sub`, `mul`, `div`, `conj`, `abs`, `arg`, `exp`) | Complex floating-point numbers (`Copy`). |
| `std.numeric` | `gcd`, `lcm`, `sumPrecise(xs: in [f64]) -> f64`, `dotProduct`, `euclideanDistance`, `cosineSimilarity`, `normalize`, `bisect`, `secant` | Numerical routines and root finding. |
| `std.ascii` | `isUpper`, `isLower`, `isAlpha`, `isDigit`, `isHexDigit`, `isAlphaNum`, `isSpace`, `isControl`, `isPrintable`, `toLower`, `toUpper`, `equalIgnoreCase(a: in str, b: in str) -> bool` | ASCII byte classification and case folding. |
| `std.utf8` | `enum Error`; `isValidScalar(cp: u32) -> bool`; `encodedLen(c: char) -> usize`; `encodeChar(c: char, buf: inout [u8]) -> usize`; `decodeChar(bytes: in [u8]) -> (char, usize)`; `decodeCharChecked(bytes: in [u8]) -> Result!((char, usize), Error)`; `decodeLastChar`; `isValid(bytes: in [u8]) -> bool`; `charCount(s: in str) -> usize` | UTF-8 validation and scalar encoding/decoding. |
| `std.utf16` | `isSurrogate`, `decodeSurrogate`, `encodeChar`, `encodeInto(s: in str, dst: inout [u16]) -> Result!(usize, Error)`, `decodeSlice(units: in [u16]) -> Result!(String, Error)` | UTF-16 surrogate encoding/decoding for Win32 and JSON interop. |
| `std.parse` | `enum Error`; `toI64`, `toU64`, `toI32`, `toU32`, `toF64`, `toF32`, `toBool`, `unquoteInto(s: in str, dst: inout [u8]) -> Result!(usize, Error)`, `unquote(s: in str) -> Result!(String, Error)` | Zero-allocation primitive parsing from `in str`. |
| `std.alloc` | `struct AllocError!(V)`; `struct Arena` (`new`, `withCap`, `reset`, `allocator`); `struct FixedBufferAllocator` (`owned`, `reset`, `used`), `withFixedBuffer`; `struct AlignedAllocator` (`new`), `struct FreeListAllocator` (`new`), `struct FallbackAllocator` (`new`), `struct TrackingAllocator` (`new`, `global`, `stats`), `struct TrackingStats`; `allocator(self: in T) -> Allocator` | Arena, fixed-buffer, aligned, free-list, fallback, and leak-tracking allocators ([Allocators Guide](allocators.md)). |
| `std.hash` | `interface Hasher`, `interface Hash`, `interface Hasher64` (`write`, `finish`, `reset`); `Fnv1a64` (`new`), `XxHash64` (`new`), `SipHash13` (`new`), `Crc32` (`ieee`, `castagnoli`), `Crc64` (`new`), `Adler32` (`new`); `murmurHash3`, `murmurHash3_128` | Hashing interfaces, non-cryptographic hashers, and checksums. |
| `std.functional` | `identity!(T)`, `negate`, `both`, `either`, `reverseCmp`, `byKey`, `thenBy`, `pipe`, `compose`; hosted `struct Memoizer!(K, V)` (`new`, `getOrCompute`, `len`, `clear`) | Predicate/comparator combinators and explicit local memoization. |

---

## 4. Collections, Iteration, Algorithms & Randomness

### 4.1 `std.collections`

All heap collections provide type-qualified constructors (`Type.new` / `Type.newIn(a: own Allocator)`), `allocator() -> Allocator`, and fallible `try*` insertion methods. Mutable element access uses `with` projections; `get` / `peek` return `Option!(T)` for `Copy` / `Clone` types; `pop` / `remove` transfer ownership back to the caller.

| Type | Key Operations | Description |
|---|---|---|
| `Map!(K: Hash + Eq, V)` | `new`, `newIn`, `insert`, `tryInsert`, `remove`, `contains`, `get`, `with`, `withRef`, `len`, `isEmpty`, `clear`, `each` | $O(1)$ open-addressing hash map. |
| `Set!(T: Hash + Eq)` | `new`, `newIn`, `insert`, `tryInsert`, `contains`, `remove`, `len`, `isEmpty`, `clear`, `unionWith`, `intersectWith`, `diffWith`, `isSubsetOf` | Hash set. |
| `IndexedMap!(K: Hash + Eq, V)` | `new`, `newIn`, `insert`, `tryInsert`, `remove`, `shiftRemove`, `swapRemove`, `shiftRemoveIndex`, `swapRemoveIndex`, `pop`, `contains`, `indexOf`, `get`, `getIndex`, `keyAt`, `valAt`, `first`, `last`, `with`, `withRef`, `withIndex`, `withIndexRef`, `len`, `isEmpty`, `clear`, `each` | Insertion-ordered hash map with $O(1)$ hash lookup and positional indexing. |
| `IndexedSet!(T: Hash + Eq)` | `new`, `newIn`, `insert`, `tryInsert`, `contains`, `indexOf`, `getIndex`, `withIndexRef`, `first`, `last`, `remove`, `shiftRemove`, `swapRemove`, `shiftRemoveIndex`, `swapRemoveIndex`, `pop`, `len`, `isEmpty`, `clear`, `each` (`Iterable!(T)`), `unionWith`, `intersectWith`, `diffWith`, `isSubsetOf` | Insertion-ordered hash set with $O(1)$ lookup and positional indexing. |
| `Deque!(T)` | `new`, `newIn`, `pushFront`, `pushBack`, `tryPushFront`, `tryPushBack`, `popFront`, `popBack`, `front`, `back`, `with`, `rotateLeft`, `rotateRight`, `len`, `clear` | Ring-buffer double-ended queue. |
| `BinaryHeap!(T: Ord)` | `new`, `newIn`, `push`, `tryPush`, `pop`, `peek`, `len`, `isEmpty`, `clear` | Binary max-heap priority queue. |
| `BitSet` | `new`, `newIn`, `set`, `clearBit`, `toggle`, `test`, `countOnes`, `firstSet`, `unionWith`, `intersectWith`, `len` | Growable dense bit set. |
| `BTreeMap!(K: Ord, V)` | `new`, `newIn`, `insert`, `tryInsert`, `remove`, `get`, `with`, `contains`, `minKey`, `maxKey`, `lowerBound`, `len`, `clear` | Ordered B-tree map. |
| `BTreeSet!(T: Ord)` | `new`, `newIn`, `insert`, `remove`, `contains`, `minKey`, `maxKey`, `len`, `clear` | Ordered B-tree set. |
| `LruCache!(K: Hash + Eq, V)` | `new(cap: usize)`, `newIn`, `insert`, `tryInsert`, `get`, `with`, `contains`, `len` | Bounded least-recently-used cache. |
| `Pool!(T)` & `Handle!(T)` | `new`, `newIn`, `insert(val: own T) -> Handle!(T)`, `remove(h: Handle!(T)) -> Option!(T)`, `get`, `with`, `contains`, `len` | Generational arena pool with `Copy` handles. |

### 4.2 `std.iter` & `std.algorithm.*`

`Iterable!(T)` powers `for x in items` ([spec.md §6.5](spec.md)). Owned pull-based iterators implement `interface PullIter!(T) { func next(self: inout Self) -> Option!(T); }` for composable lazy pipelines without stored references.

| Module | Key Types & Functions | Description |
|---|---|---|
| `std.iter` | `interface PullIter!(T)`, `ExactSizeIter!(T)`, `DoubleEndedIter!(T)`; generators `range`, `rangeStep`, `repeat`, `repeatN`, `once`, `empty`; lazy adapters `take`, `takeWhile`, `skip`, `skipWhile`, `stepBy`, `reverse`, `chain`, `zip`, `enumerate`, `interleave`, `cycle`; owned sources `intoIter(list: own List!(T))`, `strBytes`, `strChars`; consumers `collectList`, `collectString`, `count` | Pull-based iterator combinators and consumers. |
| `std.algorithm.iter` | Lazy `map`, `filter`, `filterMap`, `flatMap`, `intersperse`, `dedup`, `scan`; eager `fold`, `reduce`, `sumI64`, `productI64`, `forEach` | Functional transformations over iterators. |
| `std.algorithm.search` | `anyOf`, `all`, `none`, `count`, `countIf`, `find`, `findIf`, `findLast`, `findSlice`, `contains`, `startsWith`, `endsWith`, `commonPrefixLen`, `minElement`, `maxElement`, `minMaxIndex`, `lowerBound`, `upperBound`, `equalRange`, `binarySearch` | Non-allocating linear and binary search over `in [T]`. |
| `std.algorithm.sort` | `ascending`, `descending`, `by`, `byKey`, `stable`, `partial`, `selectNth`, `isSorted`, `isSortedBy`, `partition`, `partition3`, `nextPermutation`, `prevPermutation` | In-place sorting (pdqsort), selection, and partitioning over `inout [T]`. |
| `std.algorithm.mutate` | `reverse`, `rotate`, `fill`, `copy`, `swapRanges`, `retain`, `removeSwap`, `dedup` | In-place slice and `List!(T)` mutations. |
| `std.algorithm.sets` | `union`, `intersection`, `difference`, `symmetricDifference`, `mergeSorted` | Lazy $O(N)$ sorted set algebra. |
| `std.algorithm.cmp` | `min`, `max`, `clamp`, `equal`, `compare`, `mismatch`, `editDistance(a: in str, b: in str) -> usize` | Comparison helpers and Levenshtein edit distance. |
| `std.math.big` | `struct BigInt` (`zero`, `fromI64`, `fromU64`, `fromStr`, `toStr`, `clone`, `isZero`, `isNeg`, `neg`, `abs`, `bitWidth`, `cmp`, `add`, `sub`, `mul`, `shiftLeft`, `shiftRight`, `divRem`, `modPow`, `gcd`) | Arbitrary-precision signed integers. |
| `std.rand` | `struct Rng` (`fromSeed(seed: u64)`, `fromEntropy() -> Result!(Rng, String)`, `nextU64`, `nextU32`, `nextF64`, `nextBool`, `rangeUsize`, `rangeI64`, `fillBytes(dst: inout [u8])`, `normalF64`, `shuffle!(T)(xs: inout [T])`) | Explicit local Xoshiro256** PRNG (no global state). |

---

## 5. Text, Bytes, Regex & Formatting

| Module | Key Types & Functions | Description |
|---|---|---|
| `std.strings` | `contains`, `containsByte`, `count`, `find`, `findLast`, `findByte`, `findLastByte`, `startsWith`, `endsWith`, `equalIgnoreAsciiCase`; zero-alloc projections `splitOnce(s: in str, sep: in str, f: inout func(in str, in str)) -> bool`, `splitLastOnce`, `trimBounds(s: in str) -> (usize, usize)`, `trimStartBounds`, `trimEndBounds`, `stripPrefixBounds`, `stripSuffixBounds`; allocating `trim`, `split`, `splitN`, `splitLines`, `splitWhitespace`, `join`, `replace`, `replaceAll`, `repeat`, `padStart`, `padEnd`, `toAsciiLower`, `toAsciiUpper`, `toLower`, `toUpper`; `struct StringBuilder` (`new`, `writeStr`, `writeChar`, `toString`, `clear`) | String inspection, splitting, transformation, and building. |
| `std.bytes` | `equal`, `compare`, `findByte`, `find`, `findLast`, `contains`, `count`, `startsWith`, `endsWith`, `splitOnce`, `trimSpaceBounds`, `repeat`, `replaceAll`; `struct ByteBuffer` (`new`, `withCap`, `fromSlice`, `writeBytes`, `writeByte`, `writeStr`, `readBytes`, `readByte`, `len`, `remaining`, `reset`, `truncate`, `intoList`) | Byte-slice utilities and growable byte buffer. |
| `std.unicode` | `isLetter`, `isDigit`, `isAlphaNum`, `isSpace`, `isUpper`, `isLower`, `isPunct`, `isControl`, `isPrintable`, `toLower`, `toUpper`, `graphemeBreaks(s: in str) -> List!(usize)` | Unicode scalar classification, case mapping, and grapheme boundaries. |
| `std.regex` | `enum Error`; `struct Match { pub start: usize, pub end: usize }`; `struct Captures` (`group(self: in Captures, i: usize) -> Option!(Match)`); `struct Regex` (`compile(pat: in str) -> Result!(Regex, Error)`, `isMatch`, `find`, `captures`, `findAll`, `replace`, `replaceAll`, `split`) | Linear-time Thompson NFA / PikeVM regex engine (ReDoS-safe). |
| `std.fmt` | `enum Error { BufferTooSmall, WriteFailed }`; `interface Writer`, `interface Format`; freestanding `i64Into`, `u64Into`, `f64Into`, `quoteInto`, `boolStr`; hosted `i64Str`, `u64Str`, `f64Str`, `quote`; `writeStr`, `writeI64`, `writeU64`, `writeF64`, `writeLine`; compile-time-checked built-ins `fprintf`, `sprintf`, `bprintf` (§5.1) | Text formatting into `fmt.Writer`, buffers, or `String`. |
| `std.fmt.table` | `struct TableWriter` (`new`, `addRow`, `addRow2`, `addRow3`, `render() -> String`) | Column-aligned CLI table renderer. |
| `std.html` | `escape(s: in str) -> String`, `unescape(s: in str) -> String` | HTML entity escaping and unescaping. |

### 5.1 Compile-time-checked formatting (`std.fmt` & `std.io`)

`fprintf`, `sprintf`, `bprintf`, `io.printf`, and `io.eprintf` are compiler-checked built-ins exposed through `std.fmt` and `std.io`:

```lumen
fmt.fprintf!(W: fmt.Writer)(w: inout W, format: str, args...) -> Result!(void, fmt.Error)
fmt.sprintf(format: str, args...) -> String
fmt.bprintf(buf: inout [u8], format: str, args...) -> Result!(usize, fmt.Error)
io.printf(format: str, args...)
io.eprintf(format: str, args...)
```

- `format` must be a string literal. The compiler validates the format specifiers, argument count, and argument types at compile time (checking `Format` conformance for user types) and lowers the call into direct `fmt.Writer` calls with no runtime format-string parsing.

---

## 6. I/O, Filesystem, OS, Time & CLI

### 6.1 `std.io` & `std.io.buf`

```lumen
enum Error { UnexpectedEof, BrokenPipe, Interrupted, InvalidInput, Other(String) }
enum SeekFrom { Start(u64), Current(i64), End(i64) }

interface Reader { func read(self: inout Self, buf: inout [u8]) -> Result!(usize, Error); }
interface Writer { func write(self: inout Self, data: in [u8]) -> Result!(usize, Error); }
interface Closer { func close(self: inout Self) -> Result!(void, Error); }
interface Seeker { func seek(self: inout Self, whence: SeekFrom) -> Result!(u64, Error); }
interface Flusher { func flush(self: inout Self) -> Result!(void, Error); }
```

- **Functions:** `print`, `println`, `eprint`, `eprintln`, `printf`, `eprintf`, `readLine`, `writeAll!(W: Writer)`, `writeStr!(W: Writer)`, `readExactInto!(R: Reader)`, `readAll!(R: Reader) -> Result!(List!(u8), Error)`, `copy!(W: Writer, R: Reader)`, `copyN!(W: Writer, R: Reader)`, `copyWithBuf!(W: Writer, R: Reader)`.
- **Types:** `Stdin`, `Stdout`, `Stderr` (`stdin()`, `stdout()`, `stderr()`), `Error` (`fromErrno`), `NullWriter` (`new`), `TakeReader!(R)` (`new`), `TeeReader!(R, W)` (`new`), `ChainReader!(R1, R2)` (`new`), `MemStream` (`new`, `fromBytes`).
- **`std.io.buf`:** `BufReader!(R)` (`new`, `withCap`, `buffered`, `read`, `readByte`, `peekByte`, `skip`, `readUntil`, `readLine`), `BufWriter!(W)` (`new`, `withCap`, `buffered`, `available`, `flush`, `write`, `writeByte`, `writeStr`), `LineScanner!(R)` (`new`, `setMaxLineBytes`, `nextLine`, `nextWord`, `nextUntil`).

### 6.2 Filesystem, OS, time, process, signals & CLI

| Module | Key Types & Functions | Description |
|---|---|---|
| `std.ffi` | `struct CString` (`new(s: in str) -> Result!(CString, Error)`, `asPtr() -> *const u8`, `len`, `toString`); `struct CStr` (`fromPtr(p: *const u8) -> CStr` *(unsafe)*, `len`, `asPtr`, `toString`) | Owned and borrowed null-terminated C strings. |
| `std.fs` | `readToString`, `writeFile`, `exists`, `readDir`, `stat`, `statNoFollow`, `rename`, `symlink`, `readLink`, `chmod`, `walkDir`, `matchGlob`, `glob`; `struct File` (`open`, `create`, `openAppend`, `read`, `write`, `seek`, `sync`, `truncate`, `stat`, `close`); `struct MappedFile` (`openReadOnly`, `openReadWrite`, `len`, `withBytes`); `struct TempFile` (`create`, `persist`); `interface Filesystem`, `OsFs` (confined root, symlink traversal rejected), `MemFs` | Files, directory traversal, memory-mapped I/O, and virtual filesystems. |
| `std.path` | `isAbsolute`, `join`, `join3`, `parent`, `fileName`, `fileStem`, `extension`, `hasExtension`, `withExtension`, `splitComponents`, `normalize`, `relativeTo` | Cross-platform path manipulation. |
| `std.os` | `args() -> List!(String)`, `getenv(key: in str) -> Option!(String)`, `setenv`, `cwd() -> Result!(String, String)`, `pid() -> i64`, `getRandom(dst: inout [u8]) -> Result!(void, String)` | Environment, process arguments, and OS queries. |
| `std.time` | `struct Duration` (`ns`, `us`, `ms`, `secs`, `mins`, `hours`, `asNs`, `asUs`, `asMs`, `asSecsF64`, `add`, `sub`, `mul`, `cmp`); `struct Instant` (`now`, `elapsed`, `durationSince`); `sleep(d: Duration)`; `struct Ticker` (`new`, `recv`, `stop`) | Monotonic time, durations, sleeping, and periodic tickers. |
| `std.time.calendar` | `struct DateTime` (`fromUnixSecs`, `nowUtc`, `parseRfc3339`, `toUnixSecs`, `weekday`, `dayOfYear`, `formatIsoDate`, `formatRfc3339`, `formatPattern`); `isLeapYear` | Civil calendar dates and RFC 3339 formatting/parsing. |
| `std.process` | `struct Command` (`new`, `arg`, `args`, `env`, `envClear`, `cwd`, `stdinPipe`, `stdoutPipe`, `stderrPipe`, `start`, `run`, `output`); `struct Child` (`pid`, `wait`, `tryWait`, `kill`); `struct ExitStatus`, `struct ProcessOutput` | Subprocess spawning and piped I/O (`start` avoids the `spawn` keyword). |
| `std.signal` | `struct Listener` (`listen(sig: i32) -> Result!(Listener, String)`, `recv`, `drop`); `raiseSelf(sig: i32)` | Buffered OS signal handling (`SIGINT`, `SIGTERM`, `SIGHUP`). |
| `std.runtime` | `cpuCount() -> usize`, `osName() -> str`, `archName() -> str` | Target platform and CPU metadata. |
| `std.errors` | `interface Error { func message(self: in Self) -> String; }`; `struct ErrorContext` (`wrap`, `wrapError`, `format`, `message`) | Composable error context wrapping. |
| `std.cli` | `struct CliParser` (`new`, `addFlag`, `addOption`, `helpText`, `parse(args: in [String]) -> Result!(ParsedArgs, String)`); `struct ParsedArgs` (`hasFlag`, `getOption`, `getOptionOr`, `positionalCount`, `positional`) | Declarative CLI flag/option parsing with typo suggestions. |
| `std.log` | `enum Level { Debug, Info, Warn, Error }`; `levelName`, `tryParseLevel`, `parseLevel`; `struct Logger` (`new`, `setLevel`, `setTimestamps`, `setUseStdout`, `log`, `logField`, `debug`, `info`, `warn`, `error`) | Structured leveled logging. |

---

## 7. Concurrency

Structured task spawning (`scope` / `spawn`), `Send`, `Atomic!(T)`, `Mutex!(T)`, and `channel!(T)` are defined in [spec.md §8](spec.md). These modules build higher-level coordination on top of them.

| Module | Key Types & Functions | Description |
|---|---|---|
| `std.sync` | `enum MemoryOrder { Relaxed, Acquire, Release, AcqRel, SeqCst }`; `struct SendError!(T)`, `enum TrySendError!(T) { Full(T), Closed(T) }`, `enum TryRecvError { Empty, Closed }`; `struct RwLock!(T: Send)` (`new`, `read(self: in Self, f: inout func(in T))`, `write(self: in Self, f: inout func(inout T))`); `struct WaitGroup` (`new`, `add`, `done`, `wait`); `struct Once` (`new`, `callOnce(f: inout func())`); `struct Barrier` (`new(n: usize)`, `wait`); `struct Semaphore` (`new(permits: usize)`, `acquire`, `tryAcquire`, `release`); `struct ReusePool!(T: Send)` (`new`, `get`, `put`, `len`) | Synchronization primitives, channel error types, and reusable object pools. |
| `std.context` | `enum CancelReason`; `struct Context` (`background`, `withCancel`, `withTimeout`, `withDeadline`, `clone`, `isCancelled`, `reason`, `remaining`); `struct CancelGuard` (`cancel`, auto-cancels on `drop`) | Explicit cancellation and deadline propagation. |
| `std.parallel` | `forRange(start: usize, end: usize, f: func(usize))`, `forRangeCtx!(C: Send)(start: usize, end: usize, ctx: in C, f: func(in C, usize))`; `map!(T: Send, U: Send)(xs: in [T], f: func(in T) -> U) -> List!(U)`; `reduce!(T: Send)(xs: in [T], init: own T, f: func(own T, in T) -> T) -> T` | Data-parallel helpers built on `scope` / `spawn` (plain `func` pointers per [spec.md §8.2](spec.md)). |

---

## 8. Networking, Web, Cryptography & Databases

| Module | Key Types & Functions | Description |
|---|---|---|
| `std.net.ip` | *(freestanding)* `enum Error`; `struct V4` (`new`), `struct V6`, `enum Addr` (`parse`, `formatInto`, `isLoopback`, `isPrivate`), `struct SocketAddr`, `struct Net` (`parse`, `contains`) | IPv4/IPv6 addresses, socket addresses, and CIDR subnets. |
| `std.net` | `resolveHost(host: in str) -> Result!(List!(ip.Addr), String)`; `struct TcpStream` (`connect`, `read`, `readAll`, `write`, `writeAll`, `setTimeoutMs`, `close`); `struct TcpListener` (`bind`, `localPort`, `setTimeoutMs`, `accept`, `close`); `struct UdpSocket` (`bind`, `localPort`, `sendTo`, `recvFrom`, `setTimeoutMs`, `close`); `httpRequest`, `httpGet` | TCP, UDP, DNS resolution, and basic HTTP requests. |
| `std.net.url` | `struct Url` (`parse`, `format`); `encodeQuery`, `decodeQuery`, `parseQuery`, `resolve` | RFC 3986 URL parsing, resolution, and query encoding. |
| `std.net.http` | `enum Error`; `struct Header`, `struct Headers` (`new`), `struct Request` (`parse`), `struct Response` (`parse`), `struct ResponseWriter` (`new`), `struct Router` (`new`, `handle`, `get`, `post`, `put`, `delete`, `serve`), `struct Client` (`new`, `doRequest`, default timeouts/limits), `struct Server` (`new`, `serveOne`, `serveWithContext`, Slowloris timeouts + `Context` shutdown); `statusText`, `decodeChunked` | Timeout-safe HTTP/1.1 client, server, and `:param` router. |
| `std.net.http.test` | `struct ResponseRecorder` (`new`, `status`, `body`, `header`, `response`); `request`, `requestWithBody`, `dispatch` | Socket-free HTTP handler testing. |
| `std.net.ws` | `enum Opcode`, `enum Error`, `struct Frame` (`text`, `binary`, `ping`, `pong`, `close`); `acceptKey`, `buildUpgradeRequest`, `buildUpgradeResponse`, `encodeFrame`, `decodeFrame` | RFC 6455 WebSocket handshake and framing. |
| `std.mime` | `struct MediaType` (`fromExtension(ext: in str) -> Option!(MediaType)`, `parse`) | MIME type detection and header parsing. |
| `std.mime.multipart` | `struct Part`; `struct Writer` (`new`, `writeField`, `writeFile`, `finish`); `parseParts` | `multipart/form-data` encoding and decoding. |
| `std.crypto.consttime` | *(freestanding)* `equal(a: in [u8], b: in [u8]) -> bool`, `selectByte(cond: u8, a: u8, b: u8) -> u8`, `zeroize(buf: inout [u8])` | Constant-time comparisons and volatile secret clearing. |
| `std.crypto.sha256` | *(freestanding)* `struct Sha256` (`new`, `write`, `finish() -> [32]u8`, `hash`, `hashHex`) | FIPS 180-4 SHA-256. |
| `std.crypto.sha512` | *(freestanding)* `struct Sha512` (`new`, `new384`, `write`, `finish() -> [64]u8`, `finish384() -> [48]u8`, `hash`, `hashHex`, `hash384`, `hash384Hex`) | FIPS 180-4 SHA-512 and SHA-384. |
| `std.crypto.sha1` | *(freestanding)* `digest(data: in [u8]) -> [20]u8` | Legacy SHA-1 for WebSocket accept keys and UUIDv5 only. |
| `std.crypto.blake3` | *(freestanding)* `struct Blake3` (`new`, `write`, `finish() -> [32]u8`, `finishXof(dst: inout [u8])`, `hash`, `hashHex`) | BLAKE3 hash and extendable-output function. |
| `std.crypto.hmac` | *(freestanding)* `struct HmacSha256`, `struct HmacSha512` (`new`, `write`, `finish`); `sha256Tag`, `sha256Hex`, `verifySha256`, `sha512Tag` | RFC 2104 HMAC-SHA256 and HMAC-SHA512. |
| `std.crypto.hkdf` | *(freestanding)* `extract`, `expand`, `deriveKey` | RFC 5869 HKDF-SHA256 key derivation. |
| `std.crypto.pbkdf2` | *(freestanding)* `deriveSha256` | RFC 2898 PBKDF2-HMAC-SHA256 password KDF. |
| `std.crypto.chacha20poly1305` | *(freestanding)* `enum Error`; `sealInto`, `openInto` | RFC 8439 ChaCha20-Poly1305 AEAD (constant-time). |
| `std.crypto.aesgcm` | *(freestanding)* `enum Error`; `sealInto`, `openInto` | AES-128-GCM and AES-256-GCM AEAD (prefer ChaCha20-Poly1305 where timing side channels apply). |
| `std.crypto.ed25519` | *(freestanding)* `publicKeyFromSeed`, `sign`, `verify` | RFC 8032 Ed25519 signing (constant-time) and strict canonical verification. |
| `std.crypto.rand` | `fillBytes(dst: inout [u8]) -> Result!(void, String)`, `nextU64() -> Result!(u64, String)` | OS cryptographic RNG. |
| `std.crypto.x509` | `enum Error`, `struct Certificate` (`parseDer`, `parsePem`, `createSelfSignedEd25519`, `matchesHost`); `matchDnsPattern`, `verifyEd25519` | X.509 v3 certificate parsing, hostname matching, and Ed25519 signing/verification. |
| `std.crypto.tls` | `enum CipherSuite`, `enum Error`, `struct Record`, `struct RecordProtector` (`fromTrafficSecret`, `sealRecord`, `openRecord`); `encodeRecord`, `decodeRecord`, `hkdfExpandLabel`, `deriveSecret` | TLS 1.3 (RFC 8446) record framing and key schedule primitives. |
| `std.uuid` | `enum Error`, `struct Uuid` (`fromBytes`, `v4`, `v5`, `v7`, `v8Sha256`, `parse`, `version`, `formatInto`, `format`) | 16-byte `Copy` RFC 9562 UUIDs. |
| `std.db` | `enum Error`, `enum Value`, `struct Row`, `struct ExecResult`; `interface Rows`, `interface Stmt`, `interface Conn`, `interface Driver!(C)`; `struct ConnPool!(C)` (`new`, `acquire`, `release`, `idleCount`) | Database driver interfaces and bounded connection pooling. |

---

## 9. Data Formats, Compression & Archives

| Module | Key Types & Functions | Description |
|---|---|---|
| `std.encoding.binary` | *(freestanding)* `enum Error`; `read{U16,U32,U64,I16,I32,I64,F32,F64}{Le,Be}`, `write{U16,U32,U64,F32,F64}{Le,Be}`, `readVarU64`, `writeVarU64`, `readVarI64`, `writeVarI64` | Endian binary encoding and LEB128/ZigZag varints. |
| `std.encoding.hex` | *(freestanding `*Into`)* `enum Error`; `encodeInto`, `decodeInto`, `encode`, `decode` | Hexadecimal encoding and decoding. |
| `std.encoding.base64` | *(freestanding `*Into`)* `enum Error`; `encodeStdInto`/`decodeStdInto`, `encodeUrlInto`/`decodeUrlInto`, `encodeRawUrlInto`/`decodeRawUrlInto`, plus allocating `encode*`/`decode*` | RFC 4648 Standard, URL-safe, and unpadded Base64. |
| `std.encoding.base32` | *(freestanding `*Into`)* `enum Error`; `encodeStdInto`/`decodeStdInto`, `encodeHexInto`/`decodeHexInto`, plus allocating `encode*`/`decode*` | RFC 4648 Standard and Extended Hex Base32. |
| `std.encoding.asn1` | *(freestanding `*Into`)* `enum Error`, `struct Tlv`; `readTlv`, `expectTlv`, `decodeOidInto`, `decodeOid`, `writeTlvInto`, `appendTlv` | DER/ASN.1 TLV reader and writer. |
| `std.encoding.csv` | `enum Error`, `struct Reader` (`new`, `setDelimiter`, `nextRecord`, `tryNextRecord`, `parseAll`), `struct Writer` (`new`, `writeRecord`, `toString`) | RFC 4180 CSV reader and writer. |
| `std.encoding.toml` | `struct Doc` (`new`, `getStr`, `getInt`, `getBool`, `getArray`); `parseDoc`, `stringify` | Line-based TOML subset parser and serializer. |
| `std.encoding.pem` | `struct Block`; `decode`, `encode` | PEM block encoding and decoding. |
| `std.json` | `struct JsonNode`, `struct JsonDoc` (`new`, `root`, `setRoot`, `addNull`, `addBool`, `addInt`, `addFloat`, `addStr`, `addArray`, `addObject`, `arrayPush`, `objectSet`, `kind`, `asBool`, `asInt`, `asFloat`, `asStr`, `arrayLen`, `arrayGet`, `objectGet`, `objectHas`, `getStrField`, `getIntField`, `getBoolField`, `parse`, `stringify`) | RFC 8259 JSON DOM, parser, and serializer. |
| `std.compress.deflate` | `enum Error`, `struct Inflated`, `struct Writer` (`new`, `write`, `finish`); `compress`, `compressStored`, `decompress`, `decompressPrefix` | RFC 1951 DEFLATE (LZ77 + Huffman). |
| `std.compress.gzip` | `enum Error`; `compress`, `decompress` | RFC 1952 GZIP with CRC-32 verification. |
| `std.compress.zlib` | `enum Error`; `compress`, `decompress` | RFC 1950 ZLIB with Adler-32 verification. |
| `std.compress.lz4` | `enum Error`; `compress`, `decompress(src: in [u8], maxOutputBytes: usize)` | Fast LZ4 block compression with output cap. |
| `std.archive.tar` | `enum Error`, `struct Entry`, `struct Writer` (`new`, `addFile`, `addDir`, `finish`), `struct Reader` (`fromBytes`, `nextEntry`, `readAll`); `isSafePath`, `isSafeLinkTarget` | USTAR/pax/GNU tar with zip-slip and symlink traversal rejection. |
| `std.archive.zip` | `enum Error`, `struct Entry`, `struct Writer` (`new`, `addFile`, `finish`), `struct Reader` (`parse`, `find`) | Classic ZIP (STORE + DEFLATE, CRC-32 checked, zip-slip safe). |

---

## 10. Testing & Benchmarking

Used alongside `lumen test`, `lumen bench`, and `*_test.lm` files ([tooling.md §3](tooling.md)).

| Module | Key Types & Signatures | Description |
|---|---|---|
| `std.testing` | `expectTrap(f: inout func()) -> bool` *(only valid under `lumen test`)*; `struct TestSuite` (`new`, `pass`, `fail`, `skip`, `summary() -> i32`) | Trap testing and manual suite reporting. |
| `std.testing.assert` | `isTrue(cond: bool, msg: in str)`, `isFalse`, `fail(msg: in str)`; unwrapping `isOk!(T, E)(res: own Result!(T, E), label: in str) -> T`, `isErr`, `isSome`, `isNone`; comparisons `eq!(T: Eq)`, `ne!(T: Eq)`, `eqI64`, `eqUsize`, `eqStr`, `approxEq`, `lt`, `le`, `gt`, `ge`, `inRange`; text & slices `contains`, `notContains`, `startsWith`, `endsWith`, `eqBytes`, `eqSlice!(T: Eq)`, `isEmpty`, `notEmpty`; `panics`, `eventually` | Fast-fail test assertions (panic on failure; isolated per test by `lumen test`). |
| `std.testing.bench` | `blackBox!(T)(val: in T)`; `measure`, `measureBytes`, `measureTracked`, `measureTrackedBytes`, `report`; `struct BenchResult` (`totalIters`, `format`, `formatLine`, `formatGo`); `struct Runner` (`new`, `adaptive`, `fromEnv`, `withBytesPerOp`, `withSampling`, `withTargetMs`, `run`, `runTracked`) | Microbenchmark harness with warmup, adaptive calibration, quantiles, throughput, optimization barrier, Go `benchfmt` output, and explicit `TrackingAllocator` allocation tracking. |
