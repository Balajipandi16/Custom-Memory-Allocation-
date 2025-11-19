#include <cassert>
#include <cstring>
#include <iostream>
#include "allocator.h"

int main() {
    init_allocator(2 * 1024 * 1024);
    void* p1 = my_malloc(100);
    assert(p1);
    std::memset(p1, 0x11, 100);

    void* p2 = my_malloc(200);
    assert(p2);

    my_free(p1);
    void* p3 = my_malloc(50);
    assert(p3);

    void* p4 = my_malloc(60);
    std::memset(p4, 0x33, 60);
    p4 = my_realloc(p4, 500);
    assert(p4);

    void* p5 = my_calloc(10, 10);
    assert(p5);

    my_free(p2); my_free(p3); my_free(p4); my_free(p5);

    print_heap_layout();
    destroy_allocator();
    return 0;
}
