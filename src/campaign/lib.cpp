#include <math.h>
#include <string.h>
#include <stdint.h>
extern "C" void* memcpy(void* dst,const void* from,size_t n){
    auto d=(uint8_t*)dst;auto s=(const uint8_t*)from;
    if(!((uintptr_t(d)|uintptr_t(s))&3)){
#if defined(FEZ_FULL) && defined(__arm__)
        // The large live layers are naturally aligned. Never read or
        // write beyond the caller's span, including the final short row.
        if(n>=32){
            unsigned count=n>>5;
            asm volatile("1: ldmia %[in]!,{r2-r9}\n"
                         "stmia %[out]!,{r2-r9}\n"
                         "subs %[n],%[n],#1\n bne 1b\n"
                         :[in]"+&r"(s),[out]"+&r"(d),[n]"+&r"(count)
                         ::"r2","r3","r4","r5","r6","r7","r8","r9","cc","memory");
            n&=31;
        }
#endif
        while(n>=4){*(unsigned*)d=*(const unsigned*)s;d+=4;s+=4;n-=4;}
    }
    while(n--)*d++=*s++;
    return dst;
}
extern "C" void* memset(void* dst,int c,size_t n){
    auto d=(uint8_t*)dst;
    unsigned w=uint8_t(c)*0x1010101u;
    while(n&&(uintptr_t(d)&3)){*d++=c;--n;}
    while(n>=4){*(unsigned*)d=w;d+=4;n-=4;}
    while(n--)*d++=c;
    return dst;
}
extern "C" int memcmp(const void* a,const void* b,size_t n){
    auto s=(const uint8_t*)a,t=(const uint8_t*)b;
    if(!((uintptr_t(s)|uintptr_t(t))&3)){
        while(n>=4&&*reinterpret_cast<const unsigned*>(s)==*reinterpret_cast<const unsigned*>(t)){
            n-=4;s+=4;t+=4;
        }
    }
    while(n--){if(*s!=*t)return *s-*t;++s;++t;}
    return 0;
}
extern "C" void* memmove(void* dst,const void* from,size_t n){
    if(dst<=from)return memcpy(dst,from,n);
    while(n){--n;((uint8_t*)dst)[n]=((const uint8_t*)from)[n];}return dst;
}
extern "C" void qsort(void* p,size_t count,size_t n,int(*compare)(const void*,const void*)){
    auto data=(uint8_t*)p;
    for(unsigned gap=count/2;gap;gap/=2)for(unsigned i=gap;i<count;i++){
        for(unsigned j=i;j>=gap;j-=gap){
            auto a=data+(j-gap)*n,b=data+j*n;
            if(compare(a,b)<=0)break;
            for(unsigned k=0;k<n;k++){auto v=a[k];a[k]=b[k];b[k]=v;}
        }
    }
}
extern "C" void free(void*){}
double fmod(double x,double y){return x-int(x/y)*y;}
float sinf(float x){
    x=remainderf(x,6.28318530718f);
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
#include "../house/angles.inc"
float exp2f(float x){
    if(x< -126)return 0;
    if(x>127)x=127;
    int power=int(roundf(x));float v=(x-power)*.69314718f;
    union {unsigned bits;float f;} scale{unsigned(power+127)<<23};
    return scale.f*(1+v*(1+v*(.5f+v*(1.f/6+v*(1.f/24+v*(1.f/120+v/720))))));
}
float powf(float x,float y){
    if(y==0)return 1;
    if(x<=0)return x<0&&int(y)==y?((int(y)&1)?-1:1)*powf(-x,y):0;
    union {float f;unsigned bits;} a{x};
    int power=int(a.bits>>23)-127;
    a.bits=(a.bits&0x7fffff)|0x3f800000;
    float v=(a.f-1)/(a.f+1),q=v*v;
    return exp2f(y*(power+2.88539008f*v*(1+q*(1.f/3+q*(1.f/5+q*(1.f/7+q*(1.f/9+q/11)))))));
}
