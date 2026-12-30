#pragma once
#include "../../house/freestanding/stdlib.h"
inline int abs(int x){return x<0?-x:x;}
extern "C" void qsort(void*,size_t,size_t,int(*)(const void*,const void*));
