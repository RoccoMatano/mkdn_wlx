
#include "pch.h"

////////////////////////////////////////////////////////////////////////////////

void free(void* ptr)
{
    HeapFree(GetProcessHeap(), 0, ptr);
}

////////////////////////////////////////////////////////////////////////////////

__declspec(restrict) void* malloc(size_t size)
{
    return HeapAlloc(
        GetProcessHeap(),
        HEAP_ZERO_MEMORY | HEAP_GENERATE_EXCEPTIONS,
        size
        );
}

////////////////////////////////////////////////////////////////////////////////

__declspec(restrict) void* realloc(void* ptr, size_t new_size)
{
    const DWORD flags = HEAP_ZERO_MEMORY | HEAP_GENERATE_EXCEPTIONS;
    HANDLE heap = GetProcessHeap();
    return (
        ptr ?
        HeapReAlloc(heap, flags, ptr, new_size) :
        HeapAlloc(heap, flags, new_size)
        );
}

////////////////////////////////////////////////////////////////////////////////
