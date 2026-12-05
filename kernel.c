#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VGA_WIDTH  80
#define VGA_HEIGHT 25

uint16_t* const VGA_MEMORY = (uint16_t*)0xB8000;
size_t terminal_row = 0;
size_t terminal_column = 0;
uint8_t terminal_color = 0x0F;

extern void mirage_boot_entry(void);
extern bool mirage_handle_command(const char* cmd);
extern void mirage_trigger_panic(const char* reason);
extern bool mirage_is_kernel_c_missing(void);
void terminal_write(const char* data);
void terminal_write_color(const char* data, uint8_t attr);
void terminal_clear(uint8_t attr);

void run_doom_mirage(void) {
    terminal_write("DOOM disabled in this build.\n");
}

static inline uint8_t k_inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void k_outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static int k_strcmp(const char* a, const char* b) {
    while (*a && (*a == *b)) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}

static uint16_t vga_entry(unsigned char ch, uint8_t attr) {
    return (uint16_t)ch | ((uint16_t)attr << 8);
}

static void terminal_scroll(void) {
    for (size_t y = 0; y < VGA_HEIGHT - 1; y++) {
        for (size_t x = 0; x < VGA_WIDTH; x++) {
            VGA_MEMORY[y * VGA_WIDTH + x] = VGA_MEMORY[(y + 1) * VGA_WIDTH + x];
        }
    }
    for (size_t x = 0; x < VGA_WIDTH; x++) {
        VGA_MEMORY[(VGA_HEIGHT - 1) * VGA_WIDTH + x] = vga_entry(' ', terminal_color);
    }
    terminal_row = VGA_HEIGHT - 1;
    terminal_column = 0;
}

void terminal_clear(uint8_t attr) {
    terminal_color = attr;
    for (size_t y = 0; y < VGA_HEIGHT; y++) {
        for (size_t x = 0; x < VGA_WIDTH; x++) {
            VGA_MEMORY[y * VGA_WIDTH + x] = vga_entry(' ', terminal_color);
        }
    }
    terminal_row = 0;
    terminal_column = 0;
}

static void terminal_putchar_attr(char c, uint8_t attr) {
    if (c == '\n') {
        terminal_column = 0;
        if (++terminal_row >= VGA_HEIGHT) terminal_scroll();
        return;
    }
    if (c == '\r') {
        terminal_column = 0;
        return;
    }
    if (c == '\b') {
        if (terminal_column > 0) {
            terminal_column--;
            VGA_MEMORY[terminal_row * VGA_WIDTH + terminal_column] = vga_entry(' ', terminal_color);
        } else if (terminal_row > 0) {
            terminal_row--;
            terminal_column = VGA_WIDTH - 1;
            VGA_MEMORY[terminal_row * VGA_WIDTH + terminal_column] = vga_entry(' ', terminal_color);
        }
        return;
    }
    if (c == '\t') {
        size_t next = (terminal_column + 4) & ~3u;
        while (terminal_column < next && terminal_column < VGA_WIDTH) {
            terminal_putchar_attr(' ', attr);
        }
        return;
    }
    VGA_MEMORY[terminal_row * VGA_WIDTH + terminal_column] = vga_entry((unsigned char)c, attr);
    if (++terminal_column >= VGA_WIDTH) {
        terminal_column = 0;
        if (++terminal_row >= VGA_HEIGHT) terminal_scroll();
    }
}

void terminal_putchar(char c) {
    terminal_putchar_attr(c, terminal_color);
}

void terminal_write(const char* data) {
    if (!data) return;
    for (size_t i = 0; data[i] != '\0'; i++) terminal_putchar_attr(data[i], terminal_color);
}

void terminal_write_color(const char* data, uint8_t attr) {
    if (!data) return;
    for (size_t i = 0; data[i] != '\0'; i++) terminal_putchar_attr(data[i], attr);
}

static uint8_t kbd_read_scancode(void) {
    while ((k_inb(0x64) & 0x01) == 0) {
        __asm__ volatile ("pause");
    }
    return k_inb(0x60);
}

static char kbd_scancode_to_ascii(uint8_t sc, bool shift) {
    static const char normal_map[128] = {
        0,  27, '1','2','3','4','5','6','7','8','9','0','-','=','\b','\t',
        'q','w','e','r','t','y','u','i','o','p','[',']','\n', 0,  'a','s',
        'd','f','g','h','j','k','l',';','\'','`', 0,  '\\','z','x','c','v',
        'b','n','m',',','.','/', 0,  '*', 0,  ' ', 0,   0,  0,  0,  0,  0,
        0,  0,  0,  0,  0,  0,  0,  '7','8','9','-','4','5','6','+','1',
        '2','3','0','.', 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
        0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
        0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0
    };
    static const char shift_map[128] = {
        0,  27, '!','@','#','$','%','^','&','*','(',')','_','+','\b','\t',
        'Q','W','E','R','T','Y','U','I','O','P','{','}','\n', 0,  'A','S',
        'D','F','G','H','J','K','L',':','"','~', 0,  '|','Z','X','C','V',
        'B','N','M','<','>','?', 0,  '*', 0,  ' ', 0,   0,  0,  0,  0,  0,
        0,  0,  0,  0,  0,  0,  0,  '7','8','9','-','4','5','6','+','1',
        '2','3','0','.', 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
        0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
        0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0
    };
    if (sc & 0x80) return 0;
    return shift ? shift_map[sc] : normal_map[sc];
}

static void read_line(char* out, size_t max_len) {
    size_t pos = 0;
    bool shift = false;
    while (1) {
        uint8_t sc = kbd_read_scancode();
        if (sc == 0x2A || sc == 0x36) { shift = true; continue; }
        if (sc == 0xAA || sc == 0xB6) { shift = false; continue; }
        if (sc & 0x80) continue;
        if (sc == 0x1C) { out[pos] = '\0'; terminal_putchar('\n'); return; }
        if (sc == 0x0E) {
            if (pos > 0) { pos--; terminal_write("\b \b"); }
            continue;
        }
        char ch = kbd_scancode_to_ascii(sc, shift);
        if (ch != 0 && pos + 1 < max_len) {
            out[pos++] = ch;
            terminal_putchar(ch);
        }
    }
}

static void shell_execute(char* cmd) {
    while (*cmd == ' ') cmd++;
    if (*cmd == '\0') return;
    if (k_strcmp(cmd, "clear") == 0) { terminal_clear(0x0F); return; }
    if (k_strcmp(cmd, "doom") == 0) { run_doom_mirage(); return; }
    if (k_strcmp(cmd, "reboot") == 0) {
        terminal_write("Rebooting Darnux-Kernel...\n");
        k_outb(0x64, 0xFE);
        while (1) { __asm__ volatile ("hlt"); }
    }
    if (mirage_handle_command(cmd)) {
        if (mirage_is_kernel_c_missing()) {
            mirage_trigger_panic("kernel.c was deleted from the VM filesystem");
        }
        return;
    }
    if (k_strcmp(cmd, "help") == 0) {
        terminal_write(
            "Core commands:\n"
            "  help   - show core commands\n"
            "  clear  - clear screen\n"
            "  doom   - launch DOOM engine status\n"
            "  reboot - reset system via 8042\n"
        );
        return;
    }
    terminal_write("Unknown command: ");
    terminal_write(cmd);
    terminal_write("\n");
}

void kernel_main(void) {
    terminal_clear(0x0F);
    mirage_boot_entry();
    if (mirage_is_kernel_c_missing()) {
        mirage_trigger_panic("kernel.c was deleted from the VM filesystem");
    }
    terminal_write("Darnux-Kernel Shell Ready.\n");
    char line[128];
    while (1) {
        terminal_write("mirage> ");
        read_line(line, sizeof(line));
        shell_execute(line);
    }
}