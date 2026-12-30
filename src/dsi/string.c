#include "string.h"
void *memcpy(void *to,const void *from,size_t n){
    unsigned char *p=to;const unsigned char *q=from;
    while(n--)*p++=*q++;
    return to;
}
void *memset(void *to,int value,size_t n){
    unsigned char *p=to;
    while(n--)*p++=value;
    return to;
}
int memcmp(const void *a,const void *b,size_t n){
    const unsigned char *p=a,*q=b;
    while(n--){if(*p!=*q)return *p-*q;p++;q++;}
    return 0;
}
char *strchr(const char *s,int c){
    do{if(*s==(char)c)return (char*)s;}while(*s++);
    return NULL;
}
