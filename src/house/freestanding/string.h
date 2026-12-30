#pragma once
#include <stddef.h>
extern "C" {
int memcmp(const void*,const void*,size_t);
void* memcpy(void*,const void*,size_t);
void* memset(void*,int,size_t);
}
