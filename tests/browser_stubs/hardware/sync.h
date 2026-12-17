#pragma once
#include <stdint.h>
#include <pthread.h>
static inline uint32_t save_and_disable_interrupts(void) { return 0; }
static inline void restore_interrupts(uint32_t s) { (void)s; }
typedef pthread_mutex_t spin_lock_t;
static inline unsigned spin_lock_claim_unused(int required) { (void)required; return 0; }
static inline spin_lock_t *spin_lock_instance(unsigned n) {
    static spin_lock_t lock = PTHREAD_MUTEX_INITIALIZER; (void)n; return &lock;
}
static inline uint32_t spin_lock_blocking(spin_lock_t *lock) { pthread_mutex_lock(lock); return 0; }
static inline void spin_unlock(spin_lock_t *lock, uint32_t s) { (void)s; pthread_mutex_unlock(lock); }
