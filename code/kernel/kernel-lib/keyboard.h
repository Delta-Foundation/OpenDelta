#ifndef KEYBOARD_DRIVER_H
#define KEYBOARD_DRIVER_H

#include "../libc/include/types.h"

#define KEYBOARD_PORT       0x60
#define KEYBOARD_DATA_PORT  0x60
#define KEYBOARD_STATUS_PORT 0x64
#define ENTER_KEY_CODE      0x1C
#define ENTER_BACKSPACE_CODE 0x0E

#define KEYBOARD_BUFFER_SIZE 256
#define INTERNAL_SPACE 0x01

#define KEY_LSHIFT 0x2A
#define KEY_RSHIFT 0x36
#define KEY_CAPSLOCK 0x3A
#define KEY_LCTRL   0x1D

#define KEY_CTRL_C  0x03
#define KEY_CTRL_D  0x04
#define KEY_ESC     0x1B

void keyboard_install(void);

void keyboard_handler(void);
char get_ascii_char(uint8_t scancode);
void keyboard_buffer_push(char c);
int keyboard_getchar(void);

int console_getchar(void);
int console_readline(char * buf, int max);

#endif
