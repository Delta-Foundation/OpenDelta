#include "../libc/include/stdbase.h"
#include "../libc/include/string.h"
#include "../libc/include/types.h"
#include "../libc/include/ctype.h"
#include "../kernel-lib/screen.h"
#include "../kernel-lib/keyboard.h"
#include "../kernel-lib/ports.h"
#include "../mem/header/memory.h"
#include "../tools/fat/headers/fat.h"
#include "./header/fs_shell.h"
#include "./header/min_dltsh.h"
#include "./header/dexide.h"

static char dltsh_history[DLTSH_HISTORY_SIZE][MCL + 1];
static int dltsh_history_count = 0;

/*
* =================================
*  ЧТЕНИЕ КЛАВИШ CTRL+C и CTRL+D
* ================================
* */
static void dltsh_history_add(const char * line) {
    if (line == NULL || line[0] == '\0') {
        return;
    }

    if (dltsh_history_count > 0 &&
        strcmp(dltsh_history[dltsh_history_count - 1], line) == 0) {
        return;
    }

    if (dltsh_history_count == DLTSH_HISTORY_SIZE) {
        for (int i = 1; i < DLTSH_HISTORY_SIZE; i++) {
            for (int j = 0; j <= MCL; j++) {
                dltsh_history[i - 1][j] = dltsh_history[i][j];
            }
        }
        dltsh_history_count--;
    }

    int i = 0;
    while (line[i] != '\0' && i < MCL) {
        dltsh_history[dltsh_history_count][i] = line[i];
        i++;
    }
    dltsh_history[dltsh_history_count][i] = '\0';
    dltsh_history_count++;
}

static void dltsh_copy_line(char * dst, const char * src, int max) {
    int i = 0;
    while (src[i] != '\0' && i + 1 < max) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static void dltsh_redraw_line(
    const char * buf,
    int len,
    int cursor,
    int * shown_len,
    int * shown_cursor
) {
    while (*shown_cursor > 0) {
        console_cursor_left();
        (*shown_cursor)--;
    }

    for (int i = 0; i < len; i++) {
        console_put_char(buf[i]);
    }

    for (int i = len; i < *shown_len; i++) {
        console_put_char(' ');
    }

    int total = (len > *shown_len) ? len : *shown_len;
    int back = total - cursor;
    while (back > 0) {
        console_cursor_left();
        back--;
    }

    *shown_len = len;
    *shown_cursor = cursor;
}

static int dltsh_readline(char * buf, int max) {
    int len = 0;
    int cursor = 0;
    int shown_len = 0;
    int shown_cursor = 0;
    int history_index = dltsh_history_count;
    char saved[MCL + 1];

    saved[0] = '\0';
    buf[0] = '\0';

    for (;;) {
        int c = console_getchar();

        /* Ctrl+C — отменяем текущую строку и возвращаемся к приглашению. */
        if (c == KEY_CTRL_C) {
            while (cursor < len) {
                console_cursor_right();
                cursor++;
            }
            prints("^C\n", WHITE);
            return -2;
        }

        /* Ctrl+D — на пустой строке это EOF; в середине строки удаляет символ. */
        if (c == KEY_CTRL_D) {
            if (len == 0) {
                console_put_char('\n');
                return -1;
            }
            if (cursor < len) {
                for (int i = cursor; i < len - 1; i++) {
                    buf[i] = buf[i + 1];
                }
                len--;
                buf[len] = '\0';
                dltsh_redraw_line(buf, len, cursor, &shown_len, &shown_cursor);
            }
            continue;
        }

        if (c == '\n' || c == '\r') {
            while (cursor < len) {
                console_cursor_right();
                cursor++;
            }
            console_put_char('\n');
            buf[len] = '\0';
            dltsh_history_add(buf);
            return len;
        }

        if (c == '\b' || c == 127) {
            if (cursor > 0) {
                for (int i = cursor - 1; i < len - 1; i++) {
                    buf[i] = buf[i + 1];
                }
                len--;
                cursor--;
                buf[len] = '\0';
                dltsh_redraw_line(buf, len, cursor, &shown_len, &shown_cursor);
            }
            continue;
        }

        if (c == KEY_ESC) {
            int c1 = keyboard_getchar();
            if (c1 != '[') {
                continue;
            }

            int c2 = keyboard_getchar();
            if (c2 < 0) {
                continue;
            }

            if (c2 == 'D') { /* стрелка влево */
                if (cursor > 0) {
                    cursor--;
                    shown_cursor--;
                    console_cursor_left();
                }
                continue;
            }

            if (c2 == 'C') { /* стрелка вправо */
                if (cursor < len) {
                    cursor++;
                    shown_cursor++;
                    console_cursor_right();
                }
                continue;
            }

            if (c2 == 'A') { /* стрелка вверх — предыдущая команда из истории */
                if (history_index > 0) {
                    if (history_index == dltsh_history_count) {
                        dltsh_copy_line(saved, buf, MCL + 1);
                    }
                    history_index--;
                    dltsh_copy_line(buf, dltsh_history[history_index], max);
                    len = 0;
                    while (buf[len] != '\0') {
                        len++;
                    }
                    cursor = len;
                    dltsh_redraw_line(buf, len, cursor, &shown_len, &shown_cursor);
                }
                continue;
            }

            if (c2 == 'B') { /* стрелка вниз — следующая команда из истории */
                if (history_index < dltsh_history_count) {
                    history_index++;
                    if (history_index == dltsh_history_count) {
                        dltsh_copy_line(buf, saved, max);
                    }
                    else {
                        dltsh_copy_line(buf, dltsh_history[history_index], max);
                    }
                    len = 0;
                    while (buf[len] != '\0') {
                        len++;
                    }
                    cursor = len;
                    dltsh_redraw_line(buf, len, cursor, &shown_len, &shown_cursor);
                }
                continue;
            }

            if (c2 == 'H') { /* Home */
                while (cursor > 0) {
                    cursor--;
                    shown_cursor--;
                    console_cursor_left();
                }
                continue;
            }

            if (c2 == 'F') { /* End */
                while (cursor < len) {
                    cursor++;
                    shown_cursor++;
                    console_cursor_right();
                }
                continue;
            }

            if (c2 == '3') { /* Delete = ESC [ 3 ~ */
                int c3 = keyboard_getchar();
                if (c3 == '~' && cursor < len) {
                    for (int i = cursor; i < len - 1; i++) {
                        buf[i] = buf[i + 1];
                    }
                    len--;
                    buf[len] = '\0';
                    dltsh_redraw_line(buf, len, cursor, &shown_len, &shown_cursor);
                }
                continue;
            }

            continue;
        }

        if (c >= 32 && c <= 126) {
            if (len + 1 < max) {
                for (int i = len; i > cursor; i--) {
                    buf[i] = buf[i - 1];
                }
                buf[cursor] = (char)c;
                len++;
                cursor++;
                buf[len] = '\0';
                dltsh_redraw_line(buf, len, cursor, &shown_len, &shown_cursor);
            }
            continue;
        }
    }
}

/*
* =============================
*  СООБЩЕНИЕ ПРИ СТАРТЕ DLTSH
* =============================
* */
static void welcome_msg(void) {
    prints("._________________________________________.\n", LCYAN);
    prints("|                                         |\n", LCYAN);
    prints("|  Welcome To the DLTSH(minimal version)  |\n", LCYAN);
    prints("|_________________________________________|\n", LCYAN);
}

/*
* ===============
*  КОМАНДЫ
* ==============
* */
static void print_fetch(void) {
    UserInfo user = {
        .user_name = "Root",
        .host_name = "Host",
        .os_title  = "OpenDelta v0.2-a (Via)",
        .cpu       = "cpu",
        .gpu       = "ventilator 3000"
    };

    prints("        ____               User:        %s\n", LCYAN, user.user_name);
    prints("       /   /               ---------------------------\n", LCYAN);
    prints("      /   / /\\             os:          %s\n", LCYAN, user.os_title);
    prints("     /   / /  \\            kernel:      dltkernel v0.1.0-a\n", LCYAN);
    prints("    /   /  \\   \\           shell:       dltsh (minimal version)\n", LCYAN);
    prints("   /   /    \\   \\          packages:    dasbpm (NEMA PAKETNIKA)\n", LCYAN);
    prints("  /   /  /\\  \\   \\         terminal:    TTY\n", LCYAN);
    prints(" /   /  /  \\  \\   \\        host:        %s\n", LCYAN, user.host_name);
    prints("/   /  /    \\  \\   \\       cpu:         %s\n", LCYAN, user.cpu);
    prints("\\__/  /______\\  \\__/       gpu:         %s\n", LCYAN, user.gpu);
    prints("                           init system: cinit\n", LCYAN);
}

static void command_echo(int argc, char ** argv) {
    for (int i = 1; i < argc; i++) {
        if (i > 1) {
            prints(" ", WHITE);
        }
        prints(argv[i], WHITE);
    }
    prints("\n", WHITE);
}
// ДЛЯ КОМАНДЫ crtproc
static void new_process_worker(void) {
    prints("NEW PROCESS CREATED", LGREEN);

    for (;;) {
        __asm__ __volatile__ ( "hlt" );
    }
}

static void command_create_process(int argc, char ** argv) {
    for (int i = 1; i < argc; i++) {
        if (i > 1) {
            prints("[ERROR]: [The name for the process must be a single word]\n", LRED);
            continue;
        }

        int pid_for_new_proc = 3;
        const char * new_proc_file_name = "/PROC/NPROC.TXT";

        static uint8_t new_process_worker_stack[4096] __attribute__((aligned(16)));
        process_create(new_process_worker, new_process_worker_stack);

        fat_create_file(new_proc_file_name);
        fat_write_file(new_proc_file_name, "NEW PROCESS", 4096);
    }
}

static void command_upper(int argc, char ** argv) {
    for (int i = 1; i < argc; i++) {
        if (i > 1) {
            prints(" ", WHITE);
        }

        for (int j = 0; argv[i][j] != '\0'; j++) {
            char ch[2];

            ch[0] = (char)toupper((unsigned char)argv[i][j]);
            ch[1] = '\0';
            prints(ch, WHITE);
        }
    }

    prints("\n", WHITE);
}

static void command_lower(int argc, char ** argv) {
    for (int i = 1; i < argc; i++) {
        if (i > 1) {
            prints(" ", WHITE);
        }

        for (int j = 0; argv[i][j] != '\0'; j++) {
            char ch[2];

            ch[0] = (char)lower((unsigned char)argv[i][j]);
            ch[1] = '\0';
            prints(ch, WHITE);
        }
    }

    prints("\n", WHITE);
}

static void command_reverse(int argc, char ** argv) {
    for (int i = argc - 1; i >= 1; i--) {
        int len = 0;

        while (argv[i][len] != '\0') {
            len++;
        }

        for (int j = len - 1; j >= 0; j--) {
            char ch[2] = {
                argv[i][j],
                '\0'
            };

            prints(ch, WHITE);
        }

        if (i > 1) {
            prints(" ", WHITE);
        }
    }

    prints("\n", WHITE);
}

static void command_len(int argc, char ** argv) {
    if (argc < 2 || argv == NULL || argv[1] == NULL) {
        prints("Usage: len <string>\n", WHITE);
        return;
    }

    usize len = strlen(argv[1]);
    char out[sizeof(usize) * 3 + 2];

    out[sizeof(out) - 1] = '\0';
    usize pos = sizeof(out) - 1;

    do {
        out[--pos] = (char)('0' + len % 10);
        len /= 10;
    } while (len != 0);

    prints("length of string: \n", WHITE);
    prints(out + pos, WHITE);

    prints("\n", WHITE);
}

static void command_colors(void) {
    prints("Base colors: \n", WHITE);
    prints("    |######| \n", DGRAY);
    prints("    |######| \n", RED);
    prints("    |######| \n", GREEN);
    prints("    |######| \n", YELLOW);
    prints("    |######| \n", BLUE);
    prints("    |######| \n", MAGENTA);
    prints("    |######| \n", CYAN);
    prints("    |######| \n", WHITE);

    prints("\n Additional colors: \n", WHITE);
    prints("    |######| \n", LGRAY);
    prints("    |######| \n", LRED);
    prints("    |######| \n", LGREEN);
    prints("    |######| \n", YELLOW);
    prints("    |######| \n", LBLUE);
    prints("    |######| \n", LMAGENTA);
    prints("    |######| \n", LCYAN);
}

/*
* ДЛЯ КАЛЬКУЛЯТОРА
* */
static int read_double(const char ** pp, double * out) {
    const char * p = *pp;
    double value = 0.0;
    int negative = 0;
    int digits = 0;

    while (*p == ' ' || *p == '\t') {
        p++;
    }

    if (*p == '+' || *p == '-') {
        negative = (*p == '-');
        p++;
    }

    while (*p >= '0' && *p <= '9') {
        value = value * 10.0 + (double)(*p - '0');
        digits++;
        p++;
    }

    if (*p == '.') {
        double place = 0.1;

        p++;
        while (*p >= '0' && *p <= '9') {
            value += (double)(*p - '0') * place;
            place /= 10.0;
            digits++;
            p++;
        }
    }

    if (digits == 0) {
        return 0;
    }

    *out = negative ? -value : value;
    *pp = p;
    return 1;
}

static void print_double(double value) {
    long long scaled;

    if (value < 0.0) {
        prints("-", GREEN);
        value = -value;
    }

    scaled = (long long)(value * 100.0 + 0.5);
    printf("%lld.%02lld", scaled / 100, scaled % 100);
}

static void command_calc(void) {
    prints("[CALCULATOR]\n", BLUE);
    prints("usage: <number> <operation> <number>, e.g. 2 + 2\n", LGRAY);

    char line[MCL + 1];

    for (;;) {
        prints("matematix > ", WHITE);

        int len = console_readline(line, sizeof(line));
        if (len <= 0) {
            prints("[ERROR]: [Empty input]\n", RED);
            return;
        }

        const char * p = line;
        double first_num;
        double second_num;
        char operation;

        if (!read_double(&p, &first_num)) {
            prints("[ERROR]: [Wrong first number]\n", RED);
            return;
        }

        while (*p == ' ' || *p == '\t') {
            p++;
        }

        operation = *p;
        if (operation == '\0') {
            prints("[ERROR]: [Wrong symbol of operation]\n", RED);
            return;
        }
        p++;

        if (!read_double(&p, &second_num)) {
            prints("[ERROR]: [Wrong second number]\n", RED);
            return;
        }

        while (*p == ' ' || *p == '\t') {
            p++;
        }

        if (*p != '\0') {
            prints("[ERROR]: [Wrong input]\n", RED);
            return;
        }

        double result = 0.0;

        switch (operation) {
            case '+':
                result = first_num + second_num;
            break;

            case '-':
                result = first_num - second_num;
            break;

            case '*':
                result = first_num * second_num;
            break;

            case '/':
                if (second_num == 0.0) {
                    prints("[ERROR]: [Division by zero!]\n", RED);
                    return;
                }

                result = first_num / second_num;
            break;

            case KEY_CTRL_C:
                break;
            break;

            default:
                prints("[ERROR]: [Wrong symbol of operation]\n", RED);
                return;
            break;
        }

        prints("[result]: ", GREEN);
        print_double(result);
        prints("\n", GREEN);
    }
    prints("[CALCULATOR TERMINATED]\n", BLUE);
}

/*
* =====================================
*  ФУНКЦИИ ПОМОЩНИКИ
* =====================================
* */
static void print_help(void) {
    prints("dltsh built-in commands:\n", WHITE);
    prints("  help        show this help\n", LGRAY);
    prints("  fetch       show system information\n", LGRAY);
    prints("  about       shell/kernel version\n", LGRAY);
    prints("  echo    ... print arguments\n", LGRAY);
    prints("  clear       clear the screen\n", LGRAY);
    prints("  reboot      restart the machine\n", LGRAY);
    prints("  poweroff    power the machine off\n", LGRAY);
    prints("  exit        leave the shell\n", LGRAY);
    prints("  calc        calculator\n", LGRAY);
    prints("  upper   ... converting text from lower to upper case\n", LGRAY);
    prints("  lower   ... converting text from upper to lower case\n", LGRAY);
    prints("  reverse ... works like echo, but the text is displayed upside down\n", LGRAY);
    prints("  colors      output all vga colors in tty\n", LGRAY);
    prints("  len     ... output length of string\n", LGRAY);
    prints("  dexide      minimal text editor\n", LGRAY);
    fs_shell_help();
}

static void print_about(void) {
    prints("dltsh - minimal OpenDelta shell\n", CYAN);
    prints("kernel: dltkernel v0.1.0-a\n", LGRAY);
    prints("build:  " __DATE__ " " __TIME__ "\n", LGRAY);
}

static int split_args(
    char * line,
    char ** argv,
    int max
) {
    int argc = 0;
    char * p = line;

    while (*p != '\0') {
        while (*p == ' ' || *p == '\t') {
            p++;
        }

        if (*p == '\0') {
            break;
        }

        if (argc >= max) {
            break;
        }

        argv[argc++] = p;

        while (*p != '\0' && *p != ' ' && *p != '\t') {
            p++;
        }

        if (*p != '\0') {
            *p++ = '\0';
        }
    }

    return argc;
}

/*
* ===================
*  ГЛАВНЫЙ МЕХАНИЗМ
* ===================
* */
void min_dltsh(void) {
    welcome_msg();
    prints("[INFO]: [mode - ROOT]\n", WHITE);
    prints("Type 'help' to see available commands.\n", LGRAY);

    char line[MCL + 1];
    char * argv[MAX_ARGS];

    for (;;) {
        prints("#> ", WHITE);

        /* Используем свой readline, чтобы обрабатывать Ctrl+C/Ctrl+D/стрелки. */
        int len = dltsh_readline(line, sizeof(line));
        if (len == -1) {
            prints("logout\n", CYAN);
            break;
        }
        if (len == -2) {
            continue;
        }
        if (len < 0) {
            break;
        }

        int argc = split_args(line, argv, MAX_ARGS);
        if (argc == 0) {
            continue;
        }

        if (strcmp(argv[0], "exit") == 0 || strcmp(argv[0], "EXIT") == 0) {
            prints("logout\n", CYAN);
            break;
        }
        else if (strcmp(argv[0], "help") == 0 || strcmp(argv[0], "HELP") == 0) {
            print_help();
        }
        else if (strcmp(argv[0], "fetch") == 0 || strcmp(argv[0], "FETCH") == 0) {
            print_fetch();
        }
        else if (strcmp(argv[0], "crtproc") == 0 || strcmp(argv[0], "CRTPROC") == 0 ){
            command_create_process(argc, argv);
        }
        else if (
            strcmp(argv[0], "about") == 0 ||
            strcmp(argv[0], "version") == 0 ||
            strcmp(argv[0], "ver") == 0 ||
            strcmp(argv[0], "ABOUT") == 0 ||
            strcmp(argv[0], "VERSION") == 0 ||
            strcmp(argv[0], "VER") == 0) {
            print_about();
        }
        else if (strcmp(argv[0], "calc") == 0 || strcmp(argv[0], "CALC") == 0) {
            command_calc();
        }
        else if (strcmp(argv[0], "colors") == 0 || strcmp(argv[0], "COLORS") == 0) {
            command_colors();
        }
        else if (strcmp(argv[0], "echo") == 0 || strcmp(argv[0], "ECHO") == 0) {
            command_echo(argc, argv);
        }
        else if (strcmp(argv[0], "dexide") == 0 || strcmp(argv[0], "DEXIDE") == 0) {
            dexide_run(argc, argv);
        }
        else if (strcmp(argv[0], "len") == 0 || strcmp(argv[0], "LEN") == 0) {
            command_len(argc, argv);
        }
        else if (strcmp(argv[0], "reverse") == 0 || strcmp(argv[0], "REVERSE") == 0) {
            command_reverse(argc, argv);
        }
        else if (strcmp(argv[0], "upper") == 0 || strcmp(argv[0], "UPPER") == 0) {
            command_upper(argc, argv);
        }
        else if (strcmp(argv[0], "lower") == 0 || strcmp(argv[0], "LOWER") == 0) {
            command_lower(argc, argv);
        }
        else if (strcmp(argv[0], "clear") == 0 || strcmp(argv[0], "CLEAR") == 0) {
            clear_screen();
        }
        else if (strcmp(argv[0], "reboot") == 0||
            strcmp(argv[0], "restart") == 0 ||
            strcmp(argv[0], "RESTART") == 0 ||
            strcmp(argv[0], "REBOOT") == 0) {
            prints("reboot...\n", WHITE);
            delay();
            system_reboot();
        }
        else if (strcmp(argv[0], "poweroff") == 0 ||
            strcmp(argv[0], "halt") == 0 ||
            strcmp(argv[0], "shutdown") == 0 ||
            strcmp(argv[0], "POWEROFF") == 0 ||
            strcmp(argv[0], "HALT") == 0 ||
            strcmp(argv[0], "SHUTDOWN") == 0) {
            prints("auf wiedersehen!\n", WHITE);
            delay();
            system_poweroff();
        }
        else if (fs_shell_execute(argc, argv)) {
            continue;
        }
        else {
            prints("[ERROR]: command not found: ", RED);
            prints(argv[0], RED);
            prints("\n", RED);
            continue;
        }
    }
}
