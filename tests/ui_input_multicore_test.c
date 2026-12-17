#include "../src/ui/ui_input.h"
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sched.h>

static atomic_bool done;
static void *producer(void *unused) {
    (void)unused;
    for (unsigned i = 0; i < 100000; ++i) {
        ui_input_handle_scancode(0xe01d);
        ui_input_handle_scancode(0x13);
        ui_input_handle_scancode(0x93);
        ui_input_handle_scancode(0xe09d);
    }
    atomic_store(&done, true);
    return NULL;
}

int main(void) {
    ui_input_enable_multicore();
    pthread_t t;
    assert(pthread_create(&t, NULL, producer, NULL) == 0);
    unsigned received = 0;
    for (;;) {
        ui_key_event_t e;
        if (ui_input_poll(&e)) {
            assert(e.scancode == 0x13 || e.scancode == 0xe01d);
            assert(e.type == UI_KEY_PRESS || e.type == UI_KEY_RELEASE);
            if (e.scancode == 0x13) assert(e.modifiers == UI_MOD_CTRL);
            ++received;
        } else if (atomic_load(&done)) {
            break;
        } else {
            sched_yield();
        }
    }
    pthread_join(t, NULL);
    assert(received && !ui_input_key_down(0x13) && !ui_input_modifiers());
    ui_input_set_blocked(true);
    ui_input_handle_scancode(0x13);
    ui_key_event_t e;
    assert(!ui_input_poll(&e) && !ui_input_key_down(0x13));
    ui_input_set_blocked(false);
    puts("ui_input_multicore_test: OK");
}
