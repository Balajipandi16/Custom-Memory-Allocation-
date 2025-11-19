# Custom Memory Allocator in C++

A fully functional **free-list based custom memory allocator** implemented in modern C++. This project replaces the standard `malloc`, `free`, `calloc`, and `realloc` with a custom, OS-backed memory management system featuring coalescing, splitting, thread‑safety, and heap visualization.

This project is designed to stand out in portfolios, resumes, and systems-level programming interviews.

---

## Features

### Allocation API

* `my_malloc(size)`
* `my_free(ptr)`
* `my_calloc(nmemb, size)`
* `my_realloc(ptr, new_size)`

### Memory Block System

* Header + footer design storing metadata
* First-fit allocation strategy
* Block splitting (reduces internal fragmentation)
* Coalescing with previous and next blocks (reduces external fragmentation)

### OS-Level Heap

* Uses **mmap** on Linux/macOS
* Uses **VirtualAlloc** on Windows
* Falls back to `malloc` if OS mapping is unavailable

### Debug & Introspection

* Heap layout visualization
* Memory usage statistics:

  * `get_total_allocated_bytes()`
  * `get_total_free_bytes()`
* Pointer boundary safety checks

### Thread-Safe

A global mutex ensures safe allocations in multi-threaded environments.

---

## Project Structure

```
custom-allocator/
├── CMakeLists.txt
├── README.md
├── src/
│   ├── allocator.h
│   └── allocator.cpp
├── examples/
│   └── main.cpp
└── tests/
    └── test_basic.cpp
```

---

## Design Overview

### Memory Block Layout

```
+-------------------------+
|       Block Header      |  ← contains size, free flag, free-list pointers
+-------------------------+
|        Payload          |  ← user-accessible memory
+-------------------------+
|       Block Footer      |  ← duplicate size/flags for backward coalescing
+-------------------------+
```

### Free List Structure

A doubly-linked list of all free blocks:

```
prev_free ← block → next_free
```

### Coalescing Algorithm

Coalescing happens during `my_free(ptr)`:

1. Check adjacent block on the right → merge if free.
2. Check adjacent block on the left → merge if free.
3. Insert the final merged block back into the free list.

### Allocation Algorithm (First-Fit)

1. Traverse free list.
2. Find first block large enough for `requested_size + metadata`.
3. Split if useful.
4. Mark allocated and return pointer.

---

## Build Instructions

### Requirements

* CMake ≥ 3.12
* C++17-compatible compiler (GCC, Clang, MSVC)

### Build

```bash
mkdir build
cd build
cmake ..
cmake --build .
```

### Run Demo

```bash
./demo
```

### Run Tests

```bash
./test_basic
```

---

## Usage Example

```cpp
#include "allocator.h"
#include <iostream>

int main() {
    init_allocator(8 * 1024 * 1024); // 8 MB heap

    void* p = my_malloc(128);
    my_free(p);

    print_heap_layout();
    destroy_allocator();
}
```

---

## Debugging Aids

### Heap Layout Visualization

```cpp
print_heap_layout();
```

Example output:

```
Heap layout: start=0x7fffe5405000 size=8388608
[0] USED block at 0x7fffe5405000 size=144 payload=120
[1] FREE block at 0x7fffe5405090 size=8388464 payload=8388440
```

### Memory Stats

```cpp
get_total_allocated_bytes();
get_total_free_bytes();
```

---

## Platform Support

| OS       | Backend      |
| -------- | ------------ |
| Linux    | mmap         |
| macOS    | mmap         |
| Windows  | VirtualAlloc |
| Fallback | malloc/free  |

---

## Future Enhancements

Suggested extensions to elevate this project further:

* Buddy allocator implementation
* Segregated free lists / size classes
* Lock-free or per-thread arenas (jemalloc-style)
* Guard pages & canaries for overflow detection
* Leak detection & debugging tools
* Benchmark suite comparing custom allocator to system `malloc`

If you want any of these implemented, I can generate the full code.

---

## License

MIT License recommended.

---

## Support

Need diagrams, benchmarks, optimizations, or documentation?
Just ask and I’ll build them for you.
