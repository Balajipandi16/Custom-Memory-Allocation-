#pragma once

#include <cstddef>
#include <cstdint>

// -----------------------------------------------------------------------------
// Public API for the custom memory allocator
// -----------------------------------------------------------------------------

// Initialize allocator with a heap of given size (bytes).
// If heap_size = 0, uses default 16 MB.
// Must be called before using my_malloc/my_free *if* you want a custom heap size.
void init_allocator(std::size_t heap_size = 16 * 1024 * 1024);

// -----------------------------------------------------------------------------
// Allocation API (drop-in replacements for malloc/free/calloc/realloc)
// -----------------------------------------------------------------------------

// Allocate a block of memory of given size.
//
// Returns nullptr if allocation fails.
void *my_malloc(std::size_t size);

// Free a previously allocated block.
// If ptr is nullptr, does nothing.
void my_free(void *ptr);

// Allocate and zero-initialize nmemb * size bytes.
// Returns nullptr on failure or overflow.
void *my_calloc(std::size_t nmemb, std::size_t size);

// Resize previously allocated memory.
// If ptr == nullptr: behaves like malloc(new_size).
// If new_size == 0: frees ptr and returns nullptr.
// Returns new pointer (possibly moved), or nullptr on failure.
void *my_realloc(void *ptr, std::size_t new_size);

// -----------------------------------------------------------------------------
// Debug / Introspection API
// -----------------------------------------------------------------------------

// Print a human-readable layout of all heap blocks.
// Shows FREE / USED blocks, sizes, payload sizes, and addresses.
void print_heap_layout();

// Total allocated payload bytes (summed over USED blocks).
std::size_t get_total_allocated_bytes();

// Total free payload bytes (summed over FREE blocks).
std::size_t get_total_free_bytes();

// -----------------------------------------------------------------------------
// Low-level / support API
// -----------------------------------------------------------------------------

// Destroy the allocator and release memory back to OS (if applicable).
// After this, allocator cannot be used unless init_allocator() is called again.
void destroy_allocator();

// Get raw pointer to the start of the managed heap.
// For debugging only — DO NOT dereference outside your own risk.
void *get_heap_start();

// Get total heap size in bytes.
std::size_t get_heap_size();
