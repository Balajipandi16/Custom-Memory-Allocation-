#include <iostream>
#include <cstring>
#include "allocator.h"

int main()
{
    std::cout << "STEP 0: start\n";
    init_allocator(8 * 1024 * 1024);
    std::cout << "STEP 1: init_allocator done\n";

    std::cout << "STEP 2: malloc a(64)\n";
    void *a = my_malloc(64);
    if (!a)
        std::cout << "ERROR: a == nullptr\n";
    std::cout << "STEP 3: memset a\n";
    std::memset(a, 0xAB, 64);

    std::cout << "STEP 4: malloc b(128)\n";
    void *b = my_malloc(128);
    std::cout << "STEP 5: print_heap_layout 1\n";
    print_heap_layout();

    std::cout << "STEP 6: free a\n";
    my_free(a);
    std::cout << "STEP 7: print_heap_layout 2\n";
    print_heap_layout();

    std::cout << "STEP 8: malloc c(32)\n";
    void *c = my_malloc(32);
    std::cout << "STEP 9: print_heap_layout 3\n";
    print_heap_layout();

    std::cout << "STEP 10: realloc c -> 200\n";
    c = my_realloc(c, 200);
    std::cout << "STEP 11: after realloc\n";

    std::cout << "STEP 12: print_heap_layout 4\n";
    print_heap_layout();

    std::cout << "STEP 13: free b\n";
    my_free(b);
    std::cout << "STEP 14: free c\n";
    my_free(c);

    std::cout << "STEP 15: final print\n";
    print_heap_layout();

    std::cout << "STEP 16: destroy\n";
    destroy_allocator();
    std::cout << "STEP 17: exit normally\n";
    return 0;
}
