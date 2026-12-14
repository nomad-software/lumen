# Lumen Language Specification

## 1. Overview

Lumen is a small, memory-safe systems language. It has no garbage collector and no hidden runtime.

### 1.1 Goals

- Memory safety without lifetime annotations.
- Structs with methods, via UFCS.
- Generics with interface bounds, monomorphized.
- Data-race-free concurrency.
- Direct C interop.
- A spec and compiler small enough for one person to understand.

### 1.2 Non-goals

Lifetimes, a GC, exceptions, inheritance, macros, comptime, function overloading, implicit conversions and async/await.

### 1.3 Core principles

1. **Values, not aliases.** Variables own their values. Assignment and passing copy or move.
2. **References are second-class.** They can be passed to functions but never stored or returned.
3. **Methods are functions.** `x.f(y)` means `f(x, y)`.
4. **Unsafe is explicit.** Anything the compiler can't check goes in an `unsafe` block.

---

## 2. Lexical structure

### 2.1 Source

- Source files are UTF-8, with the extension `.lm`.
- Whitespace is insignificant, except that it separates tokens.
- Statements end with `;` (except block statements such as `if`, `while`, `for`, `match`, `scope`, `spawn` and `unsafe`).

### 2.2 Comments

```
// line comment
```

Line comments start with `//` and run to the end of the line. There are no block comments.

### 2.3 Identifiers

`[A-Za-z_][A-Za-z0-9_]*`. Keywords and standalone `_` can't be used as identifiers. By convention, functions and variables use `camelCase`, types and interfaces use `PascalCase`, and constants use `UPPER_CASE`.

### 2.4 Keywords (31)

| Group | Keywords |
|---|---|
| Declarations | `func` `struct` `enum` `interface` `impl` `type` `const` `let` `var` `import` `pub` |
| Control flow | `if` `else` `match` `while` `for` `in` `break` `continue` `return` |
| Ownership | `own` `inout` `unsafe` |
| Concurrency | `scope` `spawn` |
| C interop | `extern` `export` |
| Values | `true` `false` `self` `Self` |

Predeclared / prelude names, not keywords: built-in types (§3.1), `Option`, `Some`, `None`, `Result`, `Ok`, `Err`, `String`, `List`, `Alloc`, `Rc`, `Allocator`, `Atomic`, `Mutex`, `Send`, `Iterable`, `channel`, `cast`, `panic`, `dispose`.

### 2.5 Literals

| Kind | Examples |
|---|---|
| Integer | `42` `0xFF` `0b1010` `1_000_000` `42u8` |
| Float | `3.14` `1e-9` `2.0f32` |
| Boolean | `true` `false` |
| Char | `'a'` `'\n'` |
| String | `"hello"` (type `str`, valid UTF-8, not null-terminated) |
| C string | `c"hello"` (type `cstr`, null-terminated) |

Integer literals must fit in their target type; out-of-range literals are a compile-time error.

### 2.6 Attributes

`@name` or `@name(args)` before a declaration, for example `@layout(C)`, `@test`, or `@benchmark`. Attributes aren't keywords, so new ones don't change the grammar.

---

## 3. Types

### 3.1 Primitive types

| Type | Meaning |
|---|---|
| `i8` `i16` `i32` `i64` `isize` | Signed integers |
| `u8` `u16` `u32` `u64` `usize` | Unsigned integers |
| `f32` `f64` | Floats |
| `bool` | Boolean |
| `char` | Unicode scalar value |
| `str` | Static UTF-8 slice (string literals; `Copy`, always valid). Functions taking `in str` accept both `str` and borrowed `String`. |
| `cstr` | Static null-terminated C string (`c"..."`; `Copy`). |
| `void` | Unit type (zero-sized, single value `()`) |

- Integer overflow (including unary `-` on signed `MIN`) traps in debug builds and wraps in release builds. Use `+%`, `-%` and `*%` for explicit wrapping arithmetic in both debug and release builds.
- Division or remainder by zero (`/ 0`, `% 0`) and signed minimum divided by `-1` (`MIN / -1`, `MIN % -1`) trap at run time.
- Bit shifts (`<<`, `>>`) trap in debug builds if the shift amount is `< 0` or `>= bitWidth`, and mask (`rhs & (bitWidth - 1)`) in release builds. `>>` is arithmetic for signed integers and logical for unsigned integers.

### 3.2 Structs

```
struct Point { x: i32, y: i32 }

struct Circle: Shape, Printable {
    r: f64
}
```

- Fields are listed in declaration order. The layout is unspecified unless the struct has `@layout(C)`.
- Fields are private to their module unless marked `pub` (e.g. `pub struct Point { pub x: i32, pub y: i32 }`). Struct literals outside the defining module require all fields to be `pub`.
- `: Shape, ...` declares interface conformance (§5.2).
- Construct a struct with `Point { x: 1, y: 2 }`.
- A struct cannot contain itself directly by value; recursive types must use indirection (e.g. `Alloc!(Node)` or `List!(Node)`).

### 3.3 Enums

Enums are tagged unions.

```
enum Option!(T) { Some(T), None }
enum Result!(T, E) { Ok(T), Err(E) }
```

Enums are taken apart with `match` (§6.4). Like structs, enums cannot contain themselves directly by value.

### 3.4 Arrays and slices

| Type | Meaning |
|---|---|
| `[N]T` | Fixed-size array, stored inline |
| `[T]` | Slice; parameter-only (`in [T]` / `inout [T]`), follows §7.3 |
| `List!(T)` | Growable, owned, heap-allocated (library type) |
| `String` | Owned, growable UTF-8 string (library type) |

- Array lengths `[N]T` must be compile-time constant expressions (§4.1). In repeat literals `[val; N]`, `val` must be a `Copy` type.
- Indexing (`a[i]`) and sub-slicing (`a[start..end]`) are bounds-checked (trapping if out of bounds or `start > end`).
- `str` and `String` are always valid UTF-8 in safe code. Sub-slicing `str` traps if `start` or `end` does not fall on a UTF-8 character boundary; use `.bytes()` for raw `in [u8]` byte slicing.
- Sub-slices can be passed directly to slice parameters (e.g. `parse(buf[n..len])`), and parsers or buffers track positions with an index cursor alongside `in [u8]`.

### 3.5 Function types and closures

- `func(A, B) -> R` is a plain function pointer with no captured environment. Parameter types may include modes: `func(in A, inout B, own C) -> R`.
- `in func(...) -> R` and `inout func(...) -> R` are **non-escaping closure** parameter modes (§4.5, §7.3).

### 3.6 Parameter modes

These are parameter modes, not standalone types (§7.3). Call sites don't repeat the mode; the compiler passes each argument according to the parameter's declared mode (an `inout` argument must be a mutable place rooted in a `var` or an `inout` parameter—never a `let`, `in` parameter, or temporary):

| Mode | Meaning |
|---|---|
| `in T` | Read-only borrow |
| `inout T` | Mutable borrow |
| `own T` | Takes ownership (moves a move type; copies a `Copy` type) |
| `T` | By-value copy; allowed **only** when `T` is a `Copy` type (§3.8) |

Move types and generic type parameters require an explicit mode (`in`, `inout`, or `own`) so ownership transfer is never accidental in a signature.

### 3.7 Raw pointers

`*const T` and `*inout T`. Creating them is safe; dereferencing them or doing pointer arithmetic needs `unsafe` (§9). `*const void` and `*inout void` cannot be dereferenced directly—cast to a typed pointer first.

### 3.8 Copy and move types

- A type is **Copy** if it's a primitive, or a struct or enum made only of Copy fields, and it has no `drop`.
- All other types are **move** types. Passing or assigning them transfers ownership.

### 3.9 Type aliases

`type Meters = f64;` introduces another name for an existing type, not a new type.

### 3.10 Tuples

`(A, B)` groups a fixed sequence of values (e.g. `let (tx, rx) = channel!(f64)();`). A tuple is `Copy` if all of its elements are `Copy`, and elements are taken apart via pattern destructuring.

---

## 4. Declarations and functions

### 4.1 Bindings

```
let x = 5;        // immutable
var y = 5;        // mutable
let z: i64 = 5;   // annotated
const MAX: usize = 1024;   // compile-time constant
```

Local types are inferred from the initializer, and patterns in `let`/`var` bindings must be **irrefutable** (identifiers, `_`, tuples, or structs—never enum variants or literals). Function signatures must be fully annotated. `const` initializers (and `[N]T` array lengths) must be non-cyclic compile-time constant expressions built from literals, other `const`s, and pure primitive operators (no function calls or heap allocation).

### 4.2 Functions

```
func add(a: i32, b: i32) -> i32 { return a + b; }
```

- A missing return type means `void`.
- Every control-flow path in a non-`void` function or closure must end with `return` (or `panic`).
- User-defined functions have fixed arity. Compile-time-checked formatting built-ins (`fprintf`, `sprintf`, `bprintf`, `printf`, `eprintf`) are exposed through `std.fmt` and `std.io` (see [stdlib.md](stdlib.md)).

**Type-qualified functions:** A function may be scoped under a `struct`, `enum`, or `type` alias defined in the same module using `Type.name`:

```
pub func WaitGroup.new() -> WaitGroup { ... }
pub func RwLock.new!(T: Send)(val: own T) -> RwLock!(T) { ... }
```

- Type-qualified functions are static (they cannot declare a `self` parameter) and are called as `Type.f(args)` or `mod.Type.f(args)` (with optional type arguments `Type.f!(T)(args)`).
- They live in `Type`'s namespace rather than the module's flat function scope, may not duplicate another function on the same type or alias (or an enum's variant name), and cannot be `export "C"`, `@test`, or `@benchmark`.
- Importing `Type` makes its `pub` type-qualified functions accessible via `Type.f`; when `Type` is a `type` alias (§3.9), lookup checks `Type`'s own functions first and then walks through the aliased type. Non-generic type-qualified functions can also be used as plain function values (§3.5).

### 4.3 Methods and UFCS

There are no `impl` blocks. Any function whose first parameter is named `self` can be called with method syntax.

```
func area(self: in Circle) -> f64 { return 3.14159 * self.r * self.r; }

c.area()      // same as area(c)
```

**Resolution rules for `x.f(args)`:**

1. If `x`'s type has a field `f`, `x.f` is the field. **Fields win.**
2. Otherwise, look for an in-scope function `f` whose first parameter accepts `x`.
3. Inside a generic function, also look in the interface bounds of `x`'s type parameter.
4. If more than one function matches, report an ambiguity error.

**Argument passing:** `x.f(args)` passes `x` in whatever mode `self` declares (`in`, `inout`, or `own` / by value), just like any other argument (§3.6). If `self` is `inout`, `x` must be a `var`.

### 4.4 Destructors

A function named `drop` with the signature `func drop(self: inout T)` (or `func drop!(...)(self: inout T!(...))` for generic types) runs automatically when a value of type `T` goes out of scope without having been moved, or when a `var` is overwritten by assignment.

- `drop` may only be defined in the same module as `T`, and at most once per type.
- `drop` cannot be called directly in code (preventing double-free). To drop a value early, pass it to the library function `dispose!(T)(x: own T)`.
- Drop order is deterministic: locals drop in reverse declaration order at scope exit; a struct's fields drop in declaration order after its `drop(self)` runs; array elements drop in index order.

### 4.5 Closures

Anonymous functions are written `func(x: in T) -> R { ... }` and may capture variables from enclosing scopes. Capturing closures are **non-escaping** (second-class, §7.3): they can only be passed as function parameters, never stored in variables, fields or containers, and never returned.

```
var sum = 0;
list.with(i, func(item: inout i32) {
    sum += item;
});
```

| Parameter form | Allowed captures | Escapes? |
|---|---|---|
| `func(A) -> R` | None (plain function pointer) | Yes |
| `in func(A) -> R` | Read-only (`in`) | No |
| `inout func(A) -> R` | Read and write (`in` / `inout`) | No |

- **Capture rules:** reading an outer local borrows it `in`; mutating an outer `var` borrows it `inout`. Outer move-type locals can't be moved inside a closure body (a closure may run zero or multiple times).
- **Coercions:** a non-capturing `func` literal or plain function pointer can be passed to `func(...)`, `in func(...)` or `inout func(...)`. A read-only closure can be passed to `in func(...)` or `inout func(...)`.
- **Exclusivity and concurrency:** a closure's captures participate in call-site exclusivity (§7.4) for the duration of the call. Outer `in func` / `inout func` closure parameters cannot be called inside `spawn` (§8.2).

---

## 5. Interfaces and generics

### 5.1 Interfaces

```
interface Shape {
    func area(self: in Self) -> f64;
}
```

- An interface lists required function signatures and may take generic type parameters (e.g. `interface Iterable!(T)`). `Self` stands for the conforming type.
- An interface has no fields and no default bodies.

### 5.2 Conformance

**On the struct (preferred):**

```
struct Circle: Shape { r: f64 }
func area(self: in Circle) -> f64 { ... }
```

**For types defined elsewhere** (C structs, built-ins, library types):

```
impl Shape for Square;
```

In both forms, the compiler checks that every required function exists with a matching signature in the module that declares the conformance and binds those functions to the conformance. A missing function is an error at the declaration.

At most one conformance of a given interface for a given type may exist in a program, and `impl I for T;` may appear only in the module that defines either `I` or `T`. Conformance is never inferred from the shape of a type.

### 5.3 Generic declarations

```
func total!(T: Shape)(items: in List!(T)) -> f64 { ... }

struct Pair!(A, B) { a: A, b: B }
```

- Type parameters go in `!(...)`.
- Bounds are written `T: I1 + I2`.
- Inside the body, only operations allowed by the bounds may be used on `T`.

### 5.4 Instantiation

- Type arguments are usually inferred: `total(shapes)`.
- They can be written explicitly: `List.new!(Circle)()`.
- Every distinct instantiation is compiled separately (monomorphization). There's no runtime dispatch and no boxing.

### 5.5 Dynamic dispatch

There is none in the core language. Use enums, or build a function-pointer table by hand.

---

## 6. Statements, expressions and control flow

### 6.1 Blocks

`{ stmt; stmt; }` is a statement block that introduces a lexical scope. Blocks don't implicitly evaluate to a value; values owned by locals are dropped when the block exits (§7.1).

### 6.2 Operators

Operators are listed from highest to lowest precedence.

| Precedence | Operators |
|---|---|
| 1 | `.` `()` `[]` `!()` `?` |
| 2 | unary `-` `!` `~` `*` |
| 3 | `*` `/` `%` `*%` |
| 4 | `+` `-` `+%` `-%` |
| 5 | `<<` `>>` |
| 6 | `&` |
| 7 | `^` |
| 8 | `\|` |
| 9 | `==` `!=` `<` `<=` `>` `>=` |
| 10 | `&&` |
| 11 | `\|\|` |
| 12 | `..` |

Assignments (`=`, `+=`, `-=`, `*=`, `/=`, `%=`, `+%=`, `-%=`, `*%=`, `&=`, `|=`, `^=`, `<<=`, `>>=`) are statements, not expressions (so `a = b = c` and `if a = b` are syntax errors).

There is no operator overloading. Operands and call arguments are evaluated strictly left to right, except `&&` and `||`, which short-circuit (evaluating their right operand only if needed).

There are no implicit numeric conversions; use `cast!(T)(x)` to convert:

- **Safe `cast!(T)(x)`:** numeric ↔ numeric (float → integer saturates: `NaN` → `0`, out-of-range → `MIN`/`MAX`), `bool` → integer (`0`/`1`), `char` → integer, and `u8` → `char`. Converting an arbitrary `u32` to `char` uses `char.fromU32(x) -> Option!(char)`.
- **Unsafe `cast!(T)(x)` (§9.1):** pointer ↔ integer, pointer ↔ pointer (including `*const T` ↔ `*inout T`).
- Casting to `bool` or to an `enum` is not allowed.

### 6.3 `if`

```
if a > b {
    max = a;
} else {
    max = b;
}
```

The condition must be a `bool`.

### 6.4 `match`

`match` can be used as an expression (arms evaluate expressions) or as a statement (arms execute statements or blocks):

```
let n = match opt {
    Some(v) => v,
    None => 0,
};

match opt {
    Some(v) => { handle(v); }
    None => return;
}
```

- Patterns can be literals, enum variants, struct patterns, `_`, or bindings.
- Matches must be exhaustive.
- Matching an owned value moves move-type payloads into pattern bindings (marking the scrutinee moved; skipped fields in `_` or `..` are dropped immediately, and owned structs with `drop` cannot be destructured into fields). Matching an `in` or `inout` parameter binds move-type payloads as second-class `in` or `inout` borrows scoped to that arm (they cannot be moved out of or escape the arm).

### 6.5 Loops

```
while cond { ... }
for x in items { ... }     // items must conform to Iterable!(T)
for i in 0..n { ... }      // half-open range
```

Iteration uses internal iteration via the `Iterable!(T)` interface and a non-escaping closure (§4.5):

```
interface Iterable!(T) {
    func each(self: in Self, f: inout func(in T) -> bool);  // return false to stop
}
```

- `for x in items { ... }` desugars to calling `items.each(...)`: `continue` returns `true`, `break` returns `false`, and `return` exits the enclosing function after stopping the loop. The loop pattern must be irrefutable (§4.1).
- Because `items` is borrowed `in` for the duration of `each`, exclusivity (§7.4) prevents mutating or moving `items` inside the loop body.
- Half-open ranges (`0..n`) conform to `Iterable` and compile to a plain counter loop.
- `break` and `continue` apply to the innermost loop within the same function, closure, or `spawn` block (they cannot jump across closure or `spawn` boundaries).

### 6.6 Errors

Lumen has no exceptions. Failures are returned as `Result!(T, E)`.

- The `?` suffix returns early on `Err`, and is allowed only inside a function or closure returning a matching `Result!(..., E)` (never inside `spawn`).
- `panic(msg)` diverges and aborts the program without unwinding; it may appear in any expression or statement position.

---

## 7. Ownership and memory safety

### 7.1 Ownership

- Every value has exactly one owner: a variable, a field, or a container slot.
- When the owner goes out of scope, the value is dropped (§4.4).

### 7.2 Moves

- Assigning or passing a move type to an `own T` parameter transfers ownership (e.g. `func push!(T)(self: inout List!(T), item: own T)` called as `list.push(c)`).
- Overwriting a `var` with `=` drops its previous value before storing the new one (unless the previous value was already moved, e.g. `x = transform(x)`).
- Using a variable after it has been moved is a compile-time error.
- A variable that is moved on only some paths counts as moved afterwards.
- You cannot move a variable while it is currently borrowed, or move out of an `in` or `inout` parameter, an indexed element (`a[i]`), an individual struct field (`u.name`), or an outer variable inside a loop body (unless it is definitely re-initialized before the next iteration or the loop immediately exits via `break`/`return`). Move a struct as a whole, destructure a non-`drop` struct (`let User { name, age } = u;`), or use `swap`/`replace` on `inout` locations.

### 7.3 Second-class references

This is the central rule of the language:

> **A reference can appear only as a function parameter. It can't be stored in a variable, a field or a container, and it can't be returned.**

| Allowed | Not allowed |
|---|---|
| `func f(x: in T)` / `f(x)` | `let r: in T = x;` |
| `func g(x: inout T)` / `g(x)` | `struct S { r: in T }` |
| `self.field` inside a function that received `self: in S` | `func get(self: in S) -> in T` |

Because no reference outlives the call it was passed to, dangling references can't happen and no lifetime annotations are needed. Capturing closures (`in func(...)`, `inout func(...)`) follow the same rule (§4.5).

### 7.4 Exclusivity

During a call, any value passed to an `inout` parameter or moved to an `own` parameter must not be reachable through any other argument or closure capture of that call.

```
// given func swap(a: inout i32, b: inout i32)
swap(a, a);         // ERROR: inout + inout
swap(a.x, a.y);     // OK: separate fields
readAndTake(s, s);  // ERROR: in + own
```

Exclusivity is checked **entirely at compile time** (zero runtime overlap checks):

- Disjoint struct fields (`swap(a.x, a.y)`) are allowed statically.
- Passing the same array or slice twice in one call when either argument is `inout` or `own` (such as `swap(a[i], a[j])`) is a compile-time error; use library helpers like `a.swap(i, j)` or `a.splitAt(mid, func(left: inout [T], right: inout [T]) { ... })`.
- In assignments (`target = rhs`, `target[i] = rhs`, `target[i] += rhs`), index and RHS expressions are evaluated before taking the `inout` borrow of `target`. For field/index targets and compound assignments, `target` cannot be moved or mutated while evaluating `i` or `rhs` (overwriting a whole variable like `x = transform(x);` is allowed because the old value is moved before `x` is re-initialized).

### 7.5 Projections

A library type can give access to its interior through a non-escaping closure (§4.5) instead of by returning a reference:

```
func with!(T)(self: inout List!(T), i: usize, f: inout func(inout T))

var total = 0;
list.with(i, func(item: inout i32) { total += item; });
```

Because `list` is already borrowed `inout` for the call, exclusivity (§7.4) prevents the closure from also capturing `list` (for example, calling `list.push(...)` inside `with` is a compile-time error).

`List` also provides `get(i) -> Option!(T)` for Copy element types, and `take` and `replace` for move types.

### 7.6 Heap allocation and allocators

| Type | Meaning |
|---|---|
| `Alloc!(T)` | Unique owned heap value |
| `List!(T)` | Owned growable array |
| `Rc!(T)` | Shared, reference-counted read-only value (`in T`); not thread-safe. Implemented in the library with `unsafe`. |
| `Allocator` | Thread-safe reference-counted allocator handle |

- Default constructors (`Alloc.new`, `List.new`, `String.new`) use the global allocator (no reference-counting overhead).
- Explicit constructors (`Alloc.newIn`, `List.newIn`, `String.newIn`) take an `Allocator` handle (e.g. `List.newIn!(Node)(arena.allocator())`).
- Because the container holds a shared `Allocator` handle, the underlying arena or pool stays alive until every container allocated from it is dropped—preserving memory safety (§7.3) and automatic `drop` (§4.4) without extra generic parameters.
- Default heap allocations trap on out-of-memory (never returning or dereferencing `NULL`); fallible library APIs (such as `tryAlloc`) return `Option`/`Result`.
- `Rc` and `Allocator` trap on reference-count overflow (never wrapping to zero). To mutate shared state safely, use `Mutex!(T)` or `Atomic!(T)`.

### 7.7 Guarantees

Safe Lumen code has no use-after-free, double free, dangling references, out-of-bounds access, uninitialized reads or data races. Memory leaks are possible through `Rc` cycles; leaking is safe.

---

## 8. Concurrency

### 8.1 Structured tasks

```
scope {
    spawn { workA(data); }
    spawn { workB(data); }
}   // waits for every task spawned in this scope
```

- `spawn` may only appear directly inside a `scope` block (never inside a loop or closure within `scope`).
- `return` and `?` are not allowed inside a `spawn` block.
- A `scope` joins all of its spawned tasks before exiting and **before dropping any variables declared inside the `scope` block**. This is why tasks can borrow from the enclosing function: the borrowed values are guaranteed to outlive the tasks.

### 8.2 Sharing rules

A task may:

- Read outer variables through `in`, provided their type is `Send` and no other task (or the `scope` body itself) mutates (`inout`) or moves (`own`) them.
- Mutate an outer variable through `inout` only if its type is `Send` and it's the only task (and not the `scope` body) touching that variable.
- Take ownership of a `Send` move-type value by moving it into the task, provided no other task (or the `scope` body) accesses that variable at all.
- Call top-level functions, plain `func(...)` pointers (no captures), and closures defined inside the `spawn` block. Outer `in func` / `inout func` closure parameters cannot be called from `spawn` (their captures are opaque and not guaranteed `Send`).

The compiler checks these rules across all `spawn` blocks **and the `scope` body itself**, using the same rules as argument exclusivity (§7.4).

### 8.3 The `Send` interface

Only `Send` types can be borrowed (`in`/`inout`) across `spawn`, moved into a task, sent through a channel, or stored in a `Mutex!(T)`.

- Primitives (except raw pointers), `String`, `Allocator`, and `Atomic!(T)` (for non-pointer `T`) are `Send` automatically.
- `Alloc!(T)`, `List!(T)`, `Mutex!(T)`, `Sender!(T)`, `Receiver!(T)`, and `[N]T` are `Send` if and only if `T: Send`.
- Structs, enums, and tuples are `Send` if and only if all of their fields, variants, or elements are `Send`.
- `Rc!(T)` and raw pointers (`*const T`, `*inout T`) are not `Send` (preventing data races on `Rc`'s non-atomic reference count and unsynchronized raw memory).
- A type can be marked `Send` by hand only inside `unsafe`: `unsafe impl Send for T;`.

### 8.4 Channels

```
let (tx, rx) = channel!(f64)();
tx.send(1.0);
let v = rx.recv();   // blocks until a value arrives
```

- Channels are unbounded synchronized multi-producer, multi-consumer queues requiring `T: Send`, provided by the library.
- `recv` returns `None` once all senders have been dropped and the queue is empty.

### 8.5 Atomics and locks

Atomics and locks are library types:

- `Atomic!(T)` supports `bool`, integer primitives (`i8`–`i64`, `u8`–`u64`, `isize`, `usize`), and raw pointers.
- `Mutex!(T)` (requiring `T: Send`) is non-reentrant (locking an already-held mutex on the same thread deadlocks or traps) and exposes its contents only through a non-escaping closure (`inout func(inout T)`): `m.lock(func(v: inout T) { ... })`.

---

## 9. Unsafe code and C interop

### 9.1 `unsafe`

The following operations are allowed only inside an `unsafe { ... }` statement block or an `unsafe(expr)` expression:

- Dereferencing raw pointers or performing raw pointer arithmetic (e.g. `ptr.offset(n)`).
- Calling `extern` functions.
- Converting between pointer types and integers, or casting between pointer types (such as `*const T` ↔ `*inout T`).
- `unsafe impl Send`.

An `unsafe` block is a promise by the programmer that safety holds. The compiler doesn't check it.

### 9.2 Calling C

```
extern "C" {
    func strlen(s: *const u8) -> usize;
    func malloc(n: usize) -> *inout void;
    func free(p: *inout void);
}

let n = unsafe(strlen(c"hi".ptr()));
```

### 9.3 Exporting to C

```
export "C" func pointSum(p: Point) -> i32 { return p.x + p.y; }
```

Exported functions use the C calling convention and their names aren't mangled. Their signatures must be non-generic and use only C-ABI-safe types from §9.5 or `@layout(C)` structs by value (no `in`/`inout` reference modes).

### 9.4 Layout

`@layout(C)` gives a struct C field order, alignment and padding.

### 9.5 Type mapping

| Lumen | C |
|---|---|
| `i8`…`i64`, `u8`…`u64` | `int8_t`…`uint64_t` |
| `isize` `usize` | `intptr_t` `size_t` |
| `f32` `f64` | `float` `double` |
| `bool` | `_Bool` |
| `*const T` `*inout T` | `const T*` `T*` |
| `func(A) -> R` | function pointer |
| `cstr` | `const char*` |

### 9.6 Boundary rule

At an `extern` call, `in T` and `inout T` arguments become raw pointers. C may keep such a pointer after the call returns, so the second-class rule (§7.3) can't be enforced across the boundary. Wrap each C API in a small safe Lumen function that owns that responsibility.

---

## 10. Modules and visibility

- One file is one module. A directory with a `mod.lm` file is a module containing its files.
- Declarations and struct fields are private to their module unless they're marked `pub`.

```
import std.io;
import geom.{Circle, area};
```

- Imports must be explicit. There are no glob imports, which keeps UFCS lookup (§4.3) predictable.
- Circular imports are an error.

### Entry point

`func main()` or `func main() -> i32` in the root module.

---

## 11. Grammar

See [grammar.ebnf](grammar.ebnf) for the full context-free grammar in EBNF.

---

## 12. Compilation target

The compiler lowers Lumen through a typed IR to portable **C11**:

- Gives direct C interop (`extern "C"`, `export "C"`, `@layout(C)`), portability, and mature optimizations (`cc -O2`) with a small backend.
- Avoids C11 UB in generated code: wrapping signed arithmetic, unary `-` on signed `MIN`, and left shifts lower via unsigned casts; float-to-int casts saturate explicitly; division/remainder checks prevent `/ 0` and `MIN / -1`; zero-sized types (`struct Empty {}`, `[0]T`) lower to valid C11 representations and empty slices/copies never pass `NULL` to `memcpy`/`memmove` or pointer arithmetic; empty infinite loops emit a barrier (or target C23) so they cannot be optimized away; and generated C11 is compiled with `-fno-strict-aliasing`.
- Emits `#line` directives for source-level debugging.
- Separating the typed IR from C codegen leaves room to add native backends (such as QBE or LLVM) later without changing the frontend.
