
#pragma once

struct RoBuffer
{
    const char* data;
    int size;
};

RoBuffer md2html(PCWSTR file_name);
