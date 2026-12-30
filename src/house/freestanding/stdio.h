#pragma once
// Declarations for the host-only loaders in room.cpp. Section GC removes
// those functions. Calling one from the DS build must fail at link time.
#include <stddef.h>
struct FILE;
#define EOF (-1)
extern "C" {
int setvbuf(FILE*,char*,int,size_t);
#define _IOFBF 0
FILE *fopen(const char*,const char*);
int fclose(FILE*);
int fgetc(FILE*);
long ftell(FILE*);
size_t fread(void*,size_t,size_t,FILE*);
int snprintf(char*,size_t,const char*,...);
}
#define SEEK_SET 0
extern "C" int fseek(FILE*,long,int);
extern "C" int ferror(FILE*);
