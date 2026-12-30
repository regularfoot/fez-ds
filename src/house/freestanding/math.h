#pragma once
#define M_PI 3.14159265358979323846
#define INFINITY (__builtin_inff())
#define isfinite(x) __builtin_isfinite(x)
inline float fabsf(float f) {return __builtin_fabsf(f);}
inline float fmaxf(float a,float b) {return a>b?a:b;}
inline float fminf(float a,float b) {return a<b?a:b;}
inline float floorf(float x) {int i=int(x);return float(i-(x<i));}
inline float fmodf(float x,float period) {return x-int(x/period)*period;}
float sinf(float);
float cosf(float);
float sqrtf(float);
double fmod(double,double);
float atan2f(float,float);
float asinf(float);
float acosf(float);
inline float copysignf(float x,float y){return y<0?-fabsf(x):fabsf(x);}
