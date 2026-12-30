#pragma once
// Host tests use the NitroFS file table from a read-only DS or DSi image.
#include "arc_bank.hpp"
#include <cassert>
#include <cstdio>
#include <cstdlib>

namespace campaign {
static FILE* cart;
static unsigned base,bytes;
static turns::Reader pages;
static bool compactBank;
static bool rawRead(unsigned pos,void* out,unsigned n){
    return pos<=bytes && n<=bytes-pos && !fseek(cart,base+pos,SEEK_SET) &&
           fread(out,1,n,cart)==n;
}
bool fetch(unsigned pos,void* out,unsigned n){
    return compactBank?pages.read(pos,out,n,rawRead):rawRead(pos,out,n);
}
void fault(int n){fprintf(stderr,"DS cartridge error %d\n",n);abort();}
// DS and DSi builds put the world in different places in NitroFS. Look
// for the catalog in the file table, never at an assumed ROM offset.
static bool openIndex(const char* path){
    cart=fopen(path,"rb");
    if(!cart||fseek(cart,0,SEEK_END))return false;
    long length=ftell(cart);
    uint32_t fat[2],range[2],magic;
    if(length<512||fseek(cart,0x48,SEEK_SET)||fread(fat,4,2,cart)!=2||
       fat[1]%8||fat[0]>length||fat[1]>length-fat[0])return false;
    for(unsigned pos=fat[0];pos<fat[0]+fat[1];pos+=8){
        if(fseek(cart,pos,SEEK_SET)||fread(range,4,2,cart)!=2)return false;
        if(range[1]>length||range[0]>=range[1]||range[1]-range[0]<sizeof(Index))continue;
        if(fseek(cart,range[0],SEEK_SET)||fread(&magic,4,1,cart)!=1)return false;
        if(magic!=Magic&&magic!=turns::Magic)continue;
        compactBank=magic==turns::Magic;
        if(bytes)return false;
        base=range[0];bytes=range[1]-base;
    }
    return bytes&&(!compactBank||pages.open(bytes,rawRead));
}
}
