#pragma once

#include <pthread.h>

namespace dmr {
inline void name_current_thread(const char* name)
{
#if defined(__APPLE__)
    pthread_setname_np(name);
#elif defined(__linux__)
    pthread_setname_np(pthread_self(), name);
#else
    (void)name;
#endif
}
}
