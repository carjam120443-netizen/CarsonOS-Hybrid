#include <stdint.h>
#include "include/arch.h"
#include "include/memory.h"
#include "include/pci.h"
#include "include/net.h"
#include "include/ata.h"
#include "include/fat32.h"
#include "include/disk.h"
#include "../build/generated/package_catalog.h"
#include "../userland/init/carson_init.h"

struct limine_framebuffer {
    uint64_t address, width, height, pitch;
    uint16_t bpp;
    uint8_t memory_model;
    uint8_t red_mask_size, red_mask_shift;
    uint8_t green_mask_size, green_mask_shift;
    uint8_t blue_mask_size, blue_mask_shift;
};
struct limine_framebuffer_response {
    uint64_t revision, framebuffer_count;
    struct limine_framebuffer **framebuffers;
};
struct limine_framebuffer_request {
    uint64_t id[4];
    uint64_t revision;
    struct limine_framebuffer_response *response;
};

__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t limine_requests_start_marker[4] = {
    0xf6b8f4b39de7d1ae, 0xfab91a6940fcb9cf,
    0x785c6ed015d3e316, 0x181e920a7852b9d9
};
__attribute__((used, section(".limine_requests")))
volatile uint64_t limine_base_revision[3] = {
    0xf9562b2d5c95a6c8, 0x6a7b384944536bdc, 3
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = {0xc7b1dd30df4c8b88, 0x0a82e883a194f07b,
            0x9d5827dcd881dd75, 0xa3148604f6fab11b},
    .revision = 0,
    .response = 0
};
__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t limine_requests_end_marker[2] = {
    0xadc0e0531bb10d03, 0x9572709f31764c62
};

#define COM1 0x3F8
static uint32_t theme_bg = 0x08111F;
static uint32_t theme_panel = 0x101E30;
static uint32_t theme_accent = 0x35D0C5;
static uint32_t theme_text = 0xE8F1FA;
static uint32_t theme_muted = 0x8DA6BD;
static uint32_t theme_titlebar = 0x19364A;
static uint32_t theme_titlebar_inner = 0x172536;
static uint32_t theme_sidebar = 0x0B1826;
#define BG theme_bg
#define PANEL theme_panel
#define ACCENT theme_accent
#define TEXT theme_text
#define MUTED theme_muted

enum { THEME_DEFAULT, THEME_CUSTOM, THEME_CHRISTMAS, THEME_COUNT };
static unsigned active_theme = THEME_CUSTOM;

static void apply_theme(unsigned theme)
{
    if (theme >= THEME_COUNT) return;
    active_theme = theme;
    if (theme == THEME_DEFAULT) {
        theme_bg = 0x0B1220;
        theme_panel = 0x162235;
        theme_accent = 0x6EA8FE;
        theme_text = 0xEDF4FF;
        theme_muted = 0xA0B2C8;
        theme_titlebar = 0x243B5A;
        theme_titlebar_inner = 0x1B2C43;
        theme_sidebar = 0x111D2E;
    } else if (theme == THEME_CUSTOM) {
        /* Preserve the original CarsonOS dark + teal appearance exactly. */
        theme_bg = 0x08111F;
        theme_panel = 0x101E30;
        theme_accent = 0x35D0C5;
        theme_text = 0xE8F1FA;
        theme_muted = 0x8DA6BD;
    } else {
        theme_bg = 0x102018;
        theme_panel = 0x182B20;
        theme_accent = 0xE05252;
        theme_text = 0xF3F5E9;
        theme_muted = 0xA9C5AE;
        theme_titlebar = 0x294A35;
        theme_titlebar_inner = 0x203B2A;
        theme_sidebar = 0x14251B;
    }
}

static struct limine_framebuffer *fb;

struct idt_gate {
    uint16_t offset_low; uint16_t selector; uint8_t ist; uint8_t type_attr;
    uint16_t offset_mid; uint32_t offset_high; uint32_t zero;
} __attribute__((packed));
struct idtr { uint16_t limit; uint64_t base; } __attribute__((packed));
struct exception_frame {
    uint64_t r15,r14,r13,r12,r11,r10,r9,r8;
    uint64_t rdi,rsi,rbp,rdx,rcx,rbx,rax;
    uint64_t vector,error,rip,cs,rflags;
};
extern void *isr_stub_table[32];
static struct idt_gate idt[32] __attribute__((aligned(16)));
static void idt_init(void) {
    uint16_t cs;
    __asm__ volatile ("mov %%cs, %0" : "=r"(cs));
    for (unsigned i=0;i<32;++i) {
        uint64_t a=(uint64_t)(uintptr_t)isr_stub_table[i];
        idt[i].offset_low=(uint16_t)a; idt[i].selector=cs;
        idt[i].ist=0; idt[i].type_attr=0x8E;
        idt[i].offset_mid=(uint16_t)(a>>16);
        idt[i].offset_high=(uint32_t)(a>>32); idt[i].zero=0;
    }
    struct idtr d={(uint16_t)(sizeof(idt)-1),(uint64_t)(uintptr_t)idt};
    __asm__ volatile ("lidt %0" : : "m"(d) : "memory");
}

/* Render complete frames in RAM before presenting them to the framebuffer. */
#define BACKBUFFER_MAX_WIDTH 1920
#define BACKBUFFER_MAX_HEIGHT 1080
static uint32_t backbuffer[BACKBUFFER_MAX_WIDTH * BACKBUFFER_MAX_HEIGHT];
static int backbuffer_enabled;

static void serial_init(void)
{
    arch_outb(COM1 + 1, 0);
    arch_outb(COM1 + 3, 0x80);
    arch_outb(COM1, 3);
    arch_outb(COM1 + 1, 0);
    arch_outb(COM1 + 3, 3);
    arch_outb(COM1 + 2, 0xC7);
    arch_outb(COM1 + 4, 0x0B);
}
static void serial_write_char(char c)
{
    while ((arch_inb(COM1 + 5) & 0x20) == 0) __asm__ volatile ("pause");
    arch_outb(COM1, (uint8_t)c);
}
static void serial_write(const char *s)
{
    while (*s) {
        if (*s == '\n') serial_write_char('\r');
        serial_write_char(*s++);
    }
}
static void serial_write_u64(uint64_t value)
{
    char digits[21];
    unsigned count = 0;
    if (value == 0) { serial_write_char('0'); return; }
    while (value && count < sizeof(digits)) {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    }
    while (count) serial_write_char(digits[--count]);
}
static uint32_t component(uint8_t value, uint8_t bits)
{
    if (!bits || bits > 8) return 0;
    return ((uint32_t)value * ((1u << bits) - 1u) + 127u) / 255u;
}
static void pixel(uint64_t x, uint64_t y, uint32_t color)
{
    if (!fb || x >= fb->width || y >= fb->height) return;
    if (backbuffer_enabled) {
        backbuffer[y * fb->width + x] = color;
        return;
    }
    uint32_t r = component((uint8_t)(color >> 16), fb->red_mask_size);
    uint32_t g = component((uint8_t)(color >> 8), fb->green_mask_size);
    uint32_t b = component((uint8_t)color, fb->blue_mask_size);
    uint32_t value = (r << fb->red_mask_shift) |
                     (g << fb->green_mask_shift) |
                     (b << fb->blue_mask_shift);
    volatile uint8_t *p = (volatile uint8_t *)(uintptr_t)fb->address
                        + y * fb->pitch + x * (fb->bpp / 8);
    for (uint16_t i = 0; i < fb->bpp / 8; ++i)
        p[i] = (uint8_t)(value >> (i * 8));
}

static void flush_region(uint64_t x, uint64_t y, uint64_t w, uint64_t h)
{
    if (!fb || !backbuffer_enabled || x >= fb->width || y >= fb->height)
        return;

    uint64_t x_end = w > fb->width - x ? fb->width : x + w;
    uint64_t y_end = h > fb->height - y ? fb->height : y + h;
    volatile uint8_t *base = (volatile uint8_t *)(uintptr_t)fb->address;

    for (uint64_t yy = y; yy < y_end; ++yy) {
        for (uint64_t xx = x; xx < x_end; ++xx) {
            uint32_t color = backbuffer[yy * fb->width + xx];
            uint32_t r = component((uint8_t)(color >> 16), fb->red_mask_size);
            uint32_t g = component((uint8_t)(color >> 8), fb->green_mask_size);
            uint32_t b = component((uint8_t)color, fb->blue_mask_size);
            uint32_t value = (r << fb->red_mask_shift) |
                             (g << fb->green_mask_shift) |
                             (b << fb->blue_mask_shift);
            volatile uint8_t *p = base + yy * fb->pitch + xx * (fb->bpp / 8);
            for (uint16_t i = 0; i < fb->bpp / 8; ++i)
                p[i] = (uint8_t)(value >> (i * 8));
        }
    }
}

static void flush_framebuffer(void)
{
    if (!fb || !backbuffer_enabled) return;
    serial_write("CarsonWM diagnostic: framebuffer flush entered\n");
    flush_region(0, 0, fb->width, fb->height);
    serial_write("CarsonWM diagnostic: framebuffer flush completed\n");
}
static void rect(uint64_t x, uint64_t y, uint64_t w, uint64_t h, uint32_t c)
{
    for (uint64_t yy = 0; yy < h; ++yy)
        for (uint64_t xx = 0; xx < w; ++xx) pixel(x + xx, y + yy, c);
}

/* 5x7 glyphs: A-Z, 0, 1, 6, 8, colon, dash, underscore and space. */
static uint8_t glyph(char c, uint8_t row)
{
    static const uint8_t alpha[26][7] = {
        {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},
        {14,17,16,16,16,17,14},{30,17,17,17,17,17,30},
        {31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
        {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},
        {14,4,4,4,4,4,14},{7,2,2,2,18,18,12},
        {17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
        {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},
        {14,17,17,17,17,17,14},{30,17,17,30,16,16,16},
        {14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
        {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
        {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},
        {17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
        {17,17,10,4,4,4,4},{31,1,2,4,8,16,31}
    };
    static const uint8_t zero[7]={14,17,19,21,25,17,14};
    static const uint8_t one[7]={4,12,4,4,4,4,14};
    static const uint8_t six[7]={14,16,16,30,17,17,14};
    static const uint8_t eight[7]={14,17,17,14,17,17,14};
    static const uint8_t four[7]={18,18,18,31,2,2,2};
    static const uint8_t two[7]={14,17,1,2,4,8,31};
    static const uint8_t three[7]={30,1,1,14,1,1,30};
    static const uint8_t five[7]={31,16,16,30,1,1,30};
    static const uint8_t seven[7]={31,1,2,4,8,8,8};
    static const uint8_t nine[7]={14,17,17,15,1,1,14};
    if (row >= 7) return 0;
    /* Input is stored in lowercase; the bitmap font is uppercase-only. */
    if (c >= 'a' && c <= 'z') c = (char)(c - ('a' - 'A'));
    if (c >= 'A' && c <= 'Z') return alpha[c-'A'][row];
    switch (c) {
        case '0': return zero[row]; case '1': return one[row];
        case '2': return two[row]; case '3': return three[row];
        case '4': return four[row]; case '5': return five[row];
        case '6': return six[row]; case '7': return seven[row];
        case '8': return eight[row]; case '9': return nine[row];
        case ':': return (row == 2 || row == 5) ? 4 : 0;
        case '-': return row == 3 ? 14 : 0;
        case '_': return row == 6 ? 31 : 0;
        case '.': return row == 6 ? 4 : 0;
        case ',': return row == 6 ? 4 : 0;
        case '|': return 4;
        case '/': return (uint8_t)(1u << (row < 5 ? 4-row : 0));
        case '\\': return (uint8_t)(1u << (row < 5 ? row : 4));
        case '(': return row == 0 || row == 6 ? 2 : 4;
        case ')': return row == 0 || row == 6 ? 8 : 4;
        case '+': return row == 3 ? 14 : (row >= 1 && row <= 5 ? 4 : 0);
        case '\'': return row < 2 ? 4 : 0;
        case '"': return row < 2 ? 10 : 0;
        default: return 0;
    }
}
static void text(const char *s, uint64_t x, uint64_t y,
                 uint32_t color, uint32_t scale)
{
    while (*s) {
        if (*s == ' ') { x += 6 * scale; ++s; continue; }
        for (uint8_t row=0; row<7; ++row) {
            uint8_t bits=glyph(*s,row);
            for (uint8_t col=0; col<5; ++col)
                if (bits & (1u << (4-col)))
                    rect(x+col*scale,y+row*scale,scale,scale,color);
        }
        x += 6 * scale;
        ++s;
    }
}

#define BOOT_LOG_LINES 12u
#define BOOT_LOG_WIDTH 96u
static char boot_log_lines[BOOT_LOG_LINES][BOOT_LOG_WIDTH];
static unsigned boot_log_count;
static char boot_log_current[BOOT_LOG_WIDTH];
static unsigned boot_log_current_len;

static void boot_screen_draw(void)
{
    if (!fb) return;

    rect(0, 0, fb->width, fb->height, BG);
    rect(28, 28, fb->width > 56 ? fb->width - 56 : fb->width, 3, ACCENT);
    text("CARSONOS HYBRID", 36, 54, TEXT, 3);
    text("SYSTEM STARTUP", 38, 88, ACCENT, 1);
    text("INITIALIZING KERNEL COMPONENTS", 38, 122, MUTED, 1);

    uint64_t line_y = 164;
    uint64_t line_step = 18;
    unsigned visible = boot_log_count < BOOT_LOG_LINES ? boot_log_count : BOOT_LOG_LINES;
    for (unsigned i = 0; i < visible; ++i) {
        text(boot_log_lines[i], 40, line_y + (uint64_t)i * line_step,
             i + 1 == visible ? ACCENT : TEXT, 1);
    }
    if (boot_log_current_len && visible < BOOT_LOG_LINES)
        text(boot_log_current, 40, line_y + (uint64_t)visible * line_step, ACCENT, 1);

    uint64_t bar_y = fb->height > 42 ? fb->height - 34 : 8;
    rect(36, bar_y, fb->width > 72 ? fb->width - 72 : fb->width, 2, PANEL);
    uint64_t bar_width = fb->width > 72 ? fb->width - 72 : fb->width;
    uint64_t progress = boot_log_count > 10 ? bar_width :
                       (bar_width * boot_log_count) / 10;
    if (progress) rect(36, bar_y, progress, 2, ACCENT);

    if (backbuffer_enabled)
        flush_region(0, 0, fb->width, fb->height);
}

static void boot_log(const char *message)
{
    if (!message) return;
    serial_write(message);

    while (*message) {
        char c = *message++;
        if (c == '\r') continue;
        if (c == '\n') {
            if (boot_log_current_len) {
                boot_log_current[boot_log_current_len] = '\0';
                if (boot_log_count < BOOT_LOG_LINES) {
                    for (unsigned i = 0; i < BOOT_LOG_WIDTH; ++i)
                        boot_log_lines[boot_log_count][i] = boot_log_current[i];
                    ++boot_log_count;
                } else {
                    for (unsigned row = 1; row < BOOT_LOG_LINES; ++row)
                        for (unsigned col = 0; col < BOOT_LOG_WIDTH; ++col)
                            boot_log_lines[row - 1][col] = boot_log_lines[row][col];
                    for (unsigned col = 0; col < BOOT_LOG_WIDTH; ++col)
                        boot_log_lines[BOOT_LOG_LINES - 1][col] = boot_log_current[col];
                }
                boot_log_current_len = 0;
                boot_log_current[0] = '\0';
            }
            boot_screen_draw();
        } else if (boot_log_current_len < BOOT_LOG_WIDTH - 1) {
            boot_log_current[boot_log_current_len++] = c;
            boot_log_current[boot_log_current_len] = '\0';
        }
    }
}

#define KBD_DATA 0x60
#define KBD_STATUS 0x64
static char command[64];
static struct pci_device_info net_device;
#define PACKAGE_CATALOG_CAPACITY 8192u
#define TERMINAL_HISTORY_LINES 64u
static uint8_t package_catalog[PACKAGE_CATALOG_CAPACITY];
static char terminal_history[TERMINAL_HISTORY_LINES][96];
static uint32_t terminal_history_color[TERMINAL_HISTORY_LINES];
static unsigned terminal_history_count;
static int catalog_from_disk;
static unsigned command_len;
static unsigned terminal_output_row;
static uint64_t term_x, term_y, term_w, term_h;
static uint64_t info_x, info_w;
static unsigned focused_window;
static int alt_pressed;
static uint64_t mouse_x, mouse_y;
static uint8_t mouse_packet[3];
static unsigned mouse_packet_index;
static int left_button_down;
static int mouse_ready, keyboard_ready, shift_pressed, geometry_initialized;
static int drag_window=-1;
static uint64_t drag_offset_x, drag_offset_y;
static int app_menu_open;
static int window_visible[3] = {1, 1, 0};
static int window_minimized[3];
static int window_maximized[3];
static uint64_t window_x[3], window_y[3], window_w[3], window_h[3];
static unsigned settings_page;

static void draw_window(uint64_t x, uint64_t y, uint64_t w, uint64_t h,
                        const char *title, unsigned id, int diagnose)
{
    if (diagnose) serial_write(id == 0 ? "CarsonWM diagnostic: terminal window draw entered\n" :
                              (id == 1 ? "CarsonWM diagnostic: system window draw entered\n" :
                                         "CarsonWM diagnostic: settings window draw entered\n"));
    uint32_t border = focused_window == id ? ACCENT : MUTED;
    rect(x, y, w, h, border);
    if (diagnose) serial_write("CarsonWM diagnostic: window border painted\n");
    rect(x + 2, y + 2, w - 4, h - 4, PANEL);
    if (diagnose) serial_write("CarsonWM diagnostic: window body painted\n");
    rect(x + 2, y + 2, w - 4, 25, focused_window == id ? theme_titlebar : theme_titlebar_inner);
    if (diagnose) serial_write("CarsonWM diagnostic: window titlebar painted\n");
    text(title, x + 12, y + 10, focused_window == id ? ACCENT : TEXT, 1);
    if (diagnose) serial_write("CarsonWM diagnostic: window title painted\n");

    /* Window controls: minimize, maximize/restore, close. */
    uint64_t controls_x = x + w - 66;
    text("-", controls_x + 5, y + 10, TEXT, 1);
    rect(controls_x + 25, y + 9, 10, 10, TEXT);
    rect(controls_x + 27, y + 11, 6, 6, 0x172536);
    text("X", controls_x + 47, y + 10, TEXT, 1);
    if (diagnose) serial_write("CarsonWM diagnostic: window controls painted\n");
    if (diagnose) serial_write(id == 0 ? "CarsonWM diagnostic: terminal window draw completed\n" :
                              (id == 1 ? "CarsonWM diagnostic: system window draw completed\n" :
                                         "CarsonWM diagnostic: settings window draw completed\n"));
}

static void draw_input(int present)
{
    uint64_t y = term_y + term_h - 43;
    rect(term_x + 12, y, term_w - 24, 30, 0x0A1725);
    text("CARSONOS >", term_x + 22, y + 10, ACCENT, 1);
    text(command, term_x + 100, y + 10, TEXT, 1);
    if (present)
        flush_region(term_x + 12, y, term_w - 24, 30);
}

static void output_line(const char *s, unsigned row, uint32_t color)
{
    unsigned index = terminal_output_row + row;
    unsigned slot = index % TERMINAL_HISTORY_LINES;
    unsigned n = 0;
    while (s[n] && n + 1 < sizeof(terminal_history[slot])) {
        terminal_history[slot][n] = s[n];
        ++n;
    }
    terminal_history[slot][n] = 0;
    terminal_history_color[slot] = color;
    if (terminal_history_count < index + 1)
        terminal_history_count = index + 1;
}

static void draw_terminal_history(void)
{
    unsigned max_rows = term_h > 110 ? (unsigned)((term_h - 110) / 26) : 1;
    if (max_rows > TERMINAL_HISTORY_LINES)
        max_rows = TERMINAL_HISTORY_LINES;
    unsigned first = terminal_history_count > max_rows
                   ? terminal_history_count - max_rows : 0;
    if (terminal_history_count - first > TERMINAL_HISTORY_LINES)
        first = terminal_history_count - TERMINAL_HISTORY_LINES;
    for (unsigned index = first; index < terminal_history_count; ++index) {
        unsigned slot = index % TERMINAL_HISTORY_LINES;
        unsigned row = index - first;
        text(terminal_history[slot], term_x + 20,
             term_y + 66 + row * 26, terminal_history_color[slot], 2);
    }
}

static void draw_cursor(void)
{
    /* Compact static pointer: dark outline, bright face, teal accent. */
    static const uint16_t shape[16] = {
        0x800,0xC00,0xE00,0xF00,0xF80,0xFC0,0xFE0,0xFF0,
        0xFF8,0xF80,0xDC0,0x8E0,0x06E,0x03C,0x018,0x000
    };
    /* Outline pass first, then face pass so later edges cannot overwrite it. */
    for (unsigned row=0; row<16; ++row) {
        for (unsigned col=0; col<12; ++col) {
            if (!(shape[row] & (0x800u >> col))) continue;
            int64_t x=(int64_t)mouse_x+col, y=(int64_t)mouse_y+row;
            for (int oy=-1; oy<=1; ++oy)
                for (int ox=-1; ox<=1; ++ox) {
                    if (!ox && !oy) continue;
                    int64_t px=x+ox, py=y+oy;
                    if (px>=0 && py>=0)
                        pixel((uint64_t)px,(uint64_t)py,0x06101C);
                }
        }
    }
    for (unsigned row=0; row<16; ++row)
        for (unsigned col=0; col<12; ++col)
            if (shape[row] & (0x800u >> col))
                pixel(mouse_x+col,mouse_y+row,
                      (row==0 || col==0) ? 0x35D0C5 : 0xFFFFFF);
}

static void draw_switcher(void)
{
    /* Static overlay: no animation, delay loop, or intermediate flushes. */
    const uint64_t w = 256;
    const uint64_t h = 90;
    uint64_t x = fb->width > w ? (fb->width - w) / 2 : 0;    uint64_t y = fb->height > h ? (fb->height - h) / 2 : 0;

    rect(x, y, w, h, ACCENT);
    rect(x + 2, y + 2, w - 4, h - 4, PANEL);
    text("ALT TAB", x + 14, y + 12, ACCENT, 1);
    static const char *names[3] = {"CARSONSHELL", "SYSTEM INFO", "SYSTEM SETTINGS"};
    text(names[focused_window < 3 ? focused_window : 0],
         x + 14, y + 36, TEXT, 1);
    flush_framebuffer();
}

static uint64_t app_menu_x(void) { return 8; }
static uint64_t app_menu_y(void) { return fb->height - 30 - 198; }

static void draw_app_menu(void)
{
    if (!app_menu_open) return;
    uint64_t x = app_menu_x();
    uint64_t y = app_menu_y();

    rect(x, y, 220, 198, ACCENT);
    rect(x + 2, y + 2, 216, 194, PANEL);
    text("BUILT IN APPS", x + 14, y + 12, ACCENT, 1);
    rect(x + 8, y + 34, 204, 1, MUTED);
    text("CARSONSHELL", x + 14, y + 48, TEXT, 1);
    text("SYSTEM INFO", x + 14, y + 80, TEXT, 1);
    text("CARSONBROWSE BETA", x + 14, y + 112, ACCENT, 1);
    text("SYSTEM SETTINGS", x + 14, y + 144, TEXT, 1);
}

static void draw_terminal_history(void);

static void draw_desktop(void)
{
    static int first_draw = 1;
    int diagnose = first_draw;
    first_draw = 0;
    if (diagnose) serial_write("CarsonWM diagnostic: desktop draw entered\n");

    rect(0, 0, fb->width, fb->height, BG);
    if (diagnose) serial_write("CarsonWM diagnostic: background painted\n");
    if (diagnose) serial_write("CarsonWM diagnostic: calculating window geometry\n");

    if (diagnose) {
        serial_write("CarsonWM geometry: framebuffer width="); serial_write_u64(fb->width);
        serial_write(" height="); serial_write_u64(fb->height); serial_write("\n");
    }
    if (!geometry_initialized) {
        term_x=24; term_y=42;
        term_w=fb->width*59/100;
        if(fb->width>220 && term_w>fb->width-220) term_w=fb->width-220;
        if(term_w<360 && fb->width>=384) term_w=360;
        term_h=fb->height>86?fb->height-86:fb->height;
        if(term_h<230 && fb->height>50) term_h=fb->height-50;
        info_x=term_x+term_w+14;
        info_w=fb->width>info_x+24?fb->width-info_x-24:0;
        window_x[0]=term_x; window_y[0]=term_y; window_w[0]=term_w; window_h[0]=term_h;
        window_x[1]=info_x; window_y[1]=term_y+36; window_w[1]=info_w; window_h[1]=210;
        window_x[2]=fb->width>700?(fb->width-680)/2:8;
        window_y[2]=34;
        window_w[2]=fb->width>700?680:(fb->width>16?fb->width-16:fb->width);
        window_h[2]=fb->height>500?fb->height-80:(fb->height>50?fb->height-50:fb->height);
        geometry_initialized=1;
        if(diagnose) serial_write("CarsonWM geometry: persistent bounds initialized\n");
    }
    /* Redrawing must not reset the positions selected by the user. */
    term_x=window_x[0]; term_y=window_y[0]; term_w=window_w[0]; term_h=window_h[0];
    if (diagnose) serial_write("CarsonWM diagnostic: window geometry calculated\n");

    if (window_visible[0] && !window_minimized[0])
        draw_window(window_x[0], window_y[0], window_w[0], window_h[0],
                    "CARSONSHELL - TERMINAL", 0, diagnose);
    if (window_visible[1] && !window_minimized[1])
        draw_window(window_x[1], window_y[1], window_w[1], window_h[1],
                    "SYSTEM INFO", 1, diagnose);
    if (window_visible[2] && !window_minimized[2])
        draw_window(window_x[2], window_y[2], window_w[2], window_h[2],
                    "SYSTEM SETTINGS", 2, diagnose);
    if (window_visible[0] && !window_minimized[0])
        draw_terminal_history();
    if (diagnose) serial_write("CarsonWM diagnostic: both window draws completed\n");

    /* Keep the system information panel free of the duplicate CarsonOS label. */
    if (diagnose) serial_write("CarsonWM diagnostic: system info content starting\n");
    if (window_visible[1] && !window_minimized[1]) {
        uint64_t ix = window_x[1] + 12;
        uint64_t iy = window_y[1] + 62;
        text("KERNEL: X86_64", ix, iy, TEXT, 1);
        text("BOOT: LIMINE", ix, iy + 28, TEXT, 1);
        text("SHELL: READY", ix, iy + 56, TEXT, 1);
    }
    if (diagnose) serial_write("CarsonWM diagnostic: system info content completed\n");

    if (window_visible[2] && !window_minimized[2]) {
        uint64_t sx=window_x[2], sy=window_y[2], sw=window_w[2], sh=window_h[2];
        uint64_t side=sw>190?166:sw/3;
        rect(sx+8,sy+36,side,sh>48?sh-44:sh,theme_sidebar);
        rect(sx+8+side,sy+36,1,sh>48?sh-44:sh,MUTED);
        static const char *pages[6]={"SYSTEM","DISPLAY","APPEARANCE","THEMES","NETWORK","ABOUT"};
        for(unsigned p=0;p<6;++p) {
            uint64_t py=sy+52+p*34;
            if(settings_page==p) rect(sx+14,py-5,side>18?side-12:side,27,theme_titlebar);
            text(pages[p],sx+22,py,TEXT,1);
        }
        uint64_t cx=sx+side+28, cy=sy+56;
        text(settings_page==0?"SYSTEM":settings_page==1?"DISPLAY":
             settings_page==2?"APPEARANCE":settings_page==3?"THEMES":settings_page==4?"NETWORK":"ABOUT",
             cx,cy,ACCENT,2);
        rect(cx,cy+26,sw>side+56?sw-side-64:16,1,MUTED);
        if(settings_page==0) {
            text("CARSONOS HYBRID",cx,cy+48,TEXT,1);
            text("KERNEL: X86_64",cx,cy+78,TEXT,1);
            text("BOOTLOADER: LIMINE",cx,cy+104,TEXT,1);
            text("WINDOW MANAGER: CARSONWM",cx,cy+130,TEXT,1);
            text("SETTINGS SERVICE: EARLY PREVIEW",cx,cy+156,MUTED,1);
        } else if(settings_page==1) {
            text("FRAMEBUFFER DISPLAY: ACTIVE",cx,cy+48,TEXT,1);
            text(fb->bpp==32?"PIXEL FORMAT: 32-BIT":"PIXEL FORMAT: 24-BIT",cx,cy+78,TEXT,1);
            text("BRIGHTNESS CONTROL: NOT AVAILABLE",cx,cy+112,MUTED,1);
            text("DISPLAY SCALING: NOT IMPLEMENTED",cx,cy+140,MUTED,1);
        } else if(settings_page==2) {
            text("COLOR SCHEME: ACTIVE THEME",cx,cy+48,TEXT,1);
            text("ACCENT COLOR: THEME CONTROLLED",cx,cy+78,TEXT,1);
            rect(cx,cy+108,42,18,ACCENT);
            text("CHOOSE A THEME ON THE THEMES PAGE",cx,cy+144,MUTED,1);
        } else if(settings_page==3) {
            text("SELECT A DESKTOP THEME",cx,cy+48,TEXT,1);
            text("DEFAULT - BLUE ACCENT",cx,cy+84,active_theme==THEME_DEFAULT?ACCENT:TEXT,1);
            rect(cx,cy+104,sw>side+56?sw-side-64:16,2,active_theme==THEME_DEFAULT?ACCENT:MUTED);
            text("CUSTOM - ORIGINAL TEAL LOOK",cx,cy+132,active_theme==THEME_CUSTOM?ACCENT:TEXT,1);
            rect(cx,cy+152,sw>side+56?sw-side-64:16,2,active_theme==THEME_CUSTOM?ACCENT:MUTED);
            text("CHRISTMAS - RED AND GREEN",cx,cy+180,active_theme==THEME_CHRISTMAS?ACCENT:TEXT,1);
            rect(cx,cy+200,sw>side+56?sw-side-64:16,2,active_theme==THEME_CHRISTMAS?ACCENT:MUTED);
            text("CLICK A THEME TO APPLY IT",cx,cy+236,MUTED,1);
        } else if(settings_page==4) {
            text(e1000_is_ready()?"ETHERNET: CONTROLLER READY":"ETHERNET: NOT READY",cx,cy+48,TEXT,1);
            text(e1000_is_ready()?(e1000_link_up()?"LINK: UP":"LINK: DOWN"):"LINK: UNAVAILABLE",cx,cy+78,TEXT,1);
            text("DHCP / IP CONFIGURATION: NOT IMPLEMENTED",cx,cy+112,MUTED,1);
            text("WI-FI SUPPORT: NOT IMPLEMENTED",cx,cy+140,MUTED,1);
        } else {
            text("CARSONOS HYBRID",cx,cy+48,TEXT,1);
            text("AN EXPERIMENTAL X86_64 OPERATING SYSTEM",cx,cy+78,TEXT,1);
            text("BUILT WITH C, NASM, AND LIMINE",cx,cy+104,TEXT,1);
            text("PROJECT: CARJAM120443-NETIZEN",cx,cy+140,MUTED,1);
        }
        text("THEMES APPLY NOW - SAVING AFTER REBOOT NOT AVAILABLE",
             cx,sh>34?sy+sh-28:sy+8,MUTED,1);
    }

    if (diagnose) serial_write("CarsonWM diagnostic: taskbar drawing started\n");
    rect(0, fb->height - 30, fb->width, 30, PANEL);
    rect(0, fb->height - 30, fb->width, 2, ACCENT);
    text("CARSONOS", 12, fb->height - 20, ACCENT, 1);
    text("TAB: SWITCH WINDOW", 120, fb->height - 20, MUTED, 1);
    if (diagnose) serial_write("CarsonWM diagnostic: taskbar drawing completed\n");

    if (diagnose) serial_write("CarsonWM diagnostic: app menu drawing started\n");
    draw_app_menu();
    if (diagnose) serial_write("CarsonWM diagnostic: app menu drawing completed\n");
    if (focused_window == 0 && window_visible[0] && !window_minimized[0])
        draw_input(0);
    if (diagnose) serial_write("CarsonWM diagnostic: terminal input area painted\n");
    /* This lamp reports that the kernel is running, not measured CPU usage. */
    rect(fb->width > 104 ? fb->width - 104 : 0, fb->height - 21, 7, 7, 0x55D68B);
    text("CPU ACTIVE", fb->width > 91 ? fb->width - 91 : 0,
         fb->height - 20, MUTED, 1);
    if (diagnose) serial_write("CarsonWM diagnostic: CPU status lamp painted\n");
    if (diagnose) serial_write("CarsonWM diagnostic: desktop content painted\n");
    draw_cursor();
    if (diagnose) serial_write("CarsonWM diagnostic: cursor painted\n");
    if (diagnose) serial_write("CarsonWM diagnostic: about to flush framebuffer\n");
    if (diagnose) serial_write("CarsonWM diagnostic: full framebuffer flush starting\n");
    flush_framebuffer();
    if (diagnose) serial_write("CarsonWM diagnostic: full framebuffer flush returned\n");
    if (diagnose) serial_write("CarsonWM diagnostic: desktop draw completed\n");
}

static void serial_write_hex(uint64_t v) {
    static const char d[]="0123456789ABCDEF";
    serial_write("0x");
    for (int sh=60;sh>=0;sh-=4) serial_write_char(d[(v>>sh)&15]);
}
static void format_hex(char *o,uint64_t v) {
    static const char d[]="0123456789ABCDEF";
    for (unsigned i=0;i<16;++i) o[i]=d[(v>>(60-i*4))&15];
    o[16]=0;
}
static const char *exception_name(uint64_t v) {
    static const char *const n[32]={
        "DIVIDE BY ZERO","DEBUG","NON MASKABLE INTERRUPT","BREAKPOINT",
        "OVERFLOW","BOUND RANGE","INVALID OPCODE","DEVICE NOT AVAILABLE",
        "DOUBLE FAULT","COPROCESSOR OVERRUN","INVALID TSS","SEGMENT NOT PRESENT",
        "STACK SEGMENT FAULT","GENERAL PROTECTION","PAGE FAULT","RESERVED",
        "X87 FLOATING POINT","ALIGNMENT CHECK","MACHINE CHECK","SIMD FLOATING POINT",
        "VIRTUALIZATION","CONTROL PROTECTION","RESERVED","RESERVED","RESERVED",
        "RESERVED","RESERVED","RESERVED","HYPERVISOR INJECTION",
        "VMM COMMUNICATION","SECURITY EXCEPTION","RESERVED"
    };
    return v<32?n[v]:"UNKNOWN EXCEPTION";
}
__attribute__((noreturn))
void carson_exception_handler(struct exception_frame *f) {
    __asm__ volatile ("cli");
    serial_write("\nCARSONOS KERNEL PANIC\nException: ");
    serial_write(exception_name(f->vector));
    serial_write("\nVector: "); serial_write_hex(f->vector);
    serial_write("\nError: "); serial_write_hex(f->error);
    serial_write("\nRIP: "); serial_write_hex(f->rip);
    serial_write("\nCS: "); serial_write_hex(f->cs);
    serial_write("\nRFLAGS: "); serial_write_hex(f->rflags);
    if (f->vector == 14) {
        uint64_t cr2;
        __asm__ volatile ("mov %%cr2, %0" : "=r"(cr2));
        serial_write("\nCR2: "); serial_write_hex(cr2);
    }
    serial_write("\n");
    if (fb) {
        char v[17]; uint64_t w=fb->width,h=fb->height;
        rect(0,0,w,h,0x17070B);
        rect(0,0,w,8,0xE04455);
        rect(24,24,w>48?w-48:w,h>48?h-48:h,0x21121B);
        rect(24,24,w>48?w-48:w,3,0xE04455);
        text("CARSONOS KERNEL PANIC",48,54,0xFF6677,2);
        text("A CPU EXCEPTION STOPPED THE KERNEL",48,86,TEXT,1);
        text(exception_name(f->vector),48,124,0xFFFFFF,2);
        text("VECTOR:",48,180,MUTED,1); format_hex(v,f->vector); text(v,150,180,TEXT,1);
        text("ERROR:",48,204,MUTED,1); format_hex(v,f->error); text(v,150,204,TEXT,1);
        text("RIP:",48,228,MUTED,1); format_hex(v,f->rip); text(v,150,228,TEXT,1);
        text("CS:",48,252,MUTED,1); format_hex(v,f->cs); text(v,150,252,TEXT,1);
        text("RFLAGS:",48,276,MUTED,1); format_hex(v,f->rflags); text(v,150,276,TEXT,1);
        text("SYSTEM HALTED - REBOOT REQUIRED",48,h>48?h-48:0,0xFF6677,1);
        const char *p[]={
            "   |,.  ,-.  |","   |()L( ()| |","   |.___.',|",
            "  .j ----   ."," /          \\","/ /         .",
            "/ /          .","/ /          |",". ,          |",
            ",.           |","|       .    .","|__      ___ )",
            "   ----...----"
        };
        uint64_t x=w>180?w-174:8;
        for(unsigned i=0;i<sizeof(p)/sizeof(p[0]);++i)
            text(p[i],x,112+i*10,0xE8F1FA,1);
        flush_framebuffer();
    }
    for (;;) __asm__ volatile ("cli; hlt");
}

static char ascii_lower(char c)
{
    if (c >= 'A' && c <= 'Z') return (char)(c + ('a' - 'A'));
    return c;
}

static int text_equal(const char *a, const char *b)
{
    while (*a && *b) {
        if (ascii_lower(*a) != ascii_lower(*b)) return 0;
        ++a;
        ++b;
    }
    return *a == 0 && *b == 0;
}

static int text_contains(const char *haystack, const char *needle)
{
    if (!*needle) return 1;
    for (; *haystack; ++haystack) {
        const char *a = haystack;
        const char *b = needle;
        while (*a && *b && ascii_lower(*a) == ascii_lower(*b)) {
            ++a;
            ++b;
        }
        if (!*b) return 1;
    }
    return 0;
}

static unsigned split_arguments(char *input, char *argv[], unsigned max_args)
{
    unsigned count = 0;
    char *p = input;
    while (*p && count < max_args) {
        while (*p == ' ' || *p == '\t') ++p;
        if (!*p) break;
        argv[count++] = p;
        while (*p && *p != ' ' && *p != '\t') ++p;
        if (*p) *p++ = 0;
    }
    return count;
}

static int catalog_load(uint32_t *catalog_size)
{
    *catalog_size = 0;
    if (fs_read_file("PACKAGES/INDEX.JSON", package_catalog,
                     sizeof(package_catalog) - 1, catalog_size)) {
        package_catalog[*catalog_size] = 0;
        catalog_from_disk = 1;
        return 1;
    }
    catalog_from_disk = 0;

    /* Embed the canonical packages/index.json at build time. FAT32 is optional. */
    if (sizeof(builtin_package_catalog) > sizeof(package_catalog))
        return 0;
    for (uint32_t i = 0; i < sizeof(builtin_package_catalog); ++i)
        package_catalog[i] = builtin_package_catalog[i];
    package_catalog[sizeof(builtin_package_catalog)] = 0;
    *catalog_size = (uint32_t)sizeof(builtin_package_catalog);
    return 1;
}

static int catalog_name_at(uint32_t *cursor, char *name, unsigned capacity)
{
    uint32_t i = *cursor;
    while (i + 6 < (uint32_t)sizeof(package_catalog) &&
           package_catalog[i]) {
        if (package_catalog[i] == '"' &&
            package_catalog[i+1] == 'n' &&
            package_catalog[i+2] == 'a' &&
            package_catalog[i+3] == 'm' &&
            package_catalog[i+4] == 'e' &&
            package_catalog[i+5] == '"') {
            uint32_t p = i + 6;
            while (package_catalog[p] && package_catalog[p] != ':') ++p;
            if (!package_catalog[p]) break;
            ++p;
            while (package_catalog[p] == ' ' || package_catalog[p] == '\n' ||
                   package_catalog[p] == '\r' || package_catalog[p] == '\t') ++p;
            if (package_catalog[p++] != '"') {
                i += 6;
                continue;
            }
            unsigned n = 0;
            while (package_catalog[p] && package_catalog[p] != '"' &&
                   n + 1 < capacity) {
                name[n++] = (char)package_catalog[p++];
            }
            name[n] = 0;
            *cursor = p < (uint32_t)sizeof(package_catalog) ? p + 1 : p;
            return n != 0;
        }
        ++i;
    }
    *cursor = i;
    return 0;
}

static void carpkg_help(void)
{
    output_line("CARPKG - PACKAGE MANAGER", 0, ACCENT);
    output_line("LIST | SEARCH NAME | INFO NAME", 1, TEXT);
    output_line("REPO | STATUS | INSTALLED", 2, TEXT);
    output_line("INSTALL | REMOVE | UPDATE | UPGRADE", 3, TEXT);
    output_line("INSTALL/REMOVE NEED WRITABLE FS + NET", 4, MUTED);
}

static void carpkg_catalog_command(const char *subcommand, const char *query)
{
    uint32_t size = 0;
    if (!catalog_load(&size)) {
        output_line("PACKAGE CATALOG NOT AVAILABLE", 0, MUTED);
        output_line("BUILT-IN PACKAGE CATALOG UNAVAILABLE", 1, TEXT);
        return;
    }

    output_line(text_equal(subcommand, "search") ?
                "PACKAGE SEARCH RESULTS" : "AVAILABLE PACKAGES", 0, ACCENT);
    uint32_t cursor = 0;
    unsigned shown = 0;
    char name[64];
    while (cursor < size && shown < 3 &&
           catalog_name_at(&cursor, name, sizeof(name))) {
        if (!query || text_contains(name, query)) {
            output_line(name, 1 + shown, TEXT);
            ++shown;
        }
    }
    if (!shown)
        output_line(query ? "NO MATCHING PACKAGES" : "CATALOG IS EMPTY", 1, MUTED);
    output_line(catalog_from_disk ? "SOURCE: FAT32 OVERRIDE" : "SOURCE: EMBEDDED KERNEL CATALOG", 4, MUTED);
}

static void carpkg_run(unsigned argc, char *argv[])
{
    const char *sub = argc > 1 ? argv[1] : "help";
    const char *arg = argc > 2 ? argv[2] : 0;

    if (text_equal(sub, "help") || text_equal(sub, "--help") ||
        text_equal(sub, "-h")) {
        carpkg_help();
    } else if (text_equal(sub, "list") || text_equal(sub, "ls")) {
        carpkg_catalog_command("list", 0);
    } else if (text_equal(sub, "search") || text_equal(sub, "find")) {
        if (!arg) {
            output_line("USAGE: CARPKG SEARCH NAME", 0, MUTED);
            output_line("EXAMPLE: CARPKG SEARCH EDITOR", 1, TEXT);
        } else {
            carpkg_catalog_command("search", arg);
        }
    } else if (text_equal(sub, "repo") || text_equal(sub, "repositories")) {
        output_line("REPOSITORY: CARSONOS-STABLE", 0, ACCENT);
        output_line("GIT: CARJAM120443-NETIZEN/CARSONOS-HYBRID", 1, TEXT);
        output_line("CATALOG: PACKAGES/INDEX.JSON", 2, TEXT);
        output_line("BOOTED OS REPO: LOCAL CATALOG ONLY", 4, MUTED);
    } else if (text_equal(sub, "status")) {
        output_line("CARPKG STATUS", 0, ACCENT);
        uint32_t catalog_size = 0;
        int catalog_ready = catalog_load(&catalog_size);
        output_line(!catalog_ready ? "PACKAGE CATALOG: UNAVAILABLE" :
                    (catalog_from_disk ? "PACKAGE CATALOG: FAT32 OVERRIDE" : "PACKAGE CATALOG: EMBEDDED"), 1, TEXT);
        output_line(e1000_is_ready() ? "NETWORK DEVICE: READY" : "NETWORK DEVICE: NOT READY", 2, TEXT);
        output_line("ONLINE REPO SYNC: NOT IMPLEMENTED", 3, MUTED);
    } else if (text_equal(sub, "installed")) {
        output_line("INSTALLED PACKAGE DATABASE MISSING", 0, MUTED);
        output_line("INSTALL STATE IS NOT PERSISTED YET", 1, TEXT);
    } else if (text_equal(sub, "info")) {
        if (!arg) {
            output_line("USAGE: CARPKG INFO NAME", 0, MUTED);
        } else {
            output_line("PACKAGE DETAILS REQUIRE INDEX METADATA", 0, ACCENT);
            output_line("USE CARPKG SEARCH TO CHECK THE CATALOG", 1, TEXT);
            output_line("FULL INFO VIEW NOT IMPLEMENTED", 2, MUTED);
        }
    } else if (text_equal(sub, "install") || text_equal(sub, "add")) {
        output_line(arg ? "INSTALL REQUEST RECEIVED" : "USAGE: CARPKG INSTALL NAME", 0, ACCENT);
        output_line("INSTALL NOT AVAILABLE: NO WRITABLE FS", 1, MUTED);
        output_line("SAFE INSTALLER IS STILL IN DEVELOPMENT", 2, TEXT);
    } else if (text_equal(sub, "remove") || text_equal(sub, "uninstall")) {
        output_line(arg ? "REMOVE REQUEST RECEIVED" : "USAGE: CARPKG REMOVE NAME", 0, ACCENT);
        output_line("REMOVAL NOT READY: NO PACKAGE DATABASE", 1, MUTED);
    } else if (text_equal(sub, "update") || text_equal(sub, "refresh")) {
        output_line("REPOSITORY UPDATE REQUESTED", 0, ACCENT);
        output_line("ONLINE SYNC NOT IMPLEMENTED IN KERNEL", 1, MUTED);
        output_line("HOST: PYTHON3 TOOLS/CARPKG.PY UPDATE", 2, TEXT);
    } else if (text_equal(sub, "upgrade")) {
        output_line("UPGRADE CHECK NOT AVAILABLE", 0, MUTED);
        output_line("NEEDS INSTALLED DATABASE + REPO SYNC", 1, TEXT);
    } else if (text_equal(sub, "clean") || text_equal(sub, "autoremove")) {        output_line("NO PACKAGE CACHE TO CLEAN", 0, MUTED);
        output_line("PACKAGE INSTALLER IS NOT ENABLED", 1, TEXT);
    } else if (text_equal(sub, "verify")) {
        output_line("CATALOG FILE READ CHECK", 0, ACCENT);
        uint32_t size = 0;
        if (catalog_load(&size)) {
            output_line("INDEX FILE READABLE", 1, TEXT);
            output_line("SHA256 PACKAGE VERIFY NOT IMPLEMENTED", 2, MUTED);
        } else {
            output_line("INDEX FILE MISSING OR UNREADABLE", 1, MUTED);
        }
    } else {
        output_line("UNKNOWN CARPKG SUBCOMMAND", 0, MUTED);
        output_line("TYPE CARPKG HELP", 1, TEXT);
    }
}

static void net_help(void)
{
    output_line("NET STATUS - SHOW DEVICE AND LINK", 0, TEXT);
    output_line("NET UP - INITIALIZE / RETRY E1000", 1, TEXT);
    output_line("NET DHCP - DHCP CLIENT NOT IMPLEMENTED", 2, MUTED);
    output_line("NET WIFI - NO WIFI DRIVER YET", 3, MUTED);
}

static void net_run(unsigned argc, char *argv[])
{
    const char *sub = argc > 1 ? argv[1] : "status";

    if (text_equal(sub, "help") || text_equal(sub, "--help")) {
        net_help();
    } else if (text_equal(sub, "status") || text_equal(sub, "stat")) {
        output_line("CARSONNET STATUS", 0, ACCENT);
        output_line(e1000_is_ready() ? "E1000 CONTROLLER: READY" :
                    "E1000 CONTROLLER: NOT READY", 1, TEXT);
        output_line(e1000_is_ready() ?
                    (e1000_link_up() ? "PHYSICAL LINK: UP" : "PHYSICAL LINK: DOWN") :
                    "PHYSICAL LINK: UNAVAILABLE", 2, TEXT);
        output_line("DHCP / IPV4 CONFIG: NOT IMPLEMENTED", 3, MUTED);
        output_line("INTERNET ACCESS: NOT AVAILABLE YET", 4, MUTED);
    } else if (text_equal(sub, "up") || text_equal(sub, "start")) {
        if (e1000_is_ready()) {
            output_line("E1000 ALREADY INITIALIZED", 0, ACCENT);
            output_line(e1000_link_up() ? "PHYSICAL LINK: UP" :
                        "PHYSICAL LINK: DOWN", 1, TEXT);
            output_line("DHCP CLIENT IS NOT IMPLEMENTED", 2, MUTED);
            output_line("NO IP ADDRESS HAS BEEN CONFIGURED", 3, MUTED);
        } else if (!pci_find_e1000(&net_device)) {
            output_line("NO SUPPORTED E1000 ADAPTER FOUND", 0, MUTED);
            output_line("USE VIRTUALBOX INTEL PRO/1000 (82540EM)", 1, TEXT);
            output_line("CHECK VM NETWORK ADAPTER SETTINGS", 2, TEXT);
            output_line("THEN RUN: NET UP", 3, ACCENT);
        } else {
            if (e1000_init(&net_device)) {
                output_line("E1000 INITIALIZED SUCCESSFULLY", 0, ACCENT);
                output_line(e1000_link_up() ? "PHYSICAL LINK: UP" :
                            "PHYSICAL LINK: DOWN", 1, TEXT);
                output_line("DHCP CLIENT IS NOT IMPLEMENTED", 2, MUTED);
                output_line("NO IP ADDRESS HAS BEEN CONFIGURED", 3, MUTED);
            } else {
                output_line("E1000 INITIALIZATION FAILED", 0, MUTED);
                output_line("FAILURE STAGE:", 1, TEXT);
                char stage_text[4] = {
                    (char)('0' + (e1000_failure_stage() / 10u) % 10u),
                    (char)('0' + e1000_failure_stage() % 10u), 0, 0
                };
                output_line(stage_text + (stage_text[0] == '0'), 2, TEXT);
                output_line("CHECK SERIAL LOG FOR DRIVER DETAILS", 3, MUTED);
            }
        }
    } else if (text_equal(sub, "dhcp")) {
        output_line("DHCP CLIENT NOT IMPLEMENTED", 0, MUTED);
        output_line("NO IP ADDRESS OR DEFAULT ROUTE IS SET", 1, TEXT);
    } else if (text_equal(sub, "wifi")) {
        output_line("WIFI SUPPORT NOT IMPLEMENTED", 0, MUTED);
        output_line("CURRENT DRIVER TARGET: VIRTUALBOX E1000", 1, TEXT);
    } else if (text_equal(sub, "ping")) {
        output_line("PING NOT IMPLEMENTED: ICMP IS MISSING", 0, MUTED);
    } else if (text_equal(sub, "dns")) {
        output_line("DNS RESOLVER NOT IMPLEMENTED", 0, MUTED);
        output_line("ONLY A DNS QUERY BUILDER EXISTS", 1, TEXT);
    } else if (text_equal(sub, "ip") || text_equal(sub, "config")) {
        output_line("IP CONFIGURATION NOT IMPLEMENTED", 0, MUTED);
        output_line("DHCP / STATIC IPV4 SETUP IS NOT READY", 1, TEXT);
    } else {
        output_line("UNKNOWN NET COMMAND", 0, MUTED);
        output_line("TYPE NET HELP", 1, TEXT);
    }
}

static void run_command(void)
{
    command[command_len] = 0;
    if (!command_len) { draw_input(1); return; }

    char *argv[4] = {0};
    unsigned argc = split_arguments(command, argv, 4);
    const char *root = argc ? argv[0] : "";
    unsigned lines = text_equal(root, "help") ? 8 :
                     text_equal(root, "about") ? 3 :
                     text_equal(root, "fetch") ? 4 :
                     text_equal(root, "net") ? 5 :
                     text_equal(root, "disk") ? 9 :
                     text_equal(root, "fs") ? 3 :
                     text_equal(root, "carpkg") ? 5 :
                     text_equal(root, "carsonbrowse") || text_equal(root, "firefox") ? 4 :
                     text_equal(root, "clear") || text_equal(root, "test_panic") ? 0 : 1;
    unsigned max_rows = term_h > 110 ? (unsigned)((term_h - 110) / 26) : 1;
    if (max_rows == 0) max_rows = 1;

    (void)max_rows; /* terminal history scrolls instead of being erased */

    /* Reserve clean history slots for this command so unused rows stay blank. */
    for (unsigned i = 0; i < lines && i < TERMINAL_HISTORY_LINES; ++i) {
        unsigned slot = (terminal_output_row + i) % TERMINAL_HISTORY_LINES;
        terminal_history[slot][0] = 0;
        terminal_history_color[slot] = MUTED;
    }

    if (text_equal(root, "help")) {
        output_line("HELP - SHOW COMMANDS", 0, TEXT);
        output_line("CLEAR - CLEAR SCREEN", 1, TEXT);
        output_line("ABOUT - ABOUT CARSONOS", 2, TEXT);
        output_line("FETCH - SHOW SYSTEM INFO", 3, TEXT);
        output_line("TEST_PANIC - TEST PANIC SCREEN", 4, TEXT);
        output_line("NET [STATUS|UP|DHCP|WIFI|HELP]", 5, TEXT);
        output_line("CARPKG - PACKAGE MANAGER", 6, TEXT);
        output_line("DISK [LIST|INFO|FORMAT] - DISK TOOLS", 7, TEXT);
        output_line("CARSONBROWSE - BROWSER STATUS", 7, TEXT);
    } else if (text_equal(root, "clear")) {
        rect(term_x + 12, term_y + 54, term_w - 24, term_h - 110, PANEL);
        terminal_output_row = 0;
        terminal_history_count = 0;
    } else if (text_equal(root, "about")) {
        output_line("CARSONOS HYBRID", 0, ACCENT);
        output_line("A TINY X86_64 KERNEL.", 1, TEXT);
        output_line("BUILT FROM SCRATCH.", 2, TEXT);
    } else if (text_equal(root, "fetch")) {
        output_line("CARSONOS HYBRID", 0, ACCENT);
        output_line("KERNEL: X86_64", 1, TEXT);
        output_line("BOOT: LIMINE", 2, TEXT);
        output_line("FRAMEBUFFER: ACTIVE", 3, TEXT);
    } else if (text_equal(root, "net")) {
        net_run(argc, argv);
    } else if (text_equal(root, "disk")) {
        disk_command(argc, argv, output_line, ACCENT, TEXT, MUTED);
    } else if (text_equal(root, "fs")) {
        output_line("FILESYSTEM:", 0, ACCENT);
        output_line(fs_is_mounted() ? "FAT32: MOUNTED READ ONLY" : "FAT32: NOT MOUNTED", 1, TEXT);
        output_line(fs_status(), 2, MUTED);
    } else if (text_equal(root, "carpkg")) {
        carpkg_run(argc, argv);
    } else if (text_equal(root, "carsonbrowse") || text_equal(root, "firefox")) {
        output_line("CARSONBROWSE STATUS", 0, ACCENT);
        output_line(e1000_is_ready() && e1000_link_up() ?
                    "NETWORK LINK: UP" : "NETWORK DRIVER: NOT READY", 1, TEXT);
        output_line("HTTP FETCH: WAITING FOR NETWORK STACK", 2, MUTED);
        output_line("HTTPS/TLS: NOT IMPLEMENTED", 3, MUTED);
    } else if (text_equal(root, "test_panic")) {
        struct exception_frame test = {0};
        test.vector = 3;
        test.rip = (uint64_t)(uintptr_t)__builtin_return_address(0);
        test.cs = 0x28;
        test.rflags = 0x202;
        carson_exception_handler(&test);
    } else {
        output_line("UNKNOWN COMMAND - TYPE HELP", 0, MUTED);
    }

    terminal_output_row += lines;
    command_len = 0;
    command[0] = 0;
    rect(term_x + 12, term_y + 54, term_w - 24, term_h - 110, PANEL);
    draw_terminal_history();
    draw_input(0);
    flush_region(term_x + 12, term_y + 54, term_w - 24, term_h - 110);
    flush_region(term_x + 12, term_y + term_h - 43, term_w - 24, 30);
}
static char key_character(uint8_t sc)
{
    static const char keys[58] = {
        [2]='1',[3]='2',[4]='3',[5]='4',[6]='5',[7]='6',[8]='7',[9]='8',
        [10]='9',[11]='0',[12]='-',[13]='=',[16]='q',[17]='w',[18]='e',
        [19]='r',[20]='t',[21]='y',[22]='u',[23]='i',[24]='o',[25]='p',
        [26]='[',[27]=']',[30]='a',[31]='s',[32]='d',[33]='f',[34]='g',
        [35]='h',[36]='j',[37]='k',[38]='l',[39]=';',[40]='\'',
        [41]='`',[43]='\\',[44]='z',[45]='x',[46]='c',[47]='v',
        [48]='b',[49]='n',[50]='m',[51]=',',[52]='.',[53]='/',[57]=' '
    };
    char ch = sc < 58 ? keys[sc] : 0;
    if (!shift_pressed) return ch;

    if (ch >= 'a' && ch <= 'z') return (char)(ch - ('a' - 'A'));
    switch (ch) {
        case '1': return '!'; case '2': return '@'; case '3': return '#';
        case '4': return '$'; case '5': return '%'; case '6': return '^';
        case '7': return '&'; case '8': return '*'; case '9': return '(';
        case '0': return ')'; case '-': return '_'; case '=': return '+';
        case '[': return '{'; case ']': return '}';
        case ';': return ':'; case '\'': return '"'; case '`': return '~';
        case '\\': return '|'; case ',': return '<'; case '.': return '>';
        case '/': return '?';
        default: return ch;
    }
}

static void keyboard_poll(void)
{
    uint8_t status = arch_inb(KBD_STATUS);
    if (!(status & 1)) return;
    /* Mouse bytes belong to mouse_poll; never consume AUX data here. */
    if (status & 0x20) return;
    if (!keyboard_ready) return;

    uint8_t sc = arch_inb(KBD_DATA);
    if (sc == 0x38) { alt_pressed = 1; return; }
    if (sc == 0xB8) { alt_pressed = 0; draw_desktop(); return; }
    if (sc == 0x2A || sc == 0x36) { shift_pressed = 1; return; }
    if (sc == 0xAA || sc == 0xB6) { shift_pressed = 0; return; }
    if (sc & 0x80) return;

    if (sc == 0x0F) {
        for(unsigned step=1;step<=3;++step) {
            unsigned next=(focused_window+step)%3;
            if(window_visible[next]&&!window_minimized[next]) {
                focused_window=next;
                break;
            }
        }
        draw_desktop();
        if (alt_pressed) draw_switcher();
        return;
    }
    if (focused_window != 0 || !window_visible[0] || window_minimized[0]) return;

    if (sc == 0x1C) { run_command(); return; }
    if (sc == 0x0E) {
        if (command_len) command[--command_len] = 0;
        draw_input(1);
        return;
    }
    char ch = key_character(sc);
    if (ch && command_len < sizeof(command) - 1) {
        command[command_len++] = ch;
        command[command_len] = 0;
        draw_input(1);
    }
}

#define MOUSE_STATUS 0x64
#define MOUSE_DATA 0x60

static int ps2_wait_input(void)
{
    for (unsigned i = 0; i < 100000; ++i) {
        if (!(arch_inb(MOUSE_STATUS) & 2)) return 1;
        __asm__ volatile ("pause");
    }
    return 0;
}
static int ps2_wait_output(void)
{
    for (unsigned i = 0; i < 100000; ++i) {
        if (arch_inb(MOUSE_STATUS) & 1) return 1;
        __asm__ volatile ("pause");
    }
    return 0;
}
static int mouse_write(uint8_t value)
{
    if (!ps2_wait_input()) return 0;
    arch_outb(MOUSE_STATUS, 0xD4);
    if (!ps2_wait_input()) return 0;
    arch_outb(MOUSE_DATA, value);
    return 1;
}
static int mouse_read_ack(void)
{
    if (!ps2_wait_output()) return 0;
    return arch_inb(MOUSE_DATA) == 0xFA;
}
static int controller_wait_input(void){
    for(unsigned i=0;i<100000;++i){if(!(arch_inb(KBD_STATUS)&2))return 1;__asm__ volatile("pause");}
    return 0;
}
static int controller_wait_output(void){
    for(unsigned i=0;i<100000;++i){if(arch_inb(KBD_STATUS)&1)return 1;__asm__ volatile("pause");}
    return 0;
}
static void keyboard_init(void){
    keyboard_ready=0;
    if(!controller_wait_input())return;
    arch_outb(KBD_STATUS,0xAD);
    if(!controller_wait_input())return;
    arch_outb(KBD_STATUS,0xA7);
    for(unsigned i=0;i<32&&(arch_inb(KBD_STATUS)&1);++i)(void)arch_inb(KBD_DATA);
    if(!controller_wait_input())return;
    arch_outb(KBD_STATUS,0x20);
    if(!controller_wait_output())return;
    uint8_t cfg=arch_inb(KBD_DATA);
    cfg=(uint8_t)((cfg&~0x03u)|0x40u);
    if(!controller_wait_input())return;
    arch_outb(KBD_STATUS,0x60);
    if(!controller_wait_input())return;
    arch_outb(KBD_DATA,cfg);
    if(!controller_wait_input())return;
    arch_outb(KBD_STATUS,0xAE);
    keyboard_ready=1;
    serial_write("PS/2 keyboard: polling controller initialized\n");
}
static void mouse_init(void)
{
    mouse_ready = 0;
    mouse_x = fb->width / 2;
    mouse_y = fb->height / 2;
    serial_write("PS/2 mouse: init entered\n");

    if (!ps2_wait_input()) {
        serial_write("PS/2 mouse: controller busy before enable\n");
        return;
    }

    arch_outb(MOUSE_STATUS, 0xA8);
    serial_write("PS/2 mouse: auxiliary port enable command sent\n");

    if (!ps2_wait_input()) {
        serial_write("PS/2 mouse: controller busy before device command\n");
        return;
    }

    if (!mouse_write(0xF4)) {
        serial_write("PS/2 mouse: could not send enable command\n");
        return;
    }
    serial_write("PS/2 mouse: enable command sent\n");

    if (!mouse_read_ack()) {
        serial_write("PS/2 mouse: no ACK received\n");
        return;
    }

    mouse_ready = 1;
    serial_write("PS/2 mouse: polling enabled\n");
}
static void handle_mouse_click(void)
{
    /* Check title-bar controls before ordinary window focus. */
    /* Hit-test in reverse paint order so the topmost window receives clicks. */
    for (unsigned order = 0; order < 3; ++order) {
        unsigned id = 2 - order;
        if (!window_visible[id] || window_minimized[id]) continue;
        uint64_t x = window_x[id], y = window_y[id];
        uint64_t w = window_w[id];
        if (mouse_x >= x + w - 68 && mouse_x < x + w &&
            mouse_y >= y + 2 && mouse_y < y + 27) {
            uint64_t local_x = mouse_x - (x + w - 68);
            if (local_x < 22) {
                window_minimized[id] = 1;
            } else if (local_x < 44) {
                if (!window_maximized[id]) {
                    drag_offset_x=window_x[id]; drag_offset_y=window_y[id];
                    window_x[id]=8; window_y[id]=8;
                    window_w[id]=fb->width>16?fb->width-16:fb->width;
                    window_h[id]=fb->height>46?fb->height-46:fb->height;
                    window_maximized[id]=1;
                } else {
                    window_x[id]=drag_offset_x; window_y[id]=drag_offset_y;
                    window_w[id]=id==0?(fb->width*59/100):
                                 (id==1?info_w:(fb->width>700?680:fb->width-16));
                    window_h[id]=id==0?(fb->height>86?fb->height-86:fb->height):
                                 (id==1?210:(fb->height>500?fb->height-80:fb->height-50));
                    if(id==2) { window_x[id]=fb->width>700?(fb->width-680)/2:8; window_y[id]=34; }
                    window_maximized[id]=0;
                }
            } else {
                window_visible[id] = 0;
                window_minimized[id] = 0;
            }
            focused_window = id;
            return;
        }
        if (mouse_x >= x && mouse_x < x + w &&
            mouse_y >= y && mouse_y < y + 27) {
            focused_window=id; drag_window=(int)id;
            drag_offset_x=mouse_x-x; drag_offset_y=mouse_y-y;
            return;
        }
        if (!app_menu_open && mouse_x >= x && mouse_x < x + w &&
            mouse_y >= y + 27 && mouse_y < y + window_h[id]) {
            focused_window=id;
            if (id == 2 && mouse_x < x + 184) {
                uint64_t local_y=mouse_y-y;
                if(local_y>=43 && local_y<77) settings_page=0;
                else if(local_y>=77 && local_y<111) settings_page=1;
                else if(local_y>=111 && local_y<145) settings_page=2;
                else if(local_y>=145 && local_y<179) settings_page=3;
                else if(local_y>=179 && local_y<213) settings_page=4;
                else if(local_y>=213 && local_y<247) settings_page=5;
            } else if (id == 2 && settings_page == 3) {
                uint64_t local_y=mouse_y-y;
                if(local_y>=95 && local_y<145) apply_theme(THEME_DEFAULT);
                else if(local_y>=145 && local_y<195) apply_theme(THEME_CUSTOM);
                else if(local_y>=195 && local_y<245) apply_theme(THEME_CHRISTMAS);
            }
            return;
        }
    }

    uint64_t taskbar_y = fb->height - 30;
    if (mouse_y >= taskbar_y && mouse_x < 100) {
        app_menu_open = !app_menu_open;
        return;
    }

    if (app_menu_open) {
        uint64_t x = app_menu_x();
        uint64_t y = app_menu_y();
        if (mouse_x >= x && mouse_x < x + 220 &&
            mouse_y >= y + 36 && mouse_y < y + 76) {            focused_window = 0;
            window_visible[0] = 1;
            window_minimized[0] = 0;
            app_menu_open = 0;
            return;
        }
        if (mouse_x >= x && mouse_x < x + 220 &&
            mouse_y >= y + 76 && mouse_y < y + 108) {
            focused_window = 1;
            window_visible[1] = 1;
            window_minimized[1] = 0;
            app_menu_open = 0;
            return;
        }
        if (mouse_x >= x && mouse_x < x + 220 &&
            mouse_y >= y + 108 && mouse_y < y + 140) {
            focused_window = 0;
            window_visible[0] = 1;
            window_minimized[0] = 0;
            app_menu_open = 0;
            output_line("CARSONBROWSE BETA", 0, ACCENT);
            output_line("TEXT-ONLY HTTP BROWSER CORE IS IN DEVELOPMENT.", 1, TEXT);
            output_line("NO LIVE NETWORK, HTTPS, OR PAGE WINDOW YET.", 2, MUTED);
            output_line("CARSONNET PACKET MODULES: EXPERIMENTAL.", 3, MUTED);
            terminal_output_row += 4;
            return;
        }
        if (mouse_x >= x && mouse_x < x + 220 &&
            mouse_y >= y + 140 && mouse_y < y + 176) {
            focused_window=2;
            window_visible[2]=1;
            window_minimized[2]=0;
            app_menu_open=0;
            return;
        }
        if (mouse_x < x || mouse_x >= x + 220 ||
            mouse_y < y || mouse_y >= y + 198)
            app_menu_open = 0;
    }
}

static void mouse_poll(void)
{
    uint8_t status=arch_inb(MOUSE_STATUS);
    if (!(status&1) || !(status&0x20)) return;
    if (!mouse_ready) { (void)arch_inb(MOUSE_DATA); return; }
    uint8_t data = arch_inb(MOUSE_DATA);
    if (mouse_packet_index == 0 && !(data & 0x08)) return;
    mouse_packet[mouse_packet_index++] = data;
    if (mouse_packet_index < 3) return;
    mouse_packet_index = 0;
    if (mouse_packet[0] & 0xC0) return;

    int dx = (int)(int8_t)mouse_packet[1];
    int dy = (int)(int8_t)mouse_packet[2];
    int64_t nx = (int64_t)mouse_x + dx;
    int64_t ny = (int64_t)mouse_y - dy;
    if (nx < 0) nx = 0;
    if (ny < 0) ny = 0;
    if (nx >= (int64_t)fb->width) nx = (int64_t)fb->width - 1;
    if (ny >= (int64_t)fb->height) ny = (int64_t)fb->height - 1;

    int moved=(uint64_t)nx!=mouse_x || (uint64_t)ny!=mouse_y;
    mouse_x=(uint64_t)nx; mouse_y=(uint64_t)ny;
    int left_now=(mouse_packet[0]&1)!=0;
    int clicked=left_now&&!left_button_down;
    int released=!left_now&&left_button_down;
    left_button_down=left_now;
    if(released) drag_window=-1;
    if(left_now && drag_window>=0 && moved) {
        unsigned id=(unsigned)drag_window;
        int64_t px=(int64_t)mouse_x-(int64_t)drag_offset_x;
        int64_t py=(int64_t)mouse_y-(int64_t)drag_offset_y;
        if (px < 0) px = 0;
        if (py < 0) py = 0;
        if(px+(int64_t)window_w[id]>(int64_t)fb->width) px=(int64_t)fb->width-(int64_t)window_w[id];
        if(py+27>(int64_t)fb->height-30) py=(int64_t)fb->height-57;
        window_x[id]=(uint64_t)px; window_y[id]=(uint64_t)py;
    }

    if (clicked) {
        serial_write("CarsonWM input: left click detected\n");
        handle_mouse_click();
        serial_write("CarsonWM input: click handler returned\n");
    }
    if (moved || clicked) {
        serial_write("CarsonWM input: desktop redraw starting\n");
        draw_desktop();
        serial_write("CarsonWM input: desktop redraw returned\n");
    }
}

static void framebuffer_init(void)
{
    struct limine_framebuffer_response *response = framebuffer_request.response;
    if (!response || !response->framebuffer_count || !response->framebuffers ||
        !response->framebuffers[0]) {
        serial_write("Framebuffer: unavailable\n");
        return;
    }

    fb = response->framebuffers[0];
    if (!fb->address || !fb->width || !fb->height ||
        (fb->bpp != 24 && fb->bpp != 32) || fb->memory_model != 1) {
        fb = 0;
        serial_write("Framebuffer: unsupported format\n");
        return;
    }
    backbuffer_enabled = fb->width <= BACKBUFFER_MAX_WIDTH &&
                         fb->height <= BACKBUFFER_MAX_HEIGHT;
    if (backbuffer_enabled)
        serial_write("Framebuffer: initialized (backbuffer enabled)\n");
    else
        serial_write("Framebuffer: initialized (direct-render fallback)\n");
}

__attribute__((noreturn))
void kernel_main(void)
{
    arch_disable_interrupts();
    serial_init();
    serial_write("\nCarsonOS Hybrid\n");
    serial_write("Boot status: kernel entry reached\n");
    framebuffer_init();
    boot_screen_draw();
    carson_init_begin(boot_log);
    carson_init_stage("Loading CPU exception manager");
    idt_init();
    serial_write("IDT: 32 exception gates installed\n");
    carson_init_stage("Loading memory manager");
    memory_init();
    carson_init_report("memory manager", 1);
    serial_write("Memory map: usable bytes=");
    serial_write_u64(memory_usable_bytes());
    serial_write("\nMemory map: regions=");
    serial_write_u64(memory_region_count());
    serial_write("\nHHDM offset=");
    serial_write_hex(memory_hhdm_offset());
    serial_write("\n");
    carson_init_stage("Loading storage manager");
    if (ata_init()) {
        serial_write("ATA: primary-master disk detected, sectors=");
        serial_write_u64(ata_sector_count());
        serial_write("\n");
        if (fs_init()) {
            serial_write("Filesystem: FAT32 mounted read-only\n");
            carson_init_report("FAT32 filesystem", 1);
        } else {
            serial_write("Filesystem: "); serial_write(fs_status()); serial_write("\n");
            carson_init_report("FAT32 filesystem", 0);
        }
        carson_init_report("ATA storage", 1);
    } else {
        serial_write("ATA: primary-master disk not detected\n");
        (void)fs_init();
        carson_init_report("ATA storage", 0);
        carson_init_report("FAT32 filesystem", 0);
    }
    carson_init_stage("Discovering PCI devices and network adapters");
    struct pci_device_info netdev;
    if (pci_find_e1000(&netdev)) {
        serial_write("PCI: Intel 82540EM detected at ");
        serial_write_u64(netdev.bus); serial_write(":");
        serial_write_u64(netdev.device); serial_write(".");
        serial_write_u64(netdev.function);
        serial_write("\nPCI: E1000 BAR0=");
        serial_write_hex(netdev.bar0);
        serial_write(" BAR1=");
        serial_write_hex(netdev.bar1);
        serial_write("\n");
        carson_init_report("PCI device discovery", 1);
        if (e1000_init(&netdev)) {
            serial_write("E1000: driver initialized; RX/TX descriptor rings configured\n");
            serial_write(e1000_link_up() ? "E1000: physical link is UP\n" :
                                           "E1000: initialized; physical link is DOWN\n");
            carson_init_report("E1000 networking", 1);
        } else {
            serial_write("E1000: initialization failed at stage ");
            serial_write_u64((uint64_t)e1000_failure_stage());
            serial_write("\n");
            carson_init_report("E1000 networking", 0);
        }
    } else {
        serial_write("PCI: Intel 82540EM not found\n");
        carson_init_report("PCI device discovery", 1);
        carson_init_report("E1000 networking", 0);
    }
    carson_init_stage("Loading display manager");
    carson_init_report("framebuffer display", fb != 0);
    if (fb) {
        focused_window = 0;
        carson_init_stage("Loading input managers");
        keyboard_init();
        mouse_init();
        carson_init_report("PS/2 keyboard", keyboard_ready);
        carson_init_report("PS/2 mouse", mouse_ready);
        serial_write("CarsonWM diagnostic: input initialization returned\n");
        carson_init_stage("Loading CarsonWM desktop");
        draw_desktop();
        serial_write("CarsonWM: desktop ready\n");
        carson_init_report("CarsonWM desktop", 1);
        carson_init_stage("Starting CarsonShell");
        serial_write("CarsonShell: ready\n");
        carson_init_report("CarsonShell command handler", 1);
    } else {
        carson_init_report("PS/2 keyboard", 0);
        carson_init_report("PS/2 mouse", 0);
        carson_init_report("CarsonWM desktop", 0);
        carson_init_report("CarsonShell command handler", 0);
    }
    carson_init_finish();
    for (;;) {
        e1000_poll();
        mouse_poll();
        keyboard_poll();
        __asm__ volatile ("pause");
    }
}