#pragma once
#include "format.hpp"
using namespace bedroom;
static int limit(int x,int a,int b) {return x<a?a:x>b?b:x;}
#include "../pixel.h"
static void diamond(Pixel* p,int x,int y,int r,Pixel c) {
    for(int i=-r;i<=r;++i) {
        int n=r-(i<0?-i:i);
        B(x-n,y+i,2*n+1,1,c);
    }
}
