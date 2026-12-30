#include "../kernel-lib/ports.h"
#include "../kernel-lib/screen.h"
#include "../libc/include/stdbase.h"
#include "./font8x16.h"

#define FONT_WIDTH          8
#define FONT_HEIGHT         16
#define FB_MAX_COLS         256
#define FB_MAX_ROWS         128

static volatile uint16_t * const vga = (volatile uint16_t *) VGA_MEMORY_ADDR;

static int console_row = 0;
static int console_col = 0;
static int console_columns = COLUMNS_IN_LINE;
static int console_rows = LINES;
static unsigned int console_color = VGA_DEFAULT_COLOR;

static boolean use_framebuffer = FALSE;
static volatile uint32_t * framebuffer = NULL;
static uint32_t fb_height_px = 0;
static uint32_t fb_pitch_pixels = 0;
static uint32_t fb_palette[16];
static uint16_t fb_cells[FB_MAX_COLS * FB_MAX_ROWS];
static int cursor_drawn_col = -1;
static int cursor_drawn_row = -1;
static uint64_t fb_page_table[512] __attribute__((aligned(4096)));

static const uint32_t vga_palette[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA,
    0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF,
    0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF
};

static inline uint16_t vga_cell(char c, unsigned int color) {
    return (uint16_t)(uint8_t)c | (uint16_t)((color & 0xFF) << 8);
}

static uint32_t fb_component(uint8_t value, uint32_t size, uint32_t pos) {
    if (size == 0) {
        return 0;
    }

    if (size < 8) {
        value = (uint8_t)(value >> (8 - size));
    }

    return ((uint32_t)value) << pos;
}

static void fb_build_palette(const boot_video_info_t * info) {
    for (int i = 0; i < 16; i++) {
        uint32_t rgb = vga_palette[i];
        uint8_t r = (uint8_t)((rgb >> 16) & 0xFF);
        uint8_t g = (uint8_t)((rgb >> 8) & 0xFF);
        uint8_t b = (uint8_t)(rgb & 0xFF);

        fb_palette[i] = fb_component(r, info->red_size, info->red_pos)
            | fb_component(g, info->green_size, info->green_pos)
            | fb_component(b, info->blue_size, info->blue_pos);
    }
}

static boolean fb_map(uint32_t physical) {
    if (physical < 0x40000000u) {
        return TRUE;
    }

    uint32_t pdpt_index = (physical >> 30) & 0x3;
    uint64_t * pdpt = (uint64_t *)0x4000;
    uint64_t base = ((uint64_t)pdpt_index) << 30;

    pdpt[pdpt_index] = ((uint64_t)(uintptr_t)fb_page_table) | 0x03;

    for (uint32_t i = 0; i < 512; i++) {
        fb_page_table[i] = (base + ((uint64_t)i << 21)) | 0x83;
    }

    uint64_t cr3;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    __asm__ volatile ("mov %0, %%cr3" :: "r"(cr3) : "memory");

    return TRUE;
}

static void fb_draw_cell(int col, int row, uint16_t cell) {
    if (col < 0 || col >= console_columns || row < 0 || row >= console_rows) {
        return;
    }

    uint8_t ch = (uint8_t)(cell & 0xFF);
    uint8_t attr = (uint8_t)(cell >> 8);
    uint32_t fg = fb_palette[attr & 0x0F];
    uint32_t bg = fb_palette[(attr >> 4) & 0x0F];
    const uint8_t * glyph;

    if (ch < 32 || ch > 127) {
        glyph = font8x16[0];
    }
    else {
        glyph = font8x16[ch - 32];
    }

    for (int y = 0; y < FONT_HEIGHT; y++) {
        uint8_t bits = glyph[y];
        volatile uint32_t * line = framebuffer
            + ((uint32_t)row * FONT_HEIGHT + (uint32_t)y) * fb_pitch_pixels
            + (uint32_t)col * FONT_WIDTH;

        for (int x = 0; x < FONT_WIDTH; x++) {
            line[x] = (bits & (0x80 >> x)) ? fg : bg;
        }
    }
}

static void fb_draw_cursor(void) {
    if (console_col < 0 || console_col >= console_columns
        || console_row < 0 || console_row >= console_rows) {
        return;
    }

    uint16_t cell = fb_cells[console_row * console_columns + console_col];
    uint8_t attr = (uint8_t)(cell >> 8);
    uint32_t color = fb_palette[attr & 0x0F];

    for (int y = FONT_HEIGHT - 2; y < FONT_HEIGHT; y++) {
        volatile uint32_t * line = framebuffer
            + ((uint32_t)console_row * FONT_HEIGHT + (uint32_t)y) * fb_pitch_pixels
            + (uint32_t)console_col * FONT_WIDTH;

        for (int x = 0; x < FONT_WIDTH; x++) {
            line[x] = color;
        }
    }

    cursor_drawn_col = console_col;
    cursor_drawn_row = console_row;
}

static void fb_erase_cursor(void) {
    if (cursor_drawn_col < 0 || cursor_drawn_row < 0) {
        return;
    }

    if (cursor_drawn_col < console_columns && cursor_drawn_row < console_rows) {
        int offset = cursor_drawn_row * console_columns + cursor_drawn_col;
        fb_draw_cell(cursor_drawn_col, cursor_drawn_row, fb_cells[offset]);
    }

    cursor_drawn_col = -1;
    cursor_drawn_row = -1;
}

static void fb_clear(void) {
    uint32_t bg = fb_palette[(console_color >> 4) & 0x0F];
    uint32_t pixels = fb_pitch_pixels * fb_height_px;

    for (uint32_t i = 0; i < pixels; i++) {
        framebuffer[i] = bg;
    }

    for (int i = 0; i < console_rows * console_columns; i++) {
        fb_cells[i] = vga_cell(' ', console_color);
    }

    cursor_drawn_col = -1;
    cursor_drawn_row = -1;
}

static void fb_scroll(void) {
    fb_erase_cursor();

    uint32_t shift = fb_pitch_pixels * 4 * FONT_HEIGHT;
    uint32_t total = fb_pitch_pixels * 4 * fb_height_px;
    uint32_t copy_bytes = total - shift;
    volatile uint8_t * bytes = (volatile uint8_t *)framebuffer;

    if ((shift & 7) == 0 && (copy_bytes & 7) == 0) {
        volatile uint64_t * dst = (volatile uint64_t *)bytes;
        volatile uint64_t * src = (volatile uint64_t *)(bytes + shift);
        uint32_t count = copy_bytes / 8;

        for (uint32_t i = 0; i < count; i++) {
            dst[i] = src[i];
        }
    }
    else {
        for (uint32_t i = 0; i < copy_bytes; i++) {
            bytes[i] = bytes[i + shift];
        }
    }

    uint32_t bg = fb_palette[(console_color >> 4) & 0x0F];
    uint32_t clear_pixels = fb_pitch_pixels * FONT_HEIGHT;
    uint32_t total_pixels = fb_pitch_pixels * fb_height_px;

    for (uint32_t i = 0; i < clear_pixels; i++) {
        framebuffer[total_pixels - clear_pixels + i] = bg;
    }

    for (int row = 1; row < console_rows; row++) {
        for (int col = 0; col < console_columns; col++) {
            fb_cells[(row - 1) * console_columns + col] =
                fb_cells[row * console_columns + col];
        }
    }

    for (int col = 0; col < console_columns; col++) {
        fb_cells[(console_rows - 1) * console_columns + col] =
            vga_cell(' ', console_color);
    }

    console_row = console_rows - 1;
    cursor_drawn_col = -1;
    cursor_drawn_row = -1;
}

static void console_put_cell(int col, int row, uint16_t cell) {
    if (use_framebuffer) {
        fb_cells[row * console_columns + col] = cell;
        fb_draw_cell(col, row, cell);
    }
    else {
        vga[row * console_columns + col] = cell;
    }
}

int get_offset(int col, int row) {
    return 2 * (row * console_columns + col);
}

int get_offset_row(int offset) {
    return offset / (2 * console_columns);
}

int get_offset_col(int offset) {
    return (offset - (get_offset_row(offset) * 2 * console_columns)) / 2;
}

int get_cursor_offset(void) {
    if (use_framebuffer) {
        return get_offset(console_col, console_row);
    }

    port_byte_out(REG_SCREEN_CTRL, 14);
    int offset = port_byte_in(REG_SCREEN_DATA) << 8;
    port_byte_out(REG_SCREEN_CTRL, 15);
    offset += port_byte_in(REG_SCREEN_DATA);
    return offset * 2;
}

void set_cursor_offset(int offset) {
    if (use_framebuffer) {
        return;
    }

    offset /= 2;
    port_byte_out(REG_SCREEN_CTRL, 14);
    port_byte_out(REG_SCREEN_DATA, (unsigned char)(offset >> 8));
    port_byte_out(REG_SCREEN_CTRL, 15);
    port_byte_out(REG_SCREEN_DATA, (unsigned char)(offset & 0xFF));
}

static void console_update_cursor(void) {
    if (console_row < 0) {
        console_row = 0;
    }

    if (console_row >= console_rows) {
        console_row = console_rows - 1;
    }

    if (console_col < 0) {
        console_col = 0;
    }

    if (console_col >= console_columns) {
        console_col = console_columns - 1;
    }

    if (use_framebuffer) {
        fb_erase_cursor();
        fb_draw_cursor();
    }
    else {
        set_cursor_offset(get_offset(console_col, console_row));
    }
}

static void console_scroll(void) {
    if (use_framebuffer) {
        fb_scroll();
        return;
    }

    for (int row = 1; row < console_rows; row++) {
        for (int col = 0; col < console_columns; col++) {
            vga[(row - 1) * console_columns + col] =
                vga[row * console_columns + col];
        }
    }

    for (int col = 0; col < console_columns; col++) {
        vga[(console_rows - 1) * console_columns + col] =
            vga_cell(' ', console_color);
    }

    console_row = console_rows - 1;
}

void console_set_color(unsigned int color) {
    console_color = color & 0xFF;
}

unsigned int console_get_color(void) {
    return console_color;
}

void console_clear(void) {
    if (use_framebuffer) {
        fb_clear();
    }
    else {
        for (int i = 0; i < console_rows * console_columns; i++) {
            vga[i] = vga_cell(' ', console_color);
        }
    }

    console_row = 0;
    console_col = 0;
    console_update_cursor();
}

void console_init(void) {
    boot_video_info_t * info = (boot_video_info_t *)BOOT_VIDEO_INFO_ADDR;

    use_framebuffer = FALSE;
    framebuffer = NULL;

    if (info->magic == BOOT_VIDEO_MAGIC && info->mode == 1
        && info->bpp == 32 && info->width >= 640 && info->height >= 480
        && info->pitch >= info->width * 4 && info->framebuffer != 0) {
        int cols = (int)(info->width / FONT_WIDTH);
        int rows = (int)(info->height / FONT_HEIGHT);

        if (cols > 0 && rows > 0 && cols <= FB_MAX_COLS && rows <= FB_MAX_ROWS) {
            if (fb_map(info->framebuffer)) {
                framebuffer = (volatile uint32_t *)(uintptr_t)info->framebuffer;
                fb_height_px = info->height;
                fb_pitch_pixels = info->pitch / 4;
                console_columns = cols;
                console_rows = rows;
                fb_build_palette(info);
                use_framebuffer = TRUE;
            }
        }
    }

    if (!use_framebuffer) {
        console_columns = COLUMNS_IN_LINE;
        console_rows = LINES;
    }

    console_color = VGA_DEFAULT_COLOR;
    cursor_drawn_col = -1;
    cursor_drawn_row = -1;
    console_clear();
}

void console_put_char(char c) {
    switch (c) {
        case '\n':
            console_col = 0;
            console_row++;
            break;

        case '\r':
            console_col = 0;
            break;

        case '\b':
            if (console_col > 0) {
                console_col--;
            }
            else if (console_row > 0) {
                console_row--;
                console_col = console_columns - 1;
            }
            console_put_cell(console_col, console_row, vga_cell(' ', console_color));
            break;

        case '\t': {
            int spaces = 4 - (console_col % 4);
            for (int i = 0; i < spaces; i++) {
                console_put_char(' ');
            }
            return;
        }

        default:
            if ((unsigned char)c < 32) {
                return;
            }

            console_put_cell(console_col, console_row, vga_cell(c, console_color));
            console_col++;
            if (console_col >= console_columns) {
                console_col = 0;
                console_row++;
            }
            break;
    }

    if (console_row >= console_rows) {
        console_scroll();
    }

    console_update_cursor();
}

void console_backspace(void) {
    console_put_char('\b');
}

void console_cursor_left(void) {
    if (console_col > 0) {
        console_col--;
    }
    else if (console_row > 0) {
        console_row--;
        console_col = console_columns - 1;
    }

    console_update_cursor();
}

void console_cursor_right(void) {
    if (console_col + 1 < console_columns) {
        console_col++;
    }
    else if (console_row + 1 < console_rows) {
        console_row++;
        console_col = 0;
    }

    console_update_cursor();
}

void console_write(const char * str) {
    if (str == NULL) {
        return;
    }

    while (*str != '\0') {
        console_put_char(*str++);
    }
}

void console_write_colored(const char * str, unsigned int color) {
    unsigned int old = console_get_color();
    console_set_color(color);
    console_write(str);
    console_set_color(old);
}

int print_char(char c, int col, int row, unsigned int color) {
    if (col >= 0 && col < console_columns && row >= 0 && row < console_rows) {
        console_col = col;
        console_row = row;
    }

    unsigned int old = console_get_color();
    console_set_color(color);
    console_put_char(c);
    console_set_color(old);

    return get_offset(console_col, console_row);
}

void kprint(const char * fmt, uint32_t color, ...) {
    console_write_colored(fmt, color);
}

void kprintln(void) {
    console_put_char('\n');
}

void kprintb(void) {
    console_backspace();
}

void clear_screen(void) {
    console_clear();
}

void delay(void) {
    for (unsigned int n = 0; n < 50000000; n++) {
        __asm__ volatile ("nop");
    }
}
