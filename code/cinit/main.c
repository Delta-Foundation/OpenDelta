#include "../kernel/libc/include/stdbase.h"
#include "../kernel/kernel-lib/system.h"
#include "../kernel/kernel-lib/screen.h"
#include "../kernel/tty/header/tty.h"
#include "../kernel/tty/header/min_dltsh.h"
#include "lib/cinit_main.h"

static uint8_t main_worker_stack[4096] __attribute__((aligned(16)));
static uint8_t tty_worker_stack[4096] __attribute__((aligned(16)));
static uint8_t dltsh_worker_stack[4096] __attribute__((aligned(16)));

static void tty_worker(void) {
    terminal_init();

    for (;;) {
        __asm__ __volatile__ ( "hlt" );
    }
}

static void dltsh_worker(void) {
    min_dltsh();

    for (;;) {
        __asm__ __volatile__ ( "hlt" );
    }
}

static void main_worker(void) {
    cinit_main();

    for (;;) {
        __asm__ __volatile__ ( "hlt" );
    }
}

int cinit_main() {
    shed_init();
    int pid = process_create(main_worker, main_worker_stack);

    prints("[CINIT INFO]: Starting TTY\n", LCYAN);
    process_create(tty_worker, tty_worker_stack);
    terminal_init();

    prints("[CINIT INFO]: Start minimal dltsh\n", LCYAN);
    process_create(dltsh_worker, dltsh_worker_stack);
    min_dltsh();

    prints("\n[INFO]: shell exited, system halted\n", LCYAN);

    __asm__ volatile ("cli");

    for (;;) {
        __asm__ volatile ("hlt");
    }

    return 0;
}
