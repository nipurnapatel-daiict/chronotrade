#pragma once

#include <pthread.h>
#include <sched.h>
#include <thread>

namespace chronotrade {

inline bool pin_thread_to_core(unsigned int core_id) noexcept {
    const unsigned int num_cores = std::thread::hardware_concurrency();
    if (num_cores == 0 || core_id >= num_cores) {
        return false;
    }

    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core_id, &cpuset);

    return pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset) == 0;
}

}