#pragma once

#define RTLD_LAZY 1
#define RTLD_NOW 2
#define RTLD_GLOBAL 4
#define RTLD_LOCAL 0
#define RTLD_NODELETE 8

typedef struct {
    const char* dli_fname;
    void* dli_fbase;
    const char* dli_sname;
    void* dli_saddr;
} Dl_info;

static inline void* dlopen(const char*, int) { return 0; }
static inline int dlclose(void*) { return 0; }
static inline void* dlsym(void*, const char*) { return 0; }
static inline const char* dlerror(void) { return "no dynamic loading on Switch"; }
static inline int dladdr(const void*, Dl_info*) { return 0; }
