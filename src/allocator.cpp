// src/allocator.cpp
// Robust free-list allocator with splitting and coalescing.
// - Uses mmap on POSIX or VirtualAlloc on Windows when available; falls back to malloc.
// - Stores header and footer so we can find previous block for coalescing.
// - Thread-safe via a global mutex.
// - Implements my_malloc, my_free, my_calloc, my_realloc.

#include "allocator.h"

#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <iostream>
#include <algorithm>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace
{

    std::mutex g_mutex;

    // Heap control
    char *g_heap = nullptr;
    std::size_t g_heap_size = 0;
    bool g_owns_heap = false; // true if we allocated for this allocator
    bool g_used_mmap = false; // true if mmap/VirtualAlloc used (so we know how to free)

    constexpr std::size_t DEFAULT_HEAP_SIZE = 16 * 1024 * 1024; // 16 MB
    constexpr std::size_t ALIGNMENT = alignof(std::max_align_t);

    inline std::size_t align_up(std::size_t n, std::size_t align = ALIGNMENT)
    {
        return (n + align - 1) & ~(align - 1);
    }

    // Block layout:
    // [Header][payload...][Footer]
    // Header:
    //  - size_and_flags: size of the block (including header+footer), low bit used as 'is_free'
    //  - prev_free : pointer to previous free block (only valid if block is free)
    //  - next_free : pointer to next free block (only valid if block is free)
    // Footer:
    //  - duplicate size_and_flags (so we can find previous block)

    using usize = std::size_t;

    struct FreeBlock
    {
        usize size_and_flags; // low bit = 1 if block is free
        FreeBlock *prev_free;
        FreeBlock *next_free;
        // payload follows immediately after this struct (aligned)
    };

    static_assert(alignof(FreeBlock) <= ALIGNMENT, "FreeBlock alignment ok");

    inline bool is_free(const FreeBlock *b)
    {
        return (b->size_and_flags & 1) != 0;
    }
    inline void set_free(FreeBlock *b, bool free)
    {
        if (free)
            b->size_and_flags |= 1;
        else
            b->size_and_flags &= ~static_cast<usize>(1);
    }
    inline usize block_size(const FreeBlock *b)
    {
        return b->size_and_flags & (~static_cast<usize>(1));
    }
    inline void set_block_size(FreeBlock *b, usize s)
    {
        bool f = is_free(b);
        b->size_and_flags = (s & (~static_cast<usize>(1)));
        if (f)
            b->size_and_flags |= 1;
    }

    inline void *footer_for(const FreeBlock *b)
    {
        return reinterpret_cast<void *>(reinterpret_cast<char *>(const_cast<FreeBlock *>(b)) + block_size(b) - sizeof(usize));
    }

    inline void write_footer(FreeBlock *b)
    {
        usize val = b->size_and_flags;
        void *fptr = footer_for(b);
        std::memcpy(fptr, &val, sizeof(val));
    }

    inline FreeBlock *block_after(const FreeBlock *b)
    {
        char *p = reinterpret_cast<char *>(const_cast<FreeBlock *>(b));
        usize s = block_size(b);
        if (p + s >= g_heap + g_heap_size)
            return nullptr;
        return reinterpret_cast<FreeBlock *>(p + s);
    }

    inline FreeBlock *block_before(const FreeBlock *b)
    {
        // Look at the footer immediately before this block's header
        char *p = reinterpret_cast<char *>(const_cast<FreeBlock *>(b));
        if (p == g_heap)
            return nullptr;
        // previous block's footer is at p - sizeof(usize)
        usize prev_size_val = 0;
        std::memcpy(&prev_size_val, p - sizeof(usize), sizeof(usize));
        usize prev_size = prev_size_val & (~static_cast<usize>(1));
        if (prev_size == 0)
            return nullptr;
        char *prev_header = p - prev_size;
        if (prev_header < g_heap)
            return nullptr;
        return reinterpret_cast<FreeBlock *>(prev_header);
    }

    // free list head (simple double-linked list)
    FreeBlock *free_list_head = nullptr;

    // Helper: insert free block at head
    void insert_free_block(FreeBlock *b)
    {
        b->prev_free = nullptr;
        b->next_free = free_list_head;
        if (free_list_head)
            free_list_head->prev_free = b;
        free_list_head = b;
    }

    // Helper: remove free block from list
    void remove_free_block(FreeBlock *b)
    {
        if (b->prev_free)
            b->prev_free->next_free = b->next_free;
        else
            free_list_head = b->next_free;
        if (b->next_free)
            b->next_free->prev_free = b->prev_free;
        b->prev_free = b->next_free = nullptr;
    }

    // Find first-fit free block that fits requested size
    FreeBlock *find_fit(usize needed_size)
    {
        FreeBlock *cur = free_list_head;
        while (cur)
        {
            if (is_free(cur) && block_size(cur) >= needed_size)
                return cur;
            cur = cur->next_free;
        }
        return nullptr;
    }

    // Coalesce free block with neighbors (if they are free). Returns pointer to coalesced block.
    FreeBlock *coalesce(FreeBlock *b)
    {
        // Try next block
        FreeBlock *next = block_after(b);
        if (next && is_free(next))
        {
            // remove next from free-list
            remove_free_block(next);
            usize new_size = block_size(b) + block_size(next);
            set_block_size(b, new_size);
            write_footer(b);
        }
        // Try previous
        FreeBlock *prev = block_before(b);
        if (prev && is_free(prev))
        {
            remove_free_block(prev);
            usize new_size = block_size(prev) + block_size(b);
            set_block_size(prev, new_size);
            write_footer(prev);
            b = prev;
        }
        return b;
    }

    // Initialize heap region
    void allocate_heap_region(std::size_t size)
    {
        if (g_heap)
            return;
        std::size_t pagesize = 4096;
#ifndef _WIN32
        pagesize = static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
#endif
        size = align_up(size, pagesize);

#ifdef _WIN32
        void *p = VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!p)
            throw std::bad_alloc();
        g_heap = reinterpret_cast<char *>(p);
        g_heap_size = size;
        g_owns_heap = true;
        g_used_mmap = true;
#else
        void *p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED)
        {
            // fallback to malloc
            g_heap = reinterpret_cast<char *>(std::malloc(size));
            g_used_mmap = false;
            if (!g_heap)
                throw std::bad_alloc();
        }
        else
        {
            g_heap = reinterpret_cast<char *>(p);
            g_used_mmap = true;
        }
        g_heap_size = size;
        g_owns_heap = true;
#endif

        // single free block covering whole heap
        FreeBlock *first = reinterpret_cast<FreeBlock *>(g_heap);
        set_block_size(first, g_heap_size);
        set_free(first, true);
        first->prev_free = first->next_free = nullptr;
        write_footer(first);
        free_list_head = first;
    }

} // namespace

// Public API implementations

void init_allocator(std::size_t heap_size)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_heap)
        return;
    if (heap_size == 0)
        heap_size = DEFAULT_HEAP_SIZE;
    allocate_heap_region(heap_size);
}

void destroy_allocator()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_heap)
        return;
#ifdef _WIN32
    if (g_owns_heap && g_used_mmap)
        VirtualFree(g_heap, 0, MEM_RELEASE);
    else if (g_owns_heap && !g_used_mmap)
    { /* unlikely on windows */
    }
#else
    if (g_owns_heap)
    {
        if (g_used_mmap)
        {
            munmap(g_heap, g_heap_size);
        }
        else
        {
            std::free(g_heap);
        }
    }
#endif
    g_heap = nullptr;
    g_heap_size = 0;
    free_list_head = nullptr;
    g_owns_heap = false;
    g_used_mmap = false;
}

void *get_heap_start() { return g_heap; }
std::size_t get_heap_size() { return g_heap_size; }

std::size_t get_total_allocated_bytes()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_heap)
        return 0;
    char *p = g_heap;
    char *end = g_heap + g_heap_size;
    std::size_t used = 0;
    while (p < end)
    {
        FreeBlock *b = reinterpret_cast<FreeBlock *>(p);
        usize s = block_size(b);
        if (!is_free(b))
        {
            // payload size = total - header - footer
            std::size_t payload = 0;
            if (s > sizeof(FreeBlock) + sizeof(usize))
                payload = s - sizeof(FreeBlock) - sizeof(usize);
            used += payload;
        }
        p += s;
    }
    return used;
}

std::size_t get_total_free_bytes()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_heap)
        return 0;
    char *p = g_heap;
    char *end = g_heap + g_heap_size;
    std::size_t free_bytes = 0;
    while (p < end)
    {
        FreeBlock *b = reinterpret_cast<FreeBlock *>(p);
        usize s = block_size(b);
        if (is_free(b))
        {
            if (s > sizeof(FreeBlock) + sizeof(usize))
                free_bytes += s - sizeof(FreeBlock) - sizeof(usize);
        }
        p += s;
    }
    return free_bytes;
}

void *my_malloc(std::size_t size)
{
    if (size == 0)
        return nullptr;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_heap)
        allocate_heap_region(DEFAULT_HEAP_SIZE);
    // compute needed block size including header/footer and alignment
    std::size_t payload = align_up(size, ALIGNMENT);
    usize needed = sizeof(FreeBlock) + payload + sizeof(usize); // header + payload + footer
    needed = align_up(needed, ALIGNMENT);

    FreeBlock *fit = find_fit(needed);
    if (!fit)
    {
        // out of memory within our heap; fail (could also ask OS for more memory in advanced impl)
        return nullptr;
    }
    // remove fit from free list
    remove_free_block(fit);
    // possibly split
    usize fit_size = block_size(fit);
    if (fit_size >= needed + sizeof(FreeBlock) + sizeof(usize) + ALIGNMENT)
    {
        // perform split
        char *new_block_addr = reinterpret_cast<char *>(fit) + needed;
        FreeBlock *remainder = reinterpret_cast<FreeBlock *>(new_block_addr);
        usize remainder_size = fit_size - needed;
        set_block_size(remainder, remainder_size);
        set_free(remainder, true);
        write_footer(remainder);

        set_block_size(fit, needed);
        set_free(fit, false);
        write_footer(fit);
        // insert remainder into free list
        insert_free_block(remainder);
    }
    else
    {
        // use entire block
        set_free(fit, false);
        write_footer(fit);
    }
    // payload pointer is header + sizeof(FreeBlock)
    void *payload_ptr = reinterpret_cast<char *>(fit) + sizeof(FreeBlock);
    return payload_ptr;
}

void my_free(void *ptr)
{
    if (!ptr)
        return;
    std::lock_guard<std::mutex> lock(g_mutex);
    // find header
    char *header_ptr = reinterpret_cast<char *>(ptr) - sizeof(FreeBlock);
    if (header_ptr < g_heap || header_ptr >= g_heap + g_heap_size)
    {
        // pointer not in heap managed region -> ignore silently
        return;
    }
    FreeBlock *b = reinterpret_cast<FreeBlock *>(header_ptr);
    set_free(b, true);
    write_footer(b);
    // coalesce with neighbors
    FreeBlock *cb = coalesce(b);
    insert_free_block(cb);
}

void *my_calloc(std::size_t nmemb, std::size_t size)
{
    // check overflow
    if (nmemb == 0 || size == 0)
        return nullptr;
    if (size > SIZE_MAX / nmemb)
        return nullptr;
    std::size_t total = nmemb * size;
    void *p = my_malloc(total);
    if (p)
        std::memset(p, 0, total);
    return p;
}

void *my_realloc(void *ptr, std::size_t new_size)
{
    if (!ptr)
        return my_malloc(new_size);
    if (new_size == 0)
    {
        my_free(ptr);
        return nullptr;
    }
    std::unique_lock<std::mutex> lock(g_mutex);
    char *header_ptr = reinterpret_cast<char *>(ptr) - sizeof(FreeBlock);
    if (header_ptr < g_heap || header_ptr >= g_heap + g_heap_size)
    {
        // pointer not ours; behave like malloc
        lock.unlock();
        void *p = my_malloc(new_size);
        if (!p)
            return nullptr;
        std::memcpy(p, ptr, new_size); // best-effort copy (unsafe)
        return p;
    }
    FreeBlock *b = reinterpret_cast<FreeBlock *>(header_ptr);
    usize cur_block_size = block_size(b);
    std::size_t cur_payload = 0;
    if (cur_block_size > sizeof(FreeBlock) + sizeof(usize))
        cur_payload = cur_block_size - sizeof(FreeBlock) - sizeof(usize);

    if (cur_payload >= new_size)
    {
        // already large enough; optionally split (omitted)
        return ptr;
    }
    // Try to expand into next block if free
    FreeBlock *next = block_after(b);
    if (next && is_free(next))
    {
        usize combined = block_size(b) + block_size(next);
        std::size_t needed_payload = align_up(new_size, ALIGNMENT);
        usize needed_total = sizeof(FreeBlock) + needed_payload + sizeof(usize);
        if (combined >= needed_total)
        {
            // can merge and use
            remove_free_block(next);
            set_block_size(b, combined);
            write_footer(b);
            // maybe split remainder
            if (combined >= needed_total + sizeof(FreeBlock) + sizeof(usize) + ALIGNMENT)
            {
                // split
                char *new_block_addr = reinterpret_cast<char *>(b) + needed_total;
                FreeBlock *remainder = reinterpret_cast<FreeBlock *>(new_block_addr);
                usize remainder_size = combined - needed_total;
                set_block_size(remainder, remainder_size);
                set_free(remainder, true);
                write_footer(remainder);
                set_block_size(b, needed_total);
                write_footer(b);
                insert_free_block(remainder);
            }
            return ptr;
        }
    }
    // Otherwise allocate new block, copy and free
    lock.unlock();
    void *newp = my_malloc(new_size);
    if (!newp)
        return nullptr;
    std::size_t to_copy = cur_payload;
    if (to_copy > new_size)
        to_copy = new_size;
    std::memmove(newp, ptr, to_copy);
    my_free(ptr);
    return newp;
}

void print_heap_layout()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_heap)
    {
        std::cout << "Heap not initialized\n";
        return;
    }
    char *p = g_heap;
    char *end = g_heap + g_heap_size;
    std::cout << "Heap layout: start=" << static_cast<void *>(g_heap) << " size=" << g_heap_size << "\n";
    int idx = 0;
    while (p < end)
    {
        FreeBlock *b = reinterpret_cast<FreeBlock *>(p);
        usize s = block_size(b);
        std::cout << "[" << idx << "] " << (is_free(b) ? "FREE" : "USED") << " block at " << static_cast<void *>(p)
                  << " size=" << s << " payload=" << (s > sizeof(FreeBlock) + sizeof(usize) ? s - sizeof(FreeBlock) - sizeof(usize) : 0) << "\n";
        p += s;
        ++idx;
        // safety: prevent infinite loop on corrupted block size
        if (s == 0)
            break;
    }
}
