#pragma once
#include "../../house/freestanding/math.h"
float powf(float,float);
float tanf(float);
inline float roundf(float x){return x<0?-floorf(.5f-x):floorf(x+.5f);}
inline int lroundf(float x){return int(roundf(x));}
inline float ceilf(float x){return -floorf(-x);}
inline double floor(double x){return floorf(x);}
inline double sin(double x){return sinf(x);}
inline double cos(double x){return cosf(x);}
float exp2f(float);
inline float remainderf(float x,float y){return x-roundf(x/y)*y;}
inline float hypotf(float x,float y){return sqrtf(x*x+y*y);}
inline float nearbyintf(float x){return roundf(x);}
