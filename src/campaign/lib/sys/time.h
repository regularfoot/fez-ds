#pragma once
#include <time.h>
struct timeval{time_t tv_sec; int tv_usec;};
inline int gettimeofday(timeval*,void*){return -1;}
