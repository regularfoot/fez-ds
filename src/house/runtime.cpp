#include <stddef.h>

extern "C" void* memcpy(void* to,const void* from,size_t n) {
    auto* out=static_cast<unsigned char*>(to);
    auto* in=static_cast<const unsigned char*>(from);
    while(n--) *out++=*in++;
    return to;
}
extern "C" void* memset(void* to,int b,size_t n) {
    auto* out=static_cast<unsigned char*>(to);
    while(n--) *out++=b;
    return to;
}

#include <math.h>
float sinf(float x){
    x=fmodf(x,6.28318530718f);
    if(x>3.141592654f)x-=6.28318530718f;
    if(x< -3.141592654f)x+=6.28318530718f;
    if(x>1.570796327f)x=3.141592654f-x;
    if(x< -1.570796327f)x=-3.141592654f-x;
    float q=x*x;
    return x*(1+q*(-1.f/6+q*(1.f/120+q*(-1.f/5040+q*(1.f/362880-q/39916800)))));
}
float cosf(float x){return sinf(x+1.570796327f);}
float tanf(float x){return sinf(x)/cosf(x);}
float sqrtf(float x){
    if(x<=0)return 0;
    union {float v;unsigned bits;} a{x};
    a.bits=(a.bits>>1)+0x1fc00000;
    for(int i=0;i<3;i++)a.v=.5f*(a.v+x/a.v);
    return a.v;
}

#include "angles.inc"
