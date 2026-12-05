#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BLUE_FG   0x09
#define BLUE_BOX  0x1F
#define GREEN_FG  0x0A
#define YELLOW_FG 0x0E
#define RED_FG    0x0C
#define RED_BG    0x4F
#define CYAN_FG   0x0B

extern uint16_t* const VGA_MEMORY;
extern size_t terminal_row;
extern size_t terminal_column;
extern uint8_t terminal_color;

extern void terminal_write(const char* data);
extern void terminal_write_color(const char* data, uint8_t attr);
extern void run_doom_mirage(void);

static inline uint8_t mf_inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void mf_outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint16_t mf_inw(uint16_t port) {
    uint16_t ret;
    __asm__ volatile ("inw %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void mf_outw(uint16_t port, uint16_t val) {
    __asm__ volatile ("outw %0, %1" : : "a"(val), "Nd"(port));
}

static int mf_strlen(const char* s) {
    int n = 0;
    while (s && s[n]) n++;
    return n;
}

static int mf_strcmp(const char* a, const char* b) {
    while (*a && (*a == *b)) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}

static int mf_strncmp(const char* a, const char* b, int n) {
    for (int i = 0; i < n; i++) {
        if (a[i] != b[i] || !a[i]) return (unsigned char)a[i] - (unsigned char)b[i];
    }
    return 0;
}

static void mf_strcpy(char* dst, const char* src) {
    while ((*dst++ = *src++) != '\0') {}
}

static bool mf_contains_sub(const char* hay, const char* needle) {
    int nlen = mf_strlen(needle);
    if (nlen == 0) return true;
    for (int i = 0; hay[i] != '\0'; i++) {
        if (mf_strncmp(hay + i, needle, nlen) == 0) return true;
    }
    return false;
}

static void mf_clear_vga(uint8_t attr) {
    for (size_t i = 0; i < 80 * 25; i++) {
        VGA_MEMORY[i] = (uint16_t)' ' | (uint16_t)(attr << 8);
    }
    terminal_row = 0;
    terminal_column = 0;
    terminal_color = attr;
}

static void mf_put_at(int row, int col, const char* s, uint8_t attr) {
    if (row < 0 || row >= 25) return;
    for (int i = 0; s[i] && (col + i) < 80; i++) {
        if (col + i >= 0) {
            VGA_MEMORY[row * 80 + (col + i)] = (uint16_t)(unsigned char)s[i] | (uint16_t)(attr << 8);
        }
    }
}

static void mf_sleep_ms(uint32_t ms) {
    uint32_t count = (ms * 1193U);
    if (count > 65535U) {
        uint32_t chunks = ms / 45U;
        uint32_t rem = ms % 45U;
        for (uint32_t i = 0; i < chunks; i++) mf_sleep_ms(45U);
        if (rem > 0) mf_sleep_ms(rem);
        return;
    }
    if (count == 0) count = 1193U;
    mf_outb(0x61, (mf_inb(0x61) & 0xFD) | 0x01);
    mf_outb(0x43, 0xB0);
    mf_outb(0x42, (uint8_t)(count & 0xFF));
    mf_outb(0x42, (uint8_t)((count >> 8) & 0xFF));
    while ((mf_inb(0x61) & 0x20) == 0) {
        __asm__ volatile ("pause");
    }
}

static void mf_play_tone(uint32_t freq_hz, uint32_t duration_ms) {
    if (freq_hz == 0) {
        mf_sleep_ms(duration_ms);
        return;
    }
    uint32_t divisor = 1193182U / freq_hz;
    if (divisor == 0) divisor = 1U;
    if (divisor > 65535U) divisor = 65535U;

    mf_outb(0x43, 0xB6);
    mf_outb(0x42, (uint8_t)(divisor & 0xFF));
    mf_outb(0x42, (uint8_t)((divisor >> 8) & 0xFF));
    uint8_t spk = mf_inb(0x61);
    if ((spk & 0x03) != 0x03) {
        mf_outb(0x61, spk | 0x03);
    }
    mf_sleep_ms(duration_ms);
    mf_outb(0x61, mf_inb(0x61) & 0xFC);
}

static void mf_play_boot_chime(void) {
    mf_play_tone(523U, 80U);
    mf_play_tone(659U, 80U);
    mf_play_tone(784U, 100U);
    mf_play_tone(1046U, 140U);
}

static uint8_t mf_poll_scancode_blocking(void) {
    while ((mf_inb(0x64) & 0x01) == 0) {
        __asm__ volatile ("pause");
    }
    return mf_inb(0x60);
}

static uint8_t mf_poll_scancode_nonblocking(void) {
    if ((mf_inb(0x64) & 0x01) == 0) return 0;
    return mf_inb(0x60);
}

static char mf_scancode_to_ascii(uint8_t sc) {
    static const char map[128] = {
        0,  27, '1','2','3','4','5','6','7','8','9','0','-','=','\b','\t',
        'q','w','e','r','t','y','u','i','o','p','[',']','\n', 0,  'a','s',
        'd','f','g','h','j','k','l',';','\'','`', 0,  '\\','z','x','c','v',
        'b','n','m',',','.','/', 0,  '*', 0,  ' ', 0,   0,  0,  0,  0,  0,
        0,  0,  0,  0,  0,  0,  0,  '7','8','9','-','4','5','6','+','1',
        '2','3','0','.', 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
        0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
        0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0
    };
    if (sc & 0x80) return 0;
    return map[sc];
}

static char mf_read_line_char(const char* prompt, char default_ch) {
    terminal_write(prompt);
    while (1) {
        uint8_t sc = mf_poll_scancode_blocking();
        if (sc & 0x80) continue;
        if (sc == 0x1C) {
            terminal_write("\n");
            return default_ch;
        }
        char ch = mf_scancode_to_ascii(sc);
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + ('a' - 'A'));
        if (ch >= 32 && ch < 127) {
            char out[2] = { ch, '\0' };
            terminal_write(out);
            while (1) {
                uint8_t sc2 = mf_poll_scancode_blocking();
                if (sc2 & 0x80) continue;
                if (sc2 == 0x1C) {
                    terminal_write("\n");
                    return ch;
                }
                if (sc2 == 0x0E) {
                    terminal_write("\b \b");
                    break;
                }
            }
        }
    }
}

static uint32_t mf_rng_state = 0x13579BDFU;
static uint32_t mf_next_rand(void) {
    mf_rng_state ^= mf_rng_state << 13;
    mf_rng_state ^= mf_rng_state >> 17;
    mf_rng_state ^= mf_rng_state << 5;
    return mf_rng_state;
}

static int32_t mf_sin128(int deg) {
    static const int8_t s[36] = {
          0,  22,  44,  64,  82,  98, 111, 120, 126, 128, 126, 120,
        111,  98,  82,  64,  44,  22,   0, -22, -44, -64, -82, -98,
       -111,-120,-126,-128,-126,-120,-111, -98, -82, -64, -44, -22
    };
    int m = deg % 360;
    if (m < 0) m += 360;
    return (int32_t)s[(m / 10) % 36];
}

static int32_t mf_cos128(int deg) {
    return mf_sin128(deg + 90);
}

static bool ata_identify_drive(uint8_t drive_sel, char model_out[41], uint32_t* sectors_out) {
    mf_outb(0x1F6, drive_sel);
    mf_outb(0x1F2, 0);
    mf_outb(0x1F3, 0);
    mf_outb(0x1F4, 0);
    mf_outb(0x1F5, 0);
    mf_outb(0x1F7, 0xEC);

    uint8_t status = mf_inb(0x1F7);
    if (status == 0 || status == 0xFF) return false;

    int timeout = 100000;
    while ((mf_inb(0x1F7) & 0x80) && --timeout > 0) {}
    if (timeout <= 0) return false;

    if (mf_inb(0x1F4) != 0 || mf_inb(0x1F5) != 0) return false;

    timeout = 100000;
    while (!(mf_inb(0x1F7) & 0x08) && --timeout > 0) {
        if (mf_inb(0x1F7) & 0x01) return false;
    }
    if (timeout <= 0) return false;

    uint16_t id[256];
    for (int i = 0; i < 256; i++) id[i] = mf_inw(0x1F0);

    int k = 0;
    for (int i = 27; i < 47; i++) {
        model_out[k++] = (char)((id[i] >> 8) & 0xFF);
        model_out[k++] = (char)(id[i] & 0xFF);
    }
    model_out[40] = '\0';
    while (k > 0 && (model_out[k - 1] == ' ' || model_out[k - 1] == '\0')) {
        model_out[--k] = '\0';
    }

    *sectors_out = ((uint32_t)id[61] << 16) | (uint32_t)id[60];
    if (*sectors_out == 0) *sectors_out = 65536U;
    return true;
}

static bool ata_identify_primary_master(char model_out[41], uint32_t* sectors_out) {
    return ata_identify_drive(0xA0U, model_out, sectors_out);
}

static bool ata_write_sector_lba28_drive(uint8_t drive_head_bits, uint32_t lba, const uint8_t buf[512]) {
    mf_outb(0x1F6, (uint8_t)(drive_head_bits | ((lba >> 24) & 0x0F)));
    mf_outb(0x1F2, 1);
    mf_outb(0x1F3, (uint8_t)(lba & 0xFF));
    mf_outb(0x1F4, (uint8_t)((lba >> 8) & 0xFF));
    mf_outb(0x1F5, (uint8_t)((lba >> 16) & 0xFF));
    mf_outb(0x1F7, 0x30);

    int timeout = 100000;
    while ((mf_inb(0x1F7) & 0x80) && --timeout > 0) {}
    if (timeout <= 0) return false;

    timeout = 100000;
    while (!(mf_inb(0x1F7) & 0x08) && --timeout > 0) {
        if (mf_inb(0x1F7) & 0x01) return false;
    }
    if (timeout <= 0) return false;

    const uint16_t* w = (const uint16_t*)buf;
    for (int i = 0; i < 256; i++) mf_outw(0x1F0, w[i]);
    mf_outb(0x1F7, 0xE7);
    return true;
}

static bool ata_read_sector_lba28_drive(uint8_t drive_head_bits, uint32_t lba, uint8_t buf[512]) {
    mf_outb(0x1F6, (uint8_t)(drive_head_bits | ((lba >> 24) & 0x0F)));
    mf_outb(0x1F2, 1);
    mf_outb(0x1F3, (uint8_t)(lba & 0xFF));
    mf_outb(0x1F4, (uint8_t)((lba >> 8) & 0xFF));
    mf_outb(0x1F5, (uint8_t)((lba >> 16) & 0xFF));
    mf_outb(0x1F7, 0x20);

    int timeout = 100000;
    while ((mf_inb(0x1F7) & 0x80) && --timeout > 0) {}
    if (timeout <= 0) return false;

    timeout = 100000;
    while (!(mf_inb(0x1F7) & 0x08) && --timeout > 0) {
        if (mf_inb(0x1F7) & 0x01) return false;
    }
    if (timeout <= 0) return false;

    uint16_t* w = (uint16_t*)buf;
    for (int i = 0; i < 256; i++) w[i] = mf_inw(0x1F0);
    return true;
}

static bool ata_write_sector_lba28(uint32_t lba, const uint8_t buf[512]) {
    return ata_write_sector_lba28_drive(0xE0U, lba, buf);
}

static bool ata_read_sector_lba28(uint32_t lba, uint8_t buf[512]) {
    return ata_read_sector_lba28_drive(0xE0U, lba, buf);
}

static char boot_device[32] = "hda (ATA LBA28 / APFS)";

static char sys_kernel_c[1024] =
    "/* Darnux-Kernel kernel.c */\n"
    "void kernel_main(void) {\n"
    "    mirage_boot_entry();\n"
    "    mirage_shell_loop();\n"
    "}\n";

static char sys_boot_s[1024] =
    "; Darnux-Kernel boot.s (Darwin VerBOOT entry)\n"
    "BOOT_DEVICE: hda (ATA LBA28 / APFS)\n"
    "global _start\n"
    "extern kernel_main\n"
    "_start:\n"
    "    mov esp, stack_top\n"
    "    call kernel_main\n"
    "    hlt\n";

static char sys_linker_ld[1024] =
    "/* Darnux-Kernel linker.ld */\n"
    "ENTRY(_start)\n"
    "SECTIONS {\n"
    "    . = 0x00100000;\n"
    "    .text : { *(.text) }\n"
    "    .rodata : { *(.rodata) }\n"
    "    .data : { *(.data) }\n"
    "    .bss : { *(.bss) }\n"
    "}\n";

typedef struct {
    const char* name;
    const char* kind;
    const char* category;
    bool installed;
    bool is_doom;
} COCOA_APP;

static COCOA_APP cocoa_apps[] = {
    { "doom",           "Game",   "FPS",      false, true  },
    { "freedoom",       "Game",   "FPS",      false, true  },
    { "mines",          "Game",   "Puzzle",   false, false },
    { "snake",          "Game",   "Arcade",   false, false },
    { "invaders",       "Game",   "Arcade",   false, false },
    { "tetris",         "Game",   "Puzzle",   false, false },
    { "pong",           "Game",   "Arcade",   false, false },
    { "asteroids",      "Game",   "Arcade",   false, false },
    { "flappy",         "Game",   "Arcade",   false, false },
    { "mario",          "Game",   "Platform", false, false },
    { "smb",            "Game",   "Platform", false, false },
    { "supermariobros", "Game",   "Platform", false, false },
    { "codearom",       "Game",   "Code/Sim", false, false },
    { "minecraft",      "Game",   "Sandbox",  false, false },
    { "breakout",       "Game",   "Arcade",   false, false },
    { "galaga",         "Game",   "Arcade",   false, false },
    { "cube3d",         "Game",   "3D GUI",   false, false },
    { "frogger",        "Game",   "Arcade",   false, false },
    { "doodle",         "Game",   "Platform", false, false },
    { "highway",        "Game",   "Racing",   false, false },
    { "simon",          "Game",   "Memory",   false, false },
    { "writer",         "Office", "Docs",     false, false },
    { "calc",           "Office", "Sheets",   false, false },
    { "slides",         "Office", "Present",  false, false },
    { "notes",          "Office", "Memo",     false, false }
};
#define COCOA_APP_COUNT (sizeof(cocoa_apps) / sizeof(cocoa_apps[0]))

static bool apfs_formatted_flag = false;
static uint32_t cmd_counter = 0;
static char last_cmd[128] = "none";

static void print_uint(uint32_t v) {
    char buf[16];
    int i = 0;
    if (v == 0) {
        terminal_write("0");
        return;
    }
    while (v > 0 && i < 15) {
        buf[i++] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    while (i > 0) {
        char ch[2] = { buf[--i], '\0' };
        terminal_write(ch);
    }
}

static void draw_num_at(int row, int col, int val, uint8_t attr) {
    char buf[16];
    int p = 0;
    int tmp = val < 0 ? 0 : val;
    if (tmp == 0) buf[p++] = '0';
    while (tmp > 0 && p < 14) {
        buf[p++] = (char)('0' + (tmp % 10));
        tmp /= 10;
    }
    for (int i = 0; i < p; i++) {
        char one[2] = { buf[p - 1 - i], '\0' };
        mf_put_at(row, col + i, one, attr);
    }
}

bool mirage_is_kernel_c_missing(void) {
    return sys_kernel_c[0] == '\0';
}

void mirage_trigger_panic(const char* reason) {
    mf_play_tone(180U, 180U);
    mf_play_tone(140U, 220U);
    mf_clear_vga(RED_BG);

    mf_put_at(1, 2, "  ____    _    _   _ ___ ____   ____    _    _   _ ___ ____  ", RED_BG);
    mf_put_at(2, 2, " |  _ \\  / \\  | \\ | |_ _/ ___| |  _ \\  / \\  | \\ | |_ _/ ___| ", RED_BG);
    mf_put_at(3, 2, " | |_) |/ _ \\ |  \\| || | |     | |_) |/ _ \\ |  \\| || | |     ", RED_BG);
    mf_put_at(4, 2, " |  __// ___ \\| |\\  || | |___  |  __// ___ \\| |\\  || | |___  ", RED_BG);
    mf_put_at(5, 2, " |_|  /_/   \\_\\_| \\_|___\\____| |_|  /_/   \\_\\_| \\_|___\\____| ", RED_BG);

    mf_put_at(7, 2, "============================================================================", RED_BG);
    mf_put_at(9, 2, "DARNUX-KERNEL HALTED WITH UNRECOVERABLE KERNEL PANIC", RED_BG);
    mf_put_at(11, 2, "REASON:", RED_BG);
    mf_put_at(11, 10, (reason && reason[0]) ? reason : "Manual kernel panic requested", RED_BG);
    mf_put_at(13, 2, "CPU: i386 | VGA: 0xB8000 | Execution halted safely.", RED_BG);
    mf_put_at(15, 2, "Reset or power off the VM to restart Darnux-Kernel.", RED_BG);

    while (1) {
        __asm__ volatile ("hlt");
    }
}

static void print_etched_shell_banner(void) {
    terminal_write_color(
        "================================================================================\n"
        "  ____                   _         _  __                    _   [SHELL ACTIVE]\n"
        " |  _ \\  __ _ _ __ _ __ | | ___   | |/ /___ _ __ _ __   ___| |  Darwin VerBOOT\n"
        " | | | |/ _` | '__| '_ \\| |/ _ \\  | ' // _ \\ '__| '_ \\ / _ \\ |  Cocoa Store\n"
        " | |_| | (_| | |  | | | | | (_) | | . \\  __/ |  | | | |  __/ |\n"
        " |____/ \\__,_|_|  |_| |_|_|\\___/  |_|\\_\\___|_|  |_| |_|\\___|_|\n"
        "================================================================================\n",
        BLUE_FG
    );
}

static void print_ascii_logo(const char* which) {
    if (which && mf_strcmp(which, "cocoa") == 0) {
        terminal_write_color(
            "   ( (       COCOA STORE\n"
            "    ) )      -----------\n"
            "  ........   Games + Office Apps\n"
            "  |      |]\n"
            "  \\      /\n"
            "   `----'\n",
            BLUE_FG
        );
        return;
    }
    print_etched_shell_banner();
}

static void cmd_darnux_news(void) {
    terminal_write(
        "=== DARNUX-KERNEL NEWS (MirageOSD -> Darnux) ===\n"
        "  [1] Darwin VerBOOT menu + 15s fast verbose boot + boot chime.\n"
        "  [2] VGA GUI games: mario, smb, supermariobros, codearom, minecraft, breakout, galaga, flappy, snake, pong, mines, invaders, tetris, asteroids, cube3d, frogger, doodle, highway, simon ('run <app>').\n"
        "  [3] Blue ASCII logos & fastfetch popup on shell entry.\n"
        "  [4] Edit files/boot devices with 'edit kernel.c', 'edit boot.s', 'edit linker.ld'.\n"
    );
}

static void cmd_fastfetch(void) {
    char model[41];
    uint32_t sectors = 0;
    bool has_hda = ata_identify_primary_master(model, &sectors);

    uint8_t probe[512];
    bool disk_has_apfs = has_hda && ata_read_sector_lba28(2048U, probe) &&
                         probe[0] == 'N' && probe[1] == 'X' && probe[2] == 'S' && probe[3] == 'B';

    int installed_count = 0;
    for (size_t i = 0; i < COCOA_APP_COUNT; i++) {
        if (cocoa_apps[i].installed) installed_count++;
    }

    terminal_write_color(
        "  ____                   _         _  __                    _ \n"
        " |  _ \\  __ _ _ __ _ __ | | ___   | |/ /___ _ __ _ __   ___| |\n"
        " | | | |/ _` | '__| '_ \\| |/ _ \\  | ' // _ \\ '__| '_ \\ / _ \\ |\n"
        " | |_| | (_| | |  | | | | | (_) | | . \\  __/ |  | | | |  __/ |\n"
        " |____/ \\__,_|_|  |_| |_|_|\\___/  |_|\\_\\___|_|  |_| |_|\\___|_|\n",
        BLUE_FG
    );
    terminal_write("root@Darnux-Kernel | OS: Darnux-Kernel (i386) | Boot Dev: ");
    terminal_write(boot_device);
    terminal_write("\nDisplay: VGA 80x25 (0xB8000) | Disk (hda): ");
    if (has_hda) {
        terminal_write(model[0] ? model : "ATA DISK");
        terminal_write(" (");
        print_uint(sectors);
        terminal_write(" sec)\n");
    } else {
        terminal_write("none\n");
    }
    terminal_write("FS Format: ");
    terminal_write((apfs_formatted_flag || disk_has_apfs) ? "APFS (formatted)" : "APFS (unformatted)");
    terminal_write(" | Cocoa Apps: ");
    print_uint((uint32_t)installed_count);
    terminal_write(" installed\n");
}

void mirage_verbose_boot_10s(void) {
    static const char* logs[] = {
        "[  0.04] bios: e820 memory map scanned; conventional + extended RAM OK",
        "[  0.18] acpi: RSDP signature checked; legacy PIC mode selected for i386",
        "[  0.32] gdt: flat 32-bit code/data descriptors loaded at linear 0x00100000",
        "[  0.46] idt: exception & IRQ stubs mapped (0x00..0x2F)",
        "[  0.60] pic: 8259A master/slave interrupt controllers remapped cleanly",
        "[  0.74] pit: channel 0 & channel 2 timers calibrated at 1193182 Hz",
        "[  0.88] kbd: i8042 PS/2 controller initialized; scancode translation ready",
        "[  1.02] vga: 80x25 text framebuffer mapped at 0xB8000 (16-color attributes)",
        "[  1.16] pci: scanning bus 0x00 devices (host bridge, ISA, PIIX3 IDE)",
        "[  1.30] ata0: probing primary master channel (ports 0x1F0..0x1F7)",
        "[  1.44] ata0: IDENTIFY sector parsed; LBA28 block addressing enabled",
        "[  1.58] ata1: probing secondary master/slave channels",
        "[  1.72] part: checking partition layout (part1 slot LBA 2048..16383)",
        "[  1.86] apfs: inspecting container superblock magic 'NXSB' at LBA 2048",
        "[  2.00] apfs: volume journal & snapshot tree state verified",
        "[  2.14] mm: static kernel arena initialized; stack guard verified",
        "[  2.28] cocoa: loading Cocoa App Store index (mario, flappy, cube3d, frogger, doodle, highway, simon)",
        "[  2.42] cocoa: registering pkginstall zed cocoa <app> & run <app> hooks",
        "[  2.56] doom: DOOM subsystem stubbed cleanly for lightweight Darnux build",
        "[  2.70] vfs: mounting file buffers for kernel.c, boot.s, linker.ld",
        "[  2.84] edit: line editor & append/writefile/clearfile/replace hooks ready",
        "[  2.98] news: Darnux-Kernel news feed ('darnux?news') indexed",
        "[  3.12] fetch: fastfetch hardware/disk/APFS collector armed",
        "[  3.26] sched: cooperative shell scheduler ready on primary CPU",
        "[  3.40] blk: LBA28 sector read/write verification passed",
        "[  3.54] dev: virtual TTY / VGA console device registered",
        "[  3.68] verboot: Darwin VerBOOT handoff state recorded"
    };
    const int log_count = (int)(sizeof(logs) / sizeof(logs[0]));

    mf_clear_vga(0x0F);
    print_etched_shell_banner();
    terminal_write("=== DARNUX-KERNEL VERBOSE BOOT (15s FAST STREAM) ===\n");

    const int total_lines = 330;
    for (int i = 0; i < total_lines; i++) {
        terminal_write(logs[i % log_count]);
        terminal_write(" [line=");
        print_uint((uint32_t)(i + 1));
        terminal_write("/330]\n");
        mf_sleep_ms(45U);
    }

    terminal_write("[ 15.00] verbose boot complete. opening Darnux shell...\n");
    mf_sleep_ms(180U);
    mf_clear_vga(0x0F);
}

int mirage_grub_menu(void) {
    int selected = 0;
    const int entries = 4;

    while (1) {
        mf_clear_vga(0x07);
        mf_put_at(1, 2, "Darwin VerBOOT  (Darnux-Kernel Boot Loader)", BLUE_FG);
        mf_put_at(3, 4, "+----------------------------------------------------------------------+", BLUE_FG);
        for (int r = 4; r <= 13; r++) {
            mf_put_at(r, 4, "|                                                                      |", 0x07);
        }
        mf_put_at(14, 4, "+----------------------------------------------------------------------+", BLUE_FG);

        const char* labels[4] = {
            "Darnux-Kernel (15s Fast Verbose Boot + Shell)",
            "Darnux-Kernel (Quick Boot Directly to Shell)",
            "Cocoa App Store (Browse Mario, Flappy, Frogger, Doodle, Highway, Simon)",
            "Friendly Darnux Disk & Kernel Setup Wizard"
        };

        for (int i = 0; i < entries; i++) {
            uint8_t attr = (i == selected) ? BLUE_BOX : 0x0F;
            mf_put_at(5 + i * 2, 6, (i == selected) ? "-> " : "   ", attr);
            mf_put_at(5 + i * 2, 9, labels[i], attr);
        }

        mf_put_at(16, 4, "Use Up/Down (or W/S) to pick an option, Enter to continue.", 0x0F);

        uint8_t sc = mf_poll_scancode_blocking();
        if (sc & 0x80) continue;
        if (sc == 0x48 || sc == 0x11) {
            selected = (selected - 1 + entries) % entries;
        } else if (sc == 0x50 || sc == 0x1F) {
            selected = (selected + 1) % entries;
        } else if (sc == 0x1C || sc == 0x39) {
            mf_clear_vga(0x0F);
            return selected;
        }
    }
}

/* ================= PLAYABLE VGA GUI GAMES ================= */

static void draw_game_frame(const char* title, const char* controls_line) {
    mf_clear_vga(0x0F);
    mf_put_at(0, 0, "================================================================================", BLUE_FG);
    mf_put_at(1, 2, title, BLUE_FG);
    mf_put_at(2, 0, "================================================================================", BLUE_FG);
    mf_put_at(23, 0, "--------------------------------------------------------------------------------", BLUE_FG);
    mf_put_at(24, 2, controls_line, 0x0F);
}

static void play_flappy_gui(void) {
    int by = 12;
    int vy = 0;
    const int bx = 18;
    int pipe_x = 68;
    int gap_y = 11;
    int score = 0;

    while (1) {
        for (int k = 0; k < 14; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if (ch == ' ' || ch == 'w' || ch == 'W') {
                vy = -2;
                mf_play_tone(740U, 20U);
            }
            mf_sleep_ms(6U);
        }

        vy += 1;
        if (vy > 2) vy = 2;
        by += vy;
        if (by < 4) by = 4;

        pipe_x -= 2;
        if (pipe_x < 3) {
            pipe_x = 74;
            gap_y = 7 + (int)(mf_next_rand() % 11U);
            score += 10;
            mf_play_tone(920U, 25U);
        }

        if (by >= 22) {
            mf_play_tone(190U, 150U);
            draw_game_frame("COCOA GUI: FLAPPY DARNUX", "Press Q to return to Darnux Shell");
            mf_put_at(12, 26, "HIT GROUND! Score:", RED_FG);
            draw_num_at(12, 45, score, YELLOW_FG);
            while (1) {
                char q = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                if (q == 'q' || q == 'Q') { mf_clear_vga(0x0F); return; }
            }
        }

        if (bx >= pipe_x - 1 && bx <= pipe_x + 2) {
            if (by < gap_y - 2 || by > gap_y + 2) {
                mf_play_tone(180U, 160U);
                draw_game_frame("COCOA GUI: FLAPPY DARNUX", "Press Q to return to Darnux Shell");
                mf_put_at(12, 24, "HIT PIPE! Score:", RED_FG);
                draw_num_at(12, 41, score, YELLOW_FG);
                while (1) {
                    char q = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                    if (q == 'q' || q == 'Q') { mf_clear_vga(0x0F); return; }
                }
            }
        }

        draw_game_frame("COCOA GUI: FLAPPY DARNUX", "W / SPACE = Flap   Q = Quit");
        mf_put_at(1, 50, "Score:", YELLOW_FG);
        draw_num_at(1, 57, score, GREEN_FG);

        for (int x = 0; x < 80; x++) mf_put_at(22, x, "#", GREEN_FG);
        for (int y = 3; y <= 21; y++) {
            if (y < gap_y - 2 || y > gap_y + 2) {
                mf_put_at(y, pipe_x, "[==]", GREEN_FG);
            }
        }
        mf_put_at(by, bx, "@>", YELLOW_FG);
    }
}

static void play_mario_gui(void) {
    const int ground_y = 21;
    int px = 10;
    int py = ground_y;
    int vy = 0;
    bool on_ground = true;
    int coins = 0;
    int world_x = 0;

    int plat_x[3] = { 22, 42, 60 };
    int plat_y[3] = { 17, 14, 17 };
    int coin_x[4] = { 25, 44, 62, 70 };
    int coin_y[4] = { 15, 12, 15, 19 };
    bool coin_got[4] = { false, false, false, false };
    int enemy_x = 52;
    int enemy_y = ground_y;
    int enemy_dir = -1;

    while (1) {
        for (int k = 0; k < 14; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if ((ch == 'a' || ch == 'A') && px > 3) px -= 2;
            if ((ch == 'd' || ch == 'D') && px < 74) px += 2;
            if ((ch == 'w' || ch == 'W' || ch == ' ') && on_ground) {
                vy = -3;
                on_ground = false;
                mf_play_tone(660U, 25U);
            }
            mf_sleep_ms(6U);
        }

        int prev_y = py;
        vy += 1;
        if (vy > 2) vy = 2;
        py += vy;
        on_ground = false;

        for (int p = 0; p < 3; p++) {
            if (px + 1 >= plat_x[p] && px <= plat_x[p] + 7) {
                if (prev_y <= plat_y[p] && py >= plat_y[p] && vy >= 0) {
                    py = plat_y[p];
                    vy = 0;
                    on_ground = true;
                }
            }
        }

        if (py >= ground_y) {
            py = ground_y;
            vy = 0;
            on_ground = true;
        }

        enemy_x += enemy_dir;
        if (enemy_x < 34 || enemy_x > 72) enemy_dir = -enemy_dir;

        for (int c = 0; c < 4; c++) {
            if (!coin_got[c]) {
                int dist_x = px - coin_x[c];
                int dist_y = py - coin_y[c];
                if (dist_x >= -2 && dist_x <= 2 && dist_y >= -1 && dist_y <= 1) {
                    coin_got[c] = true;
                    coins += 10;
                    mf_play_tone(988U, 35U);
                }
            }
        }

        if (px >= enemy_x - 1 && px <= enemy_x + 1 && py >= enemy_y - 1 && py <= enemy_y + 1) {
            if (vy > 0 || prev_y < enemy_y) {
                coins += 25;
                enemy_x = 70;
                vy = -2;
                mf_play_tone(880U, 40U);
            } else {
                mf_play_tone(190U, 160U);
                draw_game_frame("COCOA GUI: SUPER DARNUX MARIO", "Press Q to return to Darnux Shell");
                mf_put_at(11, 26, "GAME OVER! Goomba got Mario. Coins:", RED_FG);
                draw_num_at(11, 61, coins, YELLOW_FG);
                while (1) {
                    char q = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                    if (q == 'q' || q == 'Q') { mf_clear_vga(0x0F); return; }
                }
            }
        }

        world_x += 1;
        if (world_x % 120 == 0) {
            for (int c = 0; c < 4; c++) coin_got[c] = false;
        }

        draw_game_frame("COCOA GUI: SUPER DARNUX MARIO", "A/D = Run   W/SPACE = Jump   Q = Quit");
        mf_put_at(1, 50, "Coins:", YELLOW_FG);
        draw_num_at(1, 57, coins, GREEN_FG);

        for (int x = 0; x < 80; x++) {
            mf_put_at(22, x, "#", BLUE_FG);
        }
        mf_put_at(6, 12, ".~.", CYAN_FG);
        mf_put_at(5, 58, ".~.", CYAN_FG);

        for (int p = 0; p < 3; p++) {
            mf_put_at(plat_y[p], plat_x[p], "[======]", YELLOW_FG);
        }
        for (int c = 0; c < 4; c++) {
            if (!coin_got[c]) mf_put_at(coin_y[c], coin_x[c], "$", YELLOW_FG);
        }

        mf_put_at(enemy_y, enemy_x, "MM", RED_FG);
        mf_put_at(py, px, "M^", RED_FG);
    }
}

static void play_smb_gui(const char* title) {
    const int ground_y = 21;
    int px = 8;
    int py = ground_y;
    int vy = 0;
    bool on_ground = true;
    int coins = 0;
    int flag_x = 73;
    int flag_y = 12;
    int koopa_x = 46;
    int koopa_y = ground_y;
    int koopa_dir = -1;
    bool q_hit[3] = { false, false, false };
    int q_x[3] = { 24, 38, 56 };
    int q_y[3] = { 16, 13, 16 };

    while (1) {
        for (int k = 0; k < 14; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if ((ch == 'a' || ch == 'A') && px > 3) px -= 2;
            if ((ch == 'd' || ch == 'D') && px < 74) px += 2;
            if ((ch == 'w' || ch == 'W' || ch == ' ') && on_ground) {
                vy = -3;
                on_ground = false;
                mf_play_tone(680U, 25U);
            }
            mf_sleep_ms(6U);
        }

        int prev_y = py;
        vy += 1;
        if (vy > 2) vy = 2;
        py += vy;
        on_ground = false;

        for (int b = 0; b < 3; b++) {
            if (px + 1 >= q_x[b] && px <= q_x[b] + 2) {
                if (prev_y <= q_y[b] && py >= q_y[b] && vy >= 0) {
                    py = q_y[b];
                    vy = 0;
                    on_ground = true;
                } else if (vy < 0 && py <= q_y[b] + 1 && prev_y >= q_y[b]) {
                    vy = 1;
                    if (!q_hit[b]) {
                        q_hit[b] = true;
                        coins += 20;
                        mf_play_tone(1046U, 35U);
                    }
                }
            }
        }

        if (py >= ground_y) {
            py = ground_y;
            vy = 0;
            on_ground = true;
        }

        koopa_x += koopa_dir;
        if (koopa_x < 30 || koopa_x > 68) koopa_dir = -koopa_dir;

        if (px >= koopa_x - 1 && px <= koopa_x + 1 && py >= koopa_y - 1 && py <= koopa_y + 1) {
            if (vy > 0 || prev_y < koopa_y) {
                coins += 30;
                koopa_x = 66;
                vy = -2;
                mf_play_tone(880U, 40U);
            } else {
                mf_play_tone(180U, 160U);
                draw_game_frame(title, "Press Q to return to Darnux Shell");
                mf_put_at(11, 25, "KOOPA TROOPA HIT! Coins:", RED_FG);
                draw_num_at(11, 51, coins, YELLOW_FG);
                while (1) {
                    char c = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                    if (c == 'q' || c == 'Q') { mf_clear_vga(0x0F); return; }
                }
            }
        }

        if (px >= flag_x - 1 && px <= flag_x + 1 && py >= flag_y) {
            coins += 100;
            mf_play_tone(523U, 70U);
            mf_play_tone(659U, 70U);
            mf_play_tone(784U, 70U);
            mf_play_tone(1046U, 120U);
            draw_game_frame(title, "Press Q to return to Darnux Shell");
            mf_put_at(11, 22, "COURSE CLEAR! GOAL POLE REACHED! Coins:", GREEN_FG);
            draw_num_at(11, 61, coins, YELLOW_FG);
            while (1) {
                char c = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                if (c == 'q' || c == 'Q') { mf_clear_vga(0x0F); return; }
            }
        }

        draw_game_frame(title, "A/D = Run   W/SPACE = Jump   Q = Quit");
        mf_put_at(1, 50, "Coins:", YELLOW_FG);
        draw_num_at(1, 57, coins, GREEN_FG);

        for (int x = 0; x < 80; x++) mf_put_at(22, x, "#", RED_FG);
        for (int y = flag_y; y <= 21; y++) mf_put_at(y, flag_x, "|", GREEN_FG);
        mf_put_at(flag_y, flag_x + 1, ">", YELLOW_FG);

        for (int b = 0; b < 3; b++) {
            mf_put_at(q_y[b], q_x[b], q_hit[b] ? "[=]" : "[?]", q_hit[b] ? BLUE_FG : YELLOW_FG);
        }
        mf_put_at(koopa_y, koopa_x, "KK", GREEN_FG);
        mf_put_at(py, px, "M^", RED_FG);
    }
}

static void play_codearom_gui(void) {
    int reg_a = 1;
    int reg_b = 2;
    int pc = 0;
    int target = 16;
    int moves = 0;

    while (1) {
        draw_game_frame("COCOA GUI: CODEAROM (LOGIC & ROM PUZZLE)", "1:A=A+B  2:B=B*2  3:SWAP  4:NEW  Q=Quit");
        mf_put_at(5, 6, "ROM-01 PROGRAM COUNTER:", CYAN_FG);
        draw_num_at(5, 31, pc, YELLOW_FG);
        mf_put_at(5, 40, "TARGET VALUE:", CYAN_FG);
        draw_num_at(5, 54, target, GREEN_FG);

        mf_put_at(8, 6, "Register A:", YELLOW_FG);
        draw_num_at(8, 18, reg_a, GREEN_FG);
        mf_put_at(10, 6, "Register B:", YELLOW_FG);
        draw_num_at(10, 18, reg_b, CYAN_FG);
        mf_put_at(12, 6, "Steps Used:", YELLOW_FG);
        draw_num_at(12, 18, moves, 0x0F);

        mf_put_at(15, 6, "Instruction Set:", BLUE_FG);
        mf_put_at(16, 8, "[1] ADD  A, B    -> A = A + B", 0x0F);
        mf_put_at(17, 8, "[2] SHL  B, 1    -> B = B * 2", 0x0F);
        mf_put_at(18, 8, "[3] XCHG A, B    -> Swap A and B", 0x0F);
        mf_put_at(19, 8, "[4] RESET ROM    -> New target puzzle", 0x0F);

        if (reg_a == target || reg_b == target) {
            mf_put_at(21, 6, "TARGET MATCHED! ROM VERIFIED! Press 4 for next or Q to exit.", GREEN_FG);
        }

        char ch = mf_scancode_to_ascii(mf_poll_scancode_blocking());
        if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
        if (ch == '1') {
            reg_a += reg_b;
            if (reg_a > 9999) reg_a = 9999;
            pc++;
            moves++;
            mf_play_tone(640U, 25U);
        } else if (ch == '2') {
            reg_b *= 2;
            if (reg_b > 9999) reg_b = 9999;
            pc++;
            moves++;
            mf_play_tone(720U, 25U);
        } else if (ch == '3') {
            int tmp = reg_a;
            reg_a = reg_b;
            reg_b = tmp;
            pc++;
            moves++;
            mf_play_tone(800U, 25U);
        } else if (ch == '4') {
            reg_a = 1;
            reg_b = 2;
            pc = 0;
            moves = 0;
            target = 10 + (int)(mf_next_rand() % 40U);
            mf_play_tone(920U, 35U);
        }
    }
}

static void play_minecraft_gui(void) {
    const int gw = 20, gh = 12;
    const int ox = 20, oy = 6;
    char world[12][20];
    int cx = 10, cy = 5;
    int blocks_mined = 0, blocks_placed = 0;

    for (int r = 0; r < gh; r++) {
        for (int c = 0; c < gw; c++) {
            if (r < 4) world[r][c] = '.';
            else if (r == 4) world[r][c] = '"';
            else if (r < 8) world[r][c] = '#';
            else world[r][c] = '%';
        }
    }

    while (1) {
        draw_game_frame("COCOA GUI: DARNUX CRAFT (2D VOXEL)", "WASD = Move   SPACE = Mine   E = Place   Q = Quit");
        mf_put_at(1, 44, "Mined:", YELLOW_FG);
        draw_num_at(1, 51, blocks_mined, GREEN_FG);
        mf_put_at(1, 57, "Placed:", YELLOW_FG);
        draw_num_at(1, 65, blocks_placed, CYAN_FG);

        for (int r = 0; r < gh; r++) {
            for (int c = 0; c < gw; c++) {
                char tile = world[r][c];
                uint8_t attr = 0x0F;
                if (tile == '.') attr = CYAN_FG;
                else if (tile == '"') attr = GREEN_FG;
                else if (tile == '#') attr = YELLOW_FG;
                else if (tile == '%') attr = BLUE_FG;
                if (r == cy && c == cx) attr = BLUE_BOX;

                char cell[2] = { (r == cy && c == cx) ? '+' : tile, '\0' };
                mf_put_at(oy + r, ox + c * 2, cell, attr);
            }
        }
        mf_put_at(20, 20, "Legend: . Sky  \" Grass  # Dirt  % Stone  + Cursor", 0x0F);

        char ch = mf_scancode_to_ascii(mf_poll_scancode_blocking());
        if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
        if ((ch == 'w' || ch == 'W') && cy > 0) cy--;
        else if ((ch == 's' || ch == 'S') && cy < gh - 1) cy++;
        else if ((ch == 'a' || ch == 'A') && cx > 0) cx--;
        else if ((ch == 'd' || ch == 'D') && cx < gw - 1) cx++;
        else if (ch == ' ') {
            if (world[cy][cx] != '.') {
                world[cy][cx] = '.';
                blocks_mined++;
                mf_play_tone(540U, 25U);
            }
        } else if (ch == 'e' || ch == 'E') {
            if (world[cy][cx] == '.') {
                world[cy][cx] = '#';
                blocks_placed++;
                mf_play_tone(660U, 25U);
            }
        }
    }
}

static void play_breakout_gui(void) {
    int px = 36;
    const int py = 21;
    int bx = 39, by = 18;
    int bdx = 1, bdy = -1;
    int score = 0;
    bool bricks[3][10];

    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 10; c++) bricks[r][c] = true;
    }

    while (1) {
        for (int k = 0; k < 12; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if ((ch == 'a' || ch == 'A') && px > 3) px -= 2;
            if ((ch == 'd' || ch == 'D') && px < 70) px += 2;
            mf_sleep_ms(6U);
        }

        bx += bdx;
        by += bdy;
        if (bx <= 2) { bx = 2; bdx = 1; }
        if (bx >= 77) { bx = 77; bdx = -1; }
        if (by <= 4) { by = 4; bdy = 1; }

        if (by == py - 1 && bx >= px && bx <= px + 7) {
            bdy = -1;
            mf_play_tone(720U, 25U);
        }

        if (by >= 22) {
            mf_play_tone(190U, 150U);
            draw_game_frame("COCOA GUI: BREAKOUT", "Press Q to return to Darnux Shell");
            mf_put_at(12, 26, "BALL MISSED PADDLE! Score:", RED_FG);
            draw_num_at(12, 53, score, YELLOW_FG);
            while (1) {
                char q = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                if (q == 'q' || q == 'Q') { mf_clear_vga(0x0F); return; }
            }
        }

        int left_bricks = 0;
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 10; c++) {
                if (!bricks[r][c]) continue;
                left_bricks++;
                int rx = 6 + c * 7;
                int ry = 5 + r * 2;
                if (by == ry && bx >= rx && bx <= rx + 5) {
                    bricks[r][c] = false;
                    bdy = -bdy;
                    score += 10;
                    left_bricks--;
                    mf_play_tone(880U, 25U);
                }
            }
        }

        if (left_bricks == 0) {
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 10; c++) bricks[r][c] = true;
            }
            score += 100;
        }

        draw_game_frame("COCOA GUI: BREAKOUT", "A/D = Paddle   Q = Quit");
        mf_put_at(1, 50, "Score:", YELLOW_FG);
        draw_num_at(1, 57, score, GREEN_FG);

        for (int r = 0; r < 3; r++) {
            uint8_t bcol = (r == 0) ? RED_FG : ((r == 1) ? YELLOW_FG : CYAN_FG);
            for (int c = 0; c < 10; c++) {
                if (bricks[r][c]) mf_put_at(5 + r * 2, 6 + c * 7, "[====]", bcol);
            }
        }
        mf_put_at(py, px, "[======]", GREEN_FG);
        mf_put_at(by, bx, "O", YELLOW_FG);
    }
}

static void play_galaga_gui(void) {
    int px = 38;
    const int py = 21;
    int bx = -1, by = -1;
    int ex[5] = { 14, 26, 38, 50, 62 };
    int ey[5] = { 6, 8, 6, 8, 6 };
    bool ealive[5] = { true, true, true, true, true };
    int score = 0;

    while (1) {
        for (int k = 0; k < 12; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if ((ch == 'a' || ch == 'A') && px > 3) px -= 2;
            if ((ch == 'd' || ch == 'D') && px < 75) px += 2;
            if ((ch == ' ' || ch == 'w' || ch == 'W') && by < 0) {
                bx = px + 1;
                by = py - 1;
                mf_play_tone(820U, 20U);
            }
            mf_sleep_ms(6U);
        }

        if (by >= 0) {
            by -= 2;
            if (by < 4) { bx = -1; by = -1; }
        }

        int alive_cnt = 0;
        for (int i = 0; i < 5; i++) {
            if (!ealive[i]) continue;
            alive_cnt++;
            ex[i] += ((i % 2 == 0) ? 1 : -1);
            if (ex[i] < 4) ex[i] = 72;
            if (ex[i] > 73) ex[i] = 5;

            if (by >= 0 && bx >= ex[i] - 1 && bx <= ex[i] + 2 && (by == ey[i] || by == ey[i] + 1)) {
                ealive[i] = false;
                bx = -1;
                by = -1;
                score += 30;
                alive_cnt--;
                mf_play_tone(960U, 30U);
            }
        }

        if (alive_cnt == 0) {
            for (int i = 0; i < 5; i++) ealive[i] = true;
            score += 100;
        }

        draw_game_frame("COCOA GUI: GALAGA STARFIGHTER", "A/D = Move   W/SPACE = Shoot   Q = Quit");
        mf_put_at(1, 50, "Score:", YELLOW_FG);
        draw_num_at(1, 57, score, GREEN_FG);

        for (int i = 0; i < 5; i++) {
            if (ealive[i]) mf_put_at(ey[i], ex[i], ">*<", RED_FG);
        }
        if (by >= 0) mf_put_at(by, bx, "!", YELLOW_FG);
        mf_put_at(py, px, "/^\\", CYAN_FG);
    }
}

static void draw_line_vga(int x0, int y0, int x1, int y1, const char* glyph, uint8_t attr) {
    int dx = x1 - x0;
    int dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx;
    int ady = dy < 0 ? -dy : dy;
    int steps = adx > ady ? adx : ady;
    if (steps == 0) {
        mf_put_at(y0, x0, glyph, attr);
        return;
    }
    for (int i = 0; i <= steps; i++) {
        int x = x0 + (dx * i) / steps;
        int y = y0 + (dy * i) / steps;
        mf_put_at(y, x, glyph, attr);
    }
}

static void play_cube3d_gui(void) {
    static const int32_t vx[8] = { -1,  1,  1, -1, -1,  1,  1, -1 };
    static const int32_t vy[8] = { -1, -1,  1,  1, -1, -1,  1,  1 };
    static const int32_t vz[8] = { -1, -1, -1, -1,  1,  1,  1,  1 };
    static const int edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},
        {4,5},{5,6},{6,7},{7,4},
        {0,4},{1,5},{2,6},{3,7}
    };

    int rot_x = 20;
    int rot_y = 35;

    while (1) {
        draw_game_frame("COCOA GUI: 3D ROTATING CUBE", "W/S = Pitch X   A/D = Yaw Y   Q = Quit");
        mf_put_at(1, 46, "Pitch:", CYAN_FG);
        draw_num_at(1, 53, ((rot_x % 360) + 360) % 360, YELLOW_FG);
        mf_put_at(1, 59, "Yaw:", CYAN_FG);
        draw_num_at(1, 64, ((rot_y % 360) + 360) % 360, YELLOW_FG);

        int sx[8], sy[8];
        int32_t cx = mf_cos128(rot_x), sx_v = mf_sin128(rot_x);
        int32_t cy = mf_cos128(rot_y), sy_v = mf_sin128(rot_y);

        for (int i = 0; i < 8; i++) {
            int32_t x = vx[i] * 128;
            int32_t y = vy[i] * 128;
            int32_t z = vz[i] * 128;

            int32_t y1 = (y * cx - z * sx_v) >> 7;
            int32_t z1 = (y * sx_v + z * cx) >> 7;

            int32_t x2 = (x * cy + z1 * sy_v) >> 7;
            int32_t z2 = (-x * sy_v + z1 * cy) >> 7;

            int32_t denom = 360 + z2;
            if (denom < 80) denom = 80;
            sx[i] = 40 + (int)((x2 * 220) / denom);
            sy[i] = 13 + (int)((y1 * 95) / denom);
        }

        for (int e = 0; e < 12; e++) {
            uint8_t col = (e < 4) ? BLUE_FG : ((e < 8) ? CYAN_FG : YELLOW_FG);
            draw_line_vga(sx[edges[e][0]], sy[edges[e][0]], sx[edges[e][1]], sy[edges[e][1]], "*", col);
        }
        for (int i = 0; i < 8; i++) {
            mf_put_at(sy[i], sx[i], "O", GREEN_FG);
        }

        char ch = mf_scancode_to_ascii(mf_poll_scancode_blocking());
        if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
        if (ch == 'w' || ch == 'W') rot_x = (rot_x - 10) % 360;
        else if (ch == 's' || ch == 'S') rot_x = (rot_x + 10) % 360;
        else if (ch == 'a' || ch == 'A') rot_y = (rot_y - 10) % 360;
        else if (ch == 'd' || ch == 'D') rot_y = (rot_y + 10) % 360;
    }
}

static void play_snake_gui(void) {
    const int box_top = 3;
    const int box_bottom = 22;
    const int box_left = 2;
    const int box_right = 77;
    const int max_len = 128;

    int sx[128], sy[128];
    int len = 4;
    int dx = 1, dy = 0;
    int score = 0;

    for (int i = 0; i < len; i++) {
        sx[i] = 20 - i;
        sy[i] = 12;
    }

    int fx = 42, fy = 12;

    while (1) {
        for (int k = 0; k < 18; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if ((ch == 'w' || ch == 'W') && dy != 1) { dx = 0; dy = -1; }
            else if ((ch == 's' || ch == 'S') && dy != -1) { dx = 0; dy = 1; }
            else if ((ch == 'a' || ch == 'A') && dx != 1) { dx = -1; dy = 0; }
            else if ((ch == 'd' || ch == 'D') && dx != -1) { dx = 1; dy = 0; }
            mf_sleep_ms(6U);
        }

        int nx = sx[0] + dx;
        int ny = sy[0] + dy;

        if (nx <= box_left || nx >= box_right || ny <= box_top || ny >= box_bottom) {
            mf_play_tone(220U, 140U);
            draw_game_frame("COCOA GUI: SNAKE", "Press Q to return to Darnux Shell");
            mf_put_at(12, 28, "CRASHED INTO WALL! Press Q to return.", RED_FG);
            while (1) {
                char c = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                if (c == 'q' || c == 'Q') { mf_clear_vga(0x0F); return; }
            }
        }

        for (int i = 0; i < len; i++) {
            if (sx[i] == nx && sy[i] == ny) {
                mf_play_tone(220U, 140U);
                draw_game_frame("COCOA GUI: SNAKE", "Press Q to return to Darnux Shell");
                mf_put_at(12, 26, "SNAKE HIT ITSELF! Press Q to return.", RED_FG);
                while (1) {
                    char c = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                    if (c == 'q' || c == 'Q') { mf_clear_vga(0x0F); return; }
                }
            }
        }

        bool ate = (nx == fx && ny == fy);
        if (ate && len < max_len) len++;

        for (int i = len - 1; i > 0; i--) {
            sx[i] = sx[i - 1];
            sy[i] = sy[i - 1];
        }
        sx[0] = nx;
        sy[0] = ny;

        if (ate) {
            score += 10;
            mf_play_tone(880U, 45U);
            fx = box_left + 1 + (int)(mf_next_rand() % (uint32_t)(box_right - box_left - 1));
            fy = box_top + 1 + (int)(mf_next_rand() % (uint32_t)(box_bottom - box_top - 1));
        }

        draw_game_frame("COCOA GUI: SNAKE", "W/A/S/D = Move   Q = Quit");
        mf_put_at(1, 46, "Score:", YELLOW_FG);
        draw_num_at(1, 53, score, YELLOW_FG);

        for (int x = box_left; x <= box_right; x++) {
            mf_put_at(box_top, x, "#", BLUE_FG);
            mf_put_at(box_bottom, x, "#", BLUE_FG);
        }
        for (int y = box_top; y <= box_bottom; y++) {
            mf_put_at(y, box_left, "#", BLUE_FG);
            mf_put_at(y, box_right, "#", BLUE_FG);
        }

        mf_put_at(fy, fx, "*", RED_FG);
        mf_put_at(sy[0], sx[0], "@", GREEN_FG);
        for (int i = 1; i < len; i++) {
            mf_put_at(sy[i], sx[i], "o", GREEN_FG);
        }
    }
}

static void play_pong_gui(void) {
    int py = 11;
    int bx = 38, by = 12;
    int bdx = 1, bdy = 1;
    int score = 0;

    while (1) {
        for (int k = 0; k < 12; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if ((ch == 'w' || ch == 'W') && py > 5) py -= 2;
            if ((ch == 's' || ch == 'S') && py < 19) py += 2;
            mf_sleep_ms(6U);
        }

        bx += bdx;
        by += bdy;
        if (by <= 4 || by >= 21) { bdy = -bdy; by += bdy; }
        if (bx >= 75) { bdx = -bdx; bx = 74; }
        if (bx <= 5) {
            if (by >= py - 2 && by <= py + 2) {
                bdx = -bdx;
                bx = 6;
                score += 5;
                mf_play_tone(740U, 35U);
            } else {
                mf_play_tone(200U, 140U);
                draw_game_frame("COCOA GUI: PONG", "Press Q to return to Darnux Shell");
                mf_put_at(12, 26, "BALL PASSED PADDLE! Press Q to exit.", RED_FG);
                while (1) {
                    char c = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                    if (c == 'q' || c == 'Q') { mf_clear_vga(0x0F); return; }
                }
            }
        }

        draw_game_frame("COCOA GUI: PONG", "W/S = Paddle   Q = Quit");
        mf_put_at(1, 46, "Rally Score:", YELLOW_FG);
        draw_num_at(1, 59, score, YELLOW_FG);

        for (int x = 2; x <= 77; x++) {
            mf_put_at(3, x, "-", BLUE_FG);
            mf_put_at(22, x, "-", BLUE_FG);
        }
        for (int y = 4; y <= 21; y++) mf_put_at(y, 77, "|", BLUE_FG);

        for (int y = py - 2; y <= py + 2; y++) {
            if (y >= 4 && y <= 21) mf_put_at(y, 4, "]", GREEN_FG);
        }
        mf_put_at(by, bx, "O", YELLOW_FG);
    }
}

static void play_mines_gui(void) {
    const int gw = 10, gh = 6;
    bool mines[6][10];
    bool revealed[6][10];
    int cx = 0, cy = 0, safe_count = 0;

    for (int r = 0; r < gh; r++) {
        for (int c = 0; c < gw; c++) {
            mines[r][c] = ((mf_next_rand() % 6U) == 0U);
            revealed[r][c] = false;
        }
    }
    mines[0][0] = false;

    while (1) {
        draw_game_frame("COCOA GUI: MINES", "W/A/S/D = Move   SPACE = Reveal   Q = Quit");
        for (int r = 0; r < gh; r++) {
            for (int c = 0; c < gw; c++) {
                int sx = 24 + c * 3;
                int sy = 7 + r * 2;
                const char* cell = "[#]";
                uint8_t attr = (r == cy && c == cx) ? BLUE_BOX : 0x0F;
                if (revealed[r][c]) {
                    cell = "[.]";
                    attr = (r == cy && c == cx) ? BLUE_BOX : GREEN_FG;
                }
                mf_put_at(sy, sx, cell, attr);
            }
        }
        mf_put_at(20, 24, "Safe tiles revealed:", YELLOW_FG);
        draw_num_at(20, 45, safe_count, GREEN_FG);

        char ch = mf_scancode_to_ascii(mf_poll_scancode_blocking());
        if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
        if ((ch == 'w' || ch == 'W') && cy > 0) cy--;
        else if ((ch == 's' || ch == 'S') && cy < gh - 1) cy++;
        else if ((ch == 'a' || ch == 'A') && cx > 0) cx--;
        else if ((ch == 'd' || ch == 'D') && cx < gw - 1) cx++;
        else if (ch == ' ') {
            if (mines[cy][cx]) {
                mf_play_tone(190U, 160U);
                mf_put_at(21, 24, "BOOM! HIT A MINE! Press Q to exit.", RED_FG);
                while (1) {
                    char q = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                    if (q == 'q' || q == 'Q') { mf_clear_vga(0x0F); return; }
                }
            } else if (!revealed[cy][cx]) {
                revealed[cy][cx] = true;
                safe_count++;
                mf_play_tone(660U, 30U);
            }
        }
    }
}

static void play_invaders_gui(void) {
    int px = 38;
    const int py = 21;
    int bx = -1, by = -1;
    bool alive[3][8];
    int row_y[3] = { 5, 7, 9 };
    int base_x = 12;
    int dir = 1;
    int score = 0;

    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 8; c++) alive[r][c] = true;
    }

    while (1) {
        for (int k = 0; k < 14; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if ((ch == 'a' || ch == 'A') && px > 4) px -= 2;
            if ((ch == 'd' || ch == 'D') && px < 74) px += 2;
            if ((ch == ' ' || ch == 'w' || ch == 'W') && by < 0) {
                bx = px + 1;
                by = py - 1;
                mf_play_tone(780U, 20U);
            }
            mf_sleep_ms(6U);
        }

        if (by >= 0) {
            by -= 2;
            if (by < 4) { bx = -1; by = -1; }
        }

        base_x += dir;
        if (base_x < 4 || base_x > 22) {
            dir = -dir;
            base_x += dir;
            for (int r = 0; r < 3; r++) row_y[r]++;
        }

        int remaining = 0;
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 8; c++) {
                if (!alive[r][c]) continue;
                remaining++;
                int ax = base_x + c * 6;
                int ay = row_y[r];
                if (by >= 0 && bx >= ax && bx <= ax + 2 && (by == ay || by == ay + 1)) {
                    alive[r][c] = false;
                    bx = -1;
                    by = -1;
                    score += 20;
                    remaining--;
                    mf_play_tone(960U, 30U);
                }
                if (ay >= py) {
                    mf_play_tone(180U, 160U);
                    draw_game_frame("COCOA GUI: INVADERS", "Press Q to return to Darnux Shell");
                    mf_put_at(12, 26, "INVADERS LANDED! Score:", RED_FG);
                    draw_num_at(12, 52, score, YELLOW_FG);
                    while (1) {
                        char q = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                        if (q == 'q' || q == 'Q') { mf_clear_vga(0x0F); return; }
                    }
                }
            }
        }

        if (remaining == 0) {
            for (int r = 0; r < 3; r++) {
                row_y[r] = 5 + r * 2;
                for (int c = 0; c < 8; c++) alive[r][c] = true;
            }
            score += 100;
        }

        draw_game_frame("COCOA GUI: INVADERS", "A/D = Move   W/SPACE = Fire   Q = Quit");
        mf_put_at(1, 50, "Score:", YELLOW_FG);
        draw_num_at(1, 57, score, GREEN_FG);

        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 8; c++) {
                if (alive[r][c]) mf_put_at(row_y[r], base_x + c * 6, "<W>", CYAN_FG);
            }
        }
        if (by >= 0) mf_put_at(by, bx, "|", YELLOW_FG);
        mf_put_at(py, px, "/A\\", GREEN_FG);
    }
}

static void play_tetris_gui(void) {
    const int bw = 10, bh = 16;
    const int ox = 34, oy = 5;
    int board[16][10];
    for (int r = 0; r < bh; r++) {
        for (int c = 0; c < bw; c++) board[r][c] = 0;
    }

    int px = 4, py = 0, piece = 0, score = 0;
    int ticks = 0;

    while (1) {
        for (int k = 0; k < 14; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if ((ch == 'a' || ch == 'A') && px > 0 && board[py][px - 1] == 0) px--;
            if ((ch == 'd' || ch == 'D') && px < bw - 2 && board[py][px + 2] == 0) px++;
            if (ch == 'w' || ch == 'W') piece = (piece + 1) % 3;
            if ((ch == 's' || ch == 'S') && py < bh - 1 && board[py + 1][px] == 0 && board[py + 1][px + 1] == 0) py++;
            mf_sleep_ms(6U);
        }

        ticks++;
        if (ticks % 4 == 0) {
            bool can_fall = (py + 1 < bh) && (board[py + 1][px] == 0) && (board[py + 1][px + 1] == 0);
            if (can_fall) {
                py++;
            } else {
                board[py][px] = 1;
                board[py][px + 1] = 1;
                if (piece == 0 && py > 0 && board[py - 1][px] == 0) board[py - 1][px] = 1;
                if (piece == 1 && px + 2 < bw && board[py][px + 2] == 0) board[py][px + 2] = 1;
                if (piece == 2 && py > 0 && board[py - 1][px + 1] == 0) board[py - 1][px + 1] = 1;

                for (int r = bh - 1; r >= 0; r--) {
                    bool full = true;
                    for (int c = 0; c < bw; c++) {
                        if (board[r][c] == 0) { full = false; break; }
                    }
                    if (full) {
                        score += 50;
                        mf_play_tone(880U, 35U);
                        for (int rr = r; rr > 0; rr--) {
                            for (int c = 0; c < bw; c++) board[rr][c] = board[rr - 1][c];
                        }
                        for (int c = 0; c < bw; c++) board[0][c] = 0;
                        r++;
                    }
                }

                px = 4;
                py = 0;
                piece = (int)(mf_next_rand() % 3U);
                if (board[py][px] != 0 || board[py][px + 1] != 0) {
                    mf_play_tone(190U, 150U);
                    draw_game_frame("COCOA GUI: TETRIS", "Press Q to return to Darnux Shell");
                    mf_put_at(12, 27, "STACK TOPPED OUT! Score:", RED_FG);
                    draw_num_at(12, 53, score, YELLOW_FG);
                    while (1) {
                        char q = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                        if (q == 'q' || q == 'Q') { mf_clear_vga(0x0F); return; }
                    }
                }
            }
        }

        draw_game_frame("COCOA GUI: TETRIS", "A/D = Move   W = Shape   S = Drop   Q = Quit");
        mf_put_at(1, 50, "Score:", YELLOW_FG);
        draw_num_at(1, 57, score, GREEN_FG);

        for (int r = 0; r <= bh; r++) {
            mf_put_at(oy + r, ox - 1, "|", BLUE_FG);
            mf_put_at(oy + r, ox + bw, "|", BLUE_FG);
        }
        for (int c = 0; c < bw; c++) mf_put_at(oy + bh, ox + c, "=", BLUE_FG);

        for (int r = 0; r < bh; r++) {
            for (int c = 0; c < bw; c++) {
                if (board[r][c]) mf_put_at(oy + r, ox + c, "#", CYAN_FG);
            }
        }
        mf_put_at(oy + py, ox + px, "##", YELLOW_FG);
        if (piece == 0 && py > 0) mf_put_at(oy + py - 1, ox + px, "#", YELLOW_FG);
        if (piece == 1 && px + 2 < bw) mf_put_at(oy + py, ox + px + 2, "#", YELLOW_FG);
        if (piece == 2 && py > 0) mf_put_at(oy + py - 1, ox + px + 1, "#", YELLOW_FG);
    }
}

static void play_asteroids_gui(void) {
    int sx = 38, sy = 12;
    int rx[4] = { 12, 64, 20, 68 };
    int ry[4] = { 5, 6, 19, 18 };
    int rdx[4] = { 1, -1, 1, -1 };
    int rdy[4] = { 1, 1, -1, -1 };
    int bx = -1, by = -1, bdx = 0, bdy = 0;
    int score = 0;

    while (1) {
        for (int k = 0; k < 14; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if ((ch == 'a' || ch == 'A') && sx > 3) sx -= 2;
            if ((ch == 'd' || ch == 'D') && sx < 75) sx += 2;
            if ((ch == 'w' || ch == 'W') && sy > 4) sy -= 1;
            if ((ch == 's' || ch == 'S') && sy < 21) sy += 1;
            if (ch == ' ' && by < 0) {
                bx = sx + 1;
                by = sy - 1;
                bdx = 0;
                bdy = -2;
                mf_play_tone(820U, 20U);
            }
            mf_sleep_ms(6U);
        }

        if (by >= 0) {
            bx += bdx;
            by += bdy;
            if (by < 4 || by > 22 || bx < 2 || bx > 77) { bx = -1; by = -1; }
        }

        for (int i = 0; i < 4; i++) {
            rx[i] += rdx[i];
            ry[i] += rdy[i];
            if (rx[i] < 3) { rx[i] = 3; rdx[i] = 1; }
            if (rx[i] > 74) { rx[i] = 74; rdx[i] = -1; }
            if (ry[i] < 4) { ry[i] = 4; rdy[i] = 1; }
            if (ry[i] > 21) { ry[i] = 21; rdy[i] = -1; }

            if (by >= 0 && bx >= rx[i] - 1 && bx <= rx[i] + 2 && by >= ry[i] - 1 && by <= ry[i] + 1) {
                score += 15;
                bx = -1;
                by = -1;
                rx[i] = (i % 2 == 0) ? 4 : 73;
                ry[i] = 4 + (int)(mf_next_rand() % 16U);
                mf_play_tone(920U, 25U);
            }

            if (sx >= rx[i] - 1 && sx <= rx[i] + 2 && sy >= ry[i] - 1 && sy <= ry[i] + 1) {
                mf_play_tone(180U, 160U);
                draw_game_frame("COCOA GUI: ASTEROIDS", "Press Q to return to Darnux Shell");
                mf_put_at(12, 26, "SHIP HIT ASTEROID! Score:", RED_FG);
                draw_num_at(12, 53, score, YELLOW_FG);
                while (1) {
                    char q = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                    if (q == 'q' || q == 'Q') { mf_clear_vga(0x0F); return; }
                }
            }
        }

        draw_game_frame("COCOA GUI: ASTEROIDS", "W/A/S/D = Thrust   SPACE = Laser   Q = Quit");
        mf_put_at(1, 50, "Score:", YELLOW_FG);
        draw_num_at(1, 57, score, GREEN_FG);

        for (int i = 0; i < 4; i++) mf_put_at(ry[i], rx[i], "(o)", RED_FG);
        if (by >= 0) mf_put_at(by, bx, "*", YELLOW_FG);
        mf_put_at(sy, sx, "<^>", CYAN_FG);
    }
}

static void play_frogger_gui(void) {
    int fx = 38;
    int fy = 21;
    int car_x[4] = { 10, 58, 22, 66 };
    int car_dir[4] = { 1, -1, 1, -1 };
    const int lane_y[4] = { 18, 15, 11, 8 };
    int score = 0;

    while (1) {
        for (int k = 0; k < 14; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if ((ch == 'w' || ch == 'W') && fy > 4) { fy -= 1; mf_play_tone(620U, 15U); }
            else if ((ch == 's' || ch == 'S') && fy < 21) { fy += 1; mf_play_tone(540U, 15U); }
            else if ((ch == 'a' || ch == 'A') && fx > 3) fx -= 2;
            else if ((ch == 'd' || ch == 'D') && fx < 75) fx += 2;
            mf_sleep_ms(6U);
        }

        for (int i = 0; i < 4; i++) {
            car_x[i] += car_dir[i] * 2;
            if (car_x[i] < 3) car_x[i] = 72;
            if (car_x[i] > 73) car_x[i] = 4;

            if (fy == lane_y[i] && fx + 1 >= car_x[i] && fx <= car_x[i] + 4) {
                mf_play_tone(180U, 160U);
                draw_game_frame("COCOA GUI: FROGGER", "Press Q to return to Darnux Shell");
                mf_put_at(12, 24, "SQUISHED IN TRAFFIC! Score:", RED_FG);
                draw_num_at(12, 52, score, YELLOW_FG);
                while (1) {
                    char q = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                    if (q == 'q' || q == 'Q') { mf_clear_vga(0x0F); return; }
                }
            }
        }

        if (fy <= 5) {
            score += 50;
            fy = 21;
            fx = 38;
            mf_play_tone(988U, 45U);
        }

        draw_game_frame("COCOA GUI: FROGGER", "WASD = Hop Across Road to Top   Q = Quit");
        mf_put_at(1, 50, "Score:", YELLOW_FG);
        draw_num_at(1, 57, score, GREEN_FG);

        for (int x = 0; x < 80; x++) {
            mf_put_at(5, x, "=", GREEN_FG);
            mf_put_at(22, x, "=", GREEN_FG);
        }
        for (int i = 0; i < 4; i++) {
            mf_put_at(lane_y[i], car_x[i], "[===]", (i % 2 == 0) ? RED_FG : YELLOW_FG);
        }
        mf_put_at(fy, fx, "@@", GREEN_FG);
    }
}

static void play_doodle_gui(void) {
    int px = 38;
    int py = 16;
    int vy = -2;
    int score = 0;
    int plat_x[5] = { 15, 34, 52, 24, 60 };
    int plat_y[5] = { 20, 16, 12, 8, 5 };

    while (1) {
        for (int k = 0; k < 14; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if ((ch == 'a' || ch == 'A') && px > 3) px -= 2;
            if ((ch == 'd' || ch == 'D') && px < 74) px += 2;
            mf_sleep_ms(6U);
        }

        int prev_y = py;
        vy += 1;
        if (vy > 2) vy = 2;
        py += vy;

        if (vy > 0) {
            for (int i = 0; i < 5; i++) {
                if (px + 1 >= plat_x[i] && px <= plat_x[i] + 7 && prev_y <= plat_y[i] && py >= plat_y[i]) {
                    vy = -3;
                    score += 10;
                    mf_play_tone(784U, 25U);
                }
            }
        }

        if (py < 10) {
            int shift = 10 - py;
            py = 10;
            score += shift * 2;
            for (int i = 0; i < 5; i++) {
                plat_y[i] += shift;
                if (plat_y[i] > 22) {
                    plat_y[i] = 4;
                    plat_x[i] = 6 + (int)(mf_next_rand() % 64U);
                }
            }
        }

        if (py >= 22) {
            mf_play_tone(190U, 160U);
            draw_game_frame("COCOA GUI: DOODLE JUMP", "Press Q to return to Darnux Shell");
            mf_put_at(12, 26, "FELL OFF PLATFORMS! Score:", RED_FG);
            draw_num_at(12, 54, score, YELLOW_FG);
            while (1) {
                char q = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                if (q == 'q' || q == 'Q') { mf_clear_vga(0x0F); return; }
            }
        }

        draw_game_frame("COCOA GUI: DOODLE JUMP", "A/D = Steer   Auto-Bounce on Platforms   Q = Quit");
        mf_put_at(1, 50, "Score:", YELLOW_FG);
        draw_num_at(1, 57, score, GREEN_FG);

        for (int i = 0; i < 5; i++) {
            mf_put_at(plat_y[i], plat_x[i], "[======]", CYAN_FG);
        }
        mf_put_at(py, px, "^o^", YELLOW_FG);
    }
}

static void play_highway_gui(void) {
    int lane = 1; /* 0, 1, 2 -> x = 26, 38, 50 */
    const int lane_x[3] = { 26, 38, 50 };
    int obs_lane = 0;
    int obs_y = 4;
    int score = 0;
    int scroll = 0;

    while (1) {
        for (int k = 0; k < 12; k++) {
            uint8_t sc = mf_poll_scancode_nonblocking();
            char ch = mf_scancode_to_ascii(sc);
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if ((ch == 'a' || ch == 'A') && lane > 0) { lane--; mf_play_tone(580U, 15U); }
            if ((ch == 'd' || ch == 'D') && lane < 2) { lane++; mf_play_tone(620U, 15U); }
            mf_sleep_ms(6U);
        }

        obs_y += 2;
        scroll = (scroll + 1) % 3;
        if (obs_y > 22) {
            obs_y = 4;
            obs_lane = (int)(mf_next_rand() % 3U);
            score += 15;
        }

        if (obs_y >= 19 && obs_y <= 21 && obs_lane == lane) {
            mf_play_tone(180U, 160U);
            draw_game_frame("COCOA GUI: HIGHWAY RACER", "Press Q to return to Darnux Shell");
            mf_put_at(12, 26, "CRASHED ON HIGHWAY! Score:", RED_FG);
            draw_num_at(12, 54, score, YELLOW_FG);
            while (1) {
                char q = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                if (q == 'q' || q == 'Q') { mf_clear_vga(0x0F); return; }
            }
        }

        draw_game_frame("COCOA GUI: HIGHWAY RACER", "A/D = Change Lane   Q = Quit");
        mf_put_at(1, 50, "Score:", YELLOW_FG);
        draw_num_at(1, 57, score, GREEN_FG);

        for (int y = 3; y <= 22; y++) {
            mf_put_at(y, 20, "||", BLUE_FG);
            mf_put_at(y, 56, "||", BLUE_FG);
            if ((y + scroll) % 3 == 0) {
                mf_put_at(y, 33, ":", 0x0F);
                mf_put_at(y, 45, ":", 0x0F);
            }
        }

        mf_put_at(obs_y, lane_x[obs_lane], "[XX]", RED_FG);
        mf_put_at(20, lane_x[lane], "/==\\", GREEN_FG);
    }
}

static void play_simon_gui(void) {
    char seq[16];
    int len = 1;
    int score = 0;
    const uint32_t tones[4] = { 523U, 659U, 784U, 988U };

    for (int i = 0; i < 16; i++) {
        seq[i] = (char)('1' + (mf_next_rand() % 4U));
    }

    while (1) {
        draw_game_frame("COCOA GUI: SIMON MEMORY", "Watch Sequence, Then Press 1-4   Q = Quit");
        mf_put_at(6, 18, "[1] RED (523Hz)     [2] GREEN (659Hz)", RED_FG);
        mf_put_at(8, 18, "[3] BLUE (784Hz)    [4] YELLOW (988Hz)", CYAN_FG);
        mf_put_at(11, 18, "Round:", YELLOW_FG);
        draw_num_at(11, 25, len, GREEN_FG);
        mf_put_at(11, 34, "Score:", YELLOW_FG);
        draw_num_at(11, 41, score, YELLOW_FG);

        for (int i = 0; i < len; i++) {
            char d = seq[i];
            int idx = d - '1';
            mf_put_at(14, 18, "WATCH: [   ]", YELLOW_FG);
            char one[2] = { d, '\0' };
            mf_put_at(14, 27, one, BLUE_BOX);
            mf_play_tone(tones[idx & 3], 180U);
            mf_sleep_ms(90U);
            mf_put_at(14, 18, "WATCH: [   ]", 0x0F);
            mf_sleep_ms(60U);
        }

        mf_put_at(14, 18, "YOUR TURN: press keys 1..4", GREEN_FG);
        for (int step = 0; step < len; step++) {
            char ch = mf_scancode_to_ascii(mf_poll_scancode_blocking());
            if (ch == 'q' || ch == 'Q') { mf_clear_vga(0x0F); return; }
            if (ch >= '1' && ch <= '4') {
                mf_play_tone(tones[ch - '1'], 120U);
            }
            if (ch != seq[step]) {
                mf_play_tone(170U, 200U);
                draw_game_frame("COCOA GUI: SIMON MEMORY", "Press Q to return to Darnux Shell");
                mf_put_at(12, 24, "WRONG KEY! Final Score:", RED_FG);
                draw_num_at(12, 50, score, YELLOW_FG);
                while (1) {
                    char q = mf_scancode_to_ascii(mf_poll_scancode_blocking());
                    if (q == 'q' || q == 'Q') { mf_clear_vga(0x0F); return; }
                }
            }
        }

        score += len * 10;
        if (len < 16) len++;
        else len = 1;
        mf_sleep_ms(140U);
    }
}

/* ================= STORAGE, APFS & INTERACTIVE INSTALLER ================= */

static void cmd_disks_and_apfs(bool do_format) {
    char model_a[41], model_b[41];
    uint32_t sectors_a = 0, sectors_b = 0;
    bool has_a = ata_identify_drive(0xA0U, model_a, &sectors_a);
    bool has_b = ata_identify_drive(0xB0U, model_b, &sectors_b);

    terminal_write("Scanning storage devices & partition letters...\n");
    if (has_a) {
        terminal_write("  Drive [a] hda (Primary Master): ");
        terminal_write(model_a[0] ? model_a : "ATA DISK");
        terminal_write(" | sectors=");
        print_uint(sectors_a);
        terminal_write("\n    Part [a1]: LBA 2048..16383 (Boot/APFS)\n    Part [a2]: LBA 16384..32767 (Data)\n");
    } else {
        terminal_write("  Drive [a] hda: not detected (RAM fallback active)\n");
    }
    if (has_b) {
        terminal_write("  Drive [b] hdb (Primary Slave):  ");
        terminal_write(model_b[0] ? model_b : "ATA DISK");
        terminal_write(" | sectors=");
        print_uint(sectors_b);
        terminal_write("\n    Part [b1]: LBA 2048..16383 (Secondary)\n");
    }

    if (do_format) {
        uint8_t sb[512];
        for (int i = 0; i < 512; i++) sb[i] = 0;
        sb[0] = 'N'; sb[1] = 'X'; sb[2] = 'S'; sb[3] = 'B';
        const char* tag = "DARNUX_APFS_VOL";
        for (int i = 0; tag[i]; i++) sb[32 + i] = (uint8_t)tag[i];

        if (has_a && ata_write_sector_lba28_drive(0xE0U, 2048U, sb)) {
            apfs_formatted_flag = true;
            terminal_write("  [DONE] Formatted [a1] (hda LBA 2048) with APFS ('NXSB') header.\n");
        } else {
            apfs_formatted_flag = true;
            terminal_write("  [DONE] Marked APFS volume formatted in memory.\n");
        }
    } else {
        uint8_t probe[512];
        bool disk_has_apfs = has_a && ata_read_sector_lba28_drive(0xE0U, 2048U, probe) &&
                             probe[0] == 'N' && probe[1] == 'X' && probe[2] == 'S' && probe[3] == 'B';
        terminal_write("  APFS status: ");
        terminal_write((apfs_formatted_flag || disk_has_apfs) ? "FORMATTED (NXSB)" : "UNFORMATTED");
        terminal_write("\n");
    }
}

static void cmd_apfsdump(void) {
    uint8_t sec[512];
    if (!ata_read_sector_lba28(2048U, sec)) {
        terminal_write("Could not read LBA 2048.\n");
        return;
    }
    terminal_write("LBA 2048 APFS header bytes: ");
    for (int i = 0; i < 16; i++) {
        unsigned char b = sec[i];
        char ch[2] = { (b >= 32 && b < 127) ? (char)b : '.', '\0' };
        terminal_write(ch);
    }
    terminal_write("\n");
}

static void write_sector_log_drive(bool has_drive, uint8_t drive_head_bits, char letter,
                                   uint32_t lba, const char* label, const uint8_t data[512]) {
    char lbuf[2] = { letter, '\0' };
    terminal_write("  [");
    terminal_write(lbuf);
    terminal_write(" @ LBA ");
    print_uint(lba);
    terminal_write("] ");
    terminal_write(label);
    if (!has_drive) {
        terminal_write(" -> RAM-STAGED (no ATA disk)\n");
        mf_sleep_ms(65U);
        return;
    }
    bool ok_w = ata_write_sector_lba28_drive(drive_head_bits, lba, data);
    uint8_t rb[512];
    bool ok_r = ok_w && ata_read_sector_lba28_drive(drive_head_bits, lba, rb);
    bool match = ok_r;
    if (match) {
        for (int i = 0; i < 64; i++) {
            if (rb[i] != data[i]) { match = false; break; }
        }
    }
    if (match) {
        terminal_write(" -> WRITTEN & VERIFIED OK\n");
    } else {
        terminal_write(" -> WRITE/VERIFY WARNING\n");
    }
    mf_sleep_ms(65U);
}

static void cmd_install_kernel_partition(void) {
    char model_a[41], model_b[41];
    uint32_t sectors_a = 0, sectors_b = 0;
    bool has_a = ata_identify_drive(0xA0U, model_a, &sectors_a);
    bool has_b = ata_identify_drive(0xB0U, model_b, &sectors_b);

    terminal_write_color(
        "+----------------------------------------------------------------------+\n"
        "|         WELCOME TO THE DARNUX-KERNEL FRIENDLY SETUP WIZARD           |\n"
        "+----------------------------------------------------------------------+\n",
        BLUE_FG
    );

    terminal_write("[SCAN] Available Hard Drives & Partitions:\n");
    terminal_write("  a  -> First hard drive (hda): ");
    if (has_a) {
        terminal_write(model_a[0] ? model_a : "ATA DISK");
        terminal_write(" (");
        print_uint(sectors_a);
        terminal_write(" sectors)\n");
    } else {
        terminal_write("not attached (RAM fallback)\n");
    }
    terminal_write("  a1 -> Partition 1 on drive 'a' (LBA 2048..16383, APFS boot)\n");
    terminal_write("  a2 -> Partition 2 on drive 'a' (LBA 16384..32767, Data)\n");
    if (has_b) {
        terminal_write("  b  -> Second hard drive (hdb): ");
        terminal_write(model_b[0] ? model_b : "ATA DISK");
        terminal_write(" (");
        print_uint(sectors_b);
        terminal_write(" sectors)\n");
    }

    char target_choice = mf_read_line_char(
        "\n[Q1] Target drive/partition letter [a / 1(a1) / 2(a2) / b] (default 'a'): ",
        'a'
    );
    uint8_t drive_bits = 0xE0U;
    bool has_target = has_a;
    char target_letter = 'a';
    uint32_t part_base_lba = 2048U;

    if (target_choice == 'b') {
        drive_bits = 0xF0U;
        has_target = has_b;
        target_letter = 'b';
        part_base_lba = 2048U;
        mf_strcpy(boot_device, "hdb [b] (ATA LBA28 / APFS)");
    } else if (target_choice == '2') {
        part_base_lba = 16384U;
        mf_strcpy(boot_device, "hda2 [a2] (LBA 16384 / APFS)");
    } else {
        part_base_lba = 2048U;
        mf_strcpy(boot_device, "hda1 [a1] (LBA 2048 / APFS)");
    }

    char fmt_choice = mf_read_line_char(
        "[Q2] Format & partition mode: [1] MBR + APFS 'NXSB'  [2] Clean wipe + APFS (default '1'): ",
        '1'
    );
    char boot_choice = mf_read_line_char(
        "[Q3] Install Darwin VerBOOT + kernel sectors? [y/n] (default 'y'): ",
        'y'
    );
    char apps_choice = mf_read_line_char(
        "[Q4] Pre-install starter Cocoa games (mario, flappy, frogger)? [y/n] (default 'n'): ",
        'n'
    );
    char confirm_choice = mf_read_line_char(
        "[Q5] Proceed with formatting & writing sectors now? [y/n] (default 'y'): ",
        'y'
    );

    if (confirm_choice == 'n') {
        terminal_write("[ABORTED] Installer cancelled by user before disk write.\n");
        return;
    }

    terminal_write("\n[LOG 1/6] Selected target letter '");
    {
        char tl[2] = { target_letter, '\0' };
        terminal_write(tl);
    }
    terminal_write("' starting at partition LBA ");
    print_uint(part_base_lba);
    terminal_write("...\n");
    mf_sleep_ms(80U);

    terminal_write("[LOG 2/6] Writing MBR partition table & Darnux boot signature (LBA 0)...\n");
    uint8_t mbr[512];
    for (int i = 0; i < 512; i++) mbr[i] = 0;
    const char* mbr_tag = "DARNUX_MBR_V1";
    for (int i = 0; mbr_tag[i]; i++) mbr[i] = (uint8_t)mbr_tag[i];
    mbr[446] = 0x80;
    mbr[447] = 0x01; mbr[448] = 0x01; mbr[449] = 0x00;
    mbr[450] = 0xAF;
    mbr[451] = 0xFE; mbr[452] = 0xFF; mbr[453] = 0xFF;
    mbr[454] = (uint8_t)(part_base_lba & 0xFF);
    mbr[455] = (uint8_t)((part_base_lba >> 8) & 0xFF);
    mbr[456] = (uint8_t)((part_base_lba >> 16) & 0xFF);
    mbr[457] = (uint8_t)((part_base_lba >> 24) & 0xFF);
    mbr[458] = 0x00; mbr[459] = 0x38; mbr[460] = 0x00; mbr[461] = 0x00;
    mbr[510] = 0x55;
    mbr[511] = 0xAA;
    write_sector_log_drive(has_target, drive_bits, target_letter, 0U, "MBR + Partition Table", mbr);

    uint32_t zero_end = (fmt_choice == '2') ? (part_base_lba + 7U) : (part_base_lba + 3U);
    terminal_write("[LOG 3/6] Formatting target partition blocks...\n");
    uint8_t zero_sec[512];
    for (int i = 0; i < 512; i++) zero_sec[i] = 0;
    for (uint32_t l = part_base_lba; l <= zero_end; l++) {
        write_sector_log_drive(has_target, drive_bits, target_letter, l, "Zeroing partition block", zero_sec);
    }

    terminal_write("[LOG 4/6] Writing APFS ('NXSB') superblock & volume metadata...\n");
    uint8_t sb[512];
    for (int i = 0; i < 512; i++) sb[i] = 0;
    sb[0] = 'N'; sb[1] = 'X'; sb[2] = 'S'; sb[3] = 'B';
    const char* tag = "DARNUX_APFS_VOL";
    for (int i = 0; tag[i]; i++) sb[32 + i] = (uint8_t)tag[i];
    write_sector_log_drive(has_target, drive_bits, target_letter, part_base_lba, "APFS NXSB Superblock", sb);
    apfs_formatted_flag = true;

    terminal_write("[LOG 5/6] Installing Darnux-Kernel sectors & source snapshots...\n");
    if (boot_choice != 'n') {
        uint8_t sec_boot[512];
        for (int i = 0; i < 512; i++) sec_boot[i] = 0;
        const char* hdr = "DARNUX_VERBOOT_KERNEL_INSTALLED";
        for (int i = 0; hdr[i]; i++) sec_boot[i] = (uint8_t)hdr[i];
        write_sector_log_drive(has_target, drive_bits, target_letter, part_base_lba + 1U,
                               "VerBOOT + Kernel Slot", sec_boot);
    } else {
        terminal_write("  [SKIP] VerBOOT sector skipped per Q3.\n");
    }

    uint8_t sec_ksrc[512];
    for (int i = 0; i < 512; i++) sec_ksrc[i] = 0;
    for (int i = 0; sys_kernel_c[i] && i < 510; i++) sec_ksrc[i] = (uint8_t)sys_kernel_c[i];
    write_sector_log_drive(has_target, drive_bits, target_letter, part_base_lba + 2U,
                           "Snapshot of kernel.c", sec_ksrc);

    uint8_t sec_bsrc[512];
    for (int i = 0; i < 512; i++) sec_bsrc[i] = 0;
    for (int i = 0; sys_boot_s[i] && i < 510; i++) sec_bsrc[i] = (uint8_t)sys_boot_s[i];
    write_sector_log_drive(has_target, drive_bits, target_letter, part_base_lba + 3U,
                           "Snapshot of boot.s", sec_bsrc);

    if (apps_choice == 'y') {
        const char* starter[3] = { "mario", "flappy", "frogger" };
        for (int s = 0; s < 3; s++) {
            for (size_t i = 0; i < COCOA_APP_COUNT; i++) {
                if (mf_strcmp(cocoa_apps[i].name, starter[s]) == 0) {
                    cocoa_apps[i].installed = true;
                    terminal_write("  [COCOA] Pre-installed starter app: ");
                    terminal_write(starter[s]);
                    terminal_write("\n");
                }
            }
        }
    }

    terminal_write("[LOG 6/6] Syncing filesystem state & finalizing installation...\n");
    mf_sleep_ms(100U);

    terminal_write_color(
        "+----------------------------------------------------------------------+\n"
        "|  INSTALL COMPLETE: Partition formatted, sectors verified & synced.   |\n"
        "+----------------------------------------------------------------------+\n",
        BLUE_FG
    );
}

static void cmd_cocoa_list(void) {
    print_ascii_logo("cocoa");
    terminal_write("=== COCOA APP STORE (GUI GAMES, 3D & OFFICE) ===\n");
    terminal_write("Install: pkginstall zed cocoa <app> | Run: run <app>\n");
    for (size_t i = 0; i < COCOA_APP_COUNT; i++) {
        terminal_write("  - ");
        terminal_write(cocoa_apps[i].name);
        terminal_write(" (");
        terminal_write(cocoa_apps[i].kind);
        terminal_write("/");
        terminal_write(cocoa_apps[i].category);
        terminal_write(") : ");
        terminal_write(cocoa_apps[i].installed ? "INSTALLED" : "available");
        terminal_write("\n");
    }
}

static void cmd_installed_apps(void) {
    terminal_write("Installed Cocoa apps:\n");
    int count = 0;
    for (size_t i = 0; i < COCOA_APP_COUNT; i++) {
        if (cocoa_apps[i].installed) {
            terminal_write("  * ");
            terminal_write(cocoa_apps[i].name);
            terminal_write("\n");
            count++;
        }
    }
    if (count == 0) {
        terminal_write("  (none yet - run 'pkginstall zed cocoa <app>')\n");
    }
}

static void cmd_pkginstall_zed_cocoa(const char* app_name) {
    if (!app_name || app_name[0] == '\0') {
        terminal_write("Usage: pkginstall zed cocoa <app>\n");
        return;
    }
    for (size_t i = 0; i < COCOA_APP_COUNT; i++) {
        if (mf_strcmp(cocoa_apps[i].name, app_name) == 0) {
            cocoa_apps[i].installed = true;
            terminal_write("[COCOA] pkginstall zed cocoa ");
            terminal_write(app_name);
            terminal_write(" -> INSTALLED.\n");
            if (cocoa_apps[i].is_doom) {
                run_doom_mirage();
            }
            return;
        }
    }
    terminal_write("[COCOA] Unknown app '");
    terminal_write(app_name);
    terminal_write("'. Type 'cocoa' to list apps.\n");
}

static void cmd_run_cocoa_app(const char* app_name) {
    for (size_t i = 0; i < COCOA_APP_COUNT; i++) {
        if (mf_strcmp(cocoa_apps[i].name, app_name) == 0) {
            if (!cocoa_apps[i].installed) {
                terminal_write("[COCOA] App not installed yet. Run: pkginstall zed cocoa ");
                terminal_write(app_name);
                terminal_write("\n");
                return;
            }
            if (cocoa_apps[i].is_doom) {
                run_doom_mirage();
                return;
            }
            if (mf_strcmp(app_name, "mario") == 0) { play_mario_gui(); return; }
            if (mf_strcmp(app_name, "smb") == 0) { play_smb_gui("COCOA GUI: SUPER MARIO BROS"); return; }
            if (mf_strcmp(app_name, "supermariobros") == 0) { play_smb_gui("COCOA GUI: SUPER MARIO BROS"); return; }
            if (mf_strcmp(app_name, "codearom") == 0) { play_codearom_gui(); return; }
            if (mf_strcmp(app_name, "minecraft") == 0) { play_minecraft_gui(); return; }
            if (mf_strcmp(app_name, "breakout") == 0) { play_breakout_gui(); return; }
            if (mf_strcmp(app_name, "galaga") == 0) { play_galaga_gui(); return; }
            if (mf_strcmp(app_name, "flappy") == 0) { play_flappy_gui(); return; }
            if (mf_strcmp(app_name, "cube3d") == 0) { play_cube3d_gui(); return; }
            if (mf_strcmp(app_name, "snake") == 0) { play_snake_gui(); return; }
            if (mf_strcmp(app_name, "pong") == 0) { play_pong_gui(); return; }
            if (mf_strcmp(app_name, "mines") == 0) { play_mines_gui(); return; }
            if (mf_strcmp(app_name, "invaders") == 0) { play_invaders_gui(); return; }
            if (mf_strcmp(app_name, "tetris") == 0) { play_tetris_gui(); return; }
            if (mf_strcmp(app_name, "asteroids") == 0) { play_asteroids_gui(); return; }
            if (mf_strcmp(app_name, "frogger") == 0) { play_frogger_gui(); return; }
            if (mf_strcmp(app_name, "doodle") == 0) { play_doodle_gui(); return; }
            if (mf_strcmp(app_name, "highway") == 0) { play_highway_gui(); return; }
            if (mf_strcmp(app_name, "simon") == 0) { play_simon_gui(); return; }

            terminal_write("[COCOA ");
            terminal_write(cocoa_apps[i].kind);
            terminal_write("] Running ");
            terminal_write(app_name);
            terminal_write("...\n");
            if (mf_strcmp(app_name, "writer") == 0) {
                terminal_write("  Darnux Writer: Document ready (use 'edit kernel.c' or 'append' to edit text).\n");
            } else if (mf_strcmp(app_name, "calc") == 0) {
                terminal_write("  Darnux Calc: Grid A1..D10 initialized (2+2=4, 16*32=512).\n");
            } else if (mf_strcmp(app_name, "slides") == 0) {
                terminal_write("  Darnux Slides: Slide 1/1 [Darnux-Kernel + Darwin VerBOOT].\n");
            } else if (mf_strcmp(app_name, "notes") == 0) {
                terminal_write("  Darnux Notes: Scratchpad active.\n");
            } else {
                terminal_write("  Darnux Game Engine: Started ");
                terminal_write(app_name);
                terminal_write(" [Score: 0000 | Lives: 3].\n");
            }
            return;
        }
    }
    terminal_write("[COCOA] Unknown app '");
    terminal_write(app_name);
    terminal_write("'.\n");
}

static char* get_sysfile_buf(const char* name) {
    if (mf_strcmp(name, "kernel.c") == 0) return sys_kernel_c;
    if (mf_strcmp(name, "boot.s") == 0) return sys_boot_s;
    if (mf_strcmp(name, "linker.ld") == 0) return sys_linker_ld;
    return NULL;
}

static void cmd_lsfiles(void) {
    terminal_write("Files:\n");
    if (!mirage_is_kernel_c_missing()) terminal_write("  kernel.c\n");
    terminal_write("  boot.s (boot devices)\n  linker.ld\n");
}

static void cmd_tree(void) {
    terminal_write(
        "/ (Darnux-Kernel)\n"
        "|-- boot.s       [Darwin VerBOOT & boot devices]\n"
    );
    if (!mirage_is_kernel_c_missing()) {
        terminal_write("|-- kernel.c     [VGA console, PS/2 & shell]\n");
    }
    terminal_write(
        "|-- linker.ld    [i386 0x00100000 layout]\n"
        "`-- /cocoa       [mario, smb, supermariobros, codearom, minecraft, breakout, galaga, flappy, snake, pong, mines, invaders, tetris, asteroids, cube3d, frogger, doodle, highway, simon]\n"
    );
}

static void cmd_wc_file(const char* name) {
    char* buf = get_sysfile_buf(name);
    if (!buf) {
        terminal_write("Usage: wc <kernel.c|boot.s|linker.ld>\n");
        return;
    }
    uint32_t lines = 0, bytes = (uint32_t)mf_strlen(buf);
    for (uint32_t i = 0; i < bytes; i++) {
        if (buf[i] == '\n') lines++;
    }
    terminal_write(name);
    terminal_write(": ");
    print_uint(lines);
    terminal_write(" lines, ");
    print_uint(bytes);
    terminal_write(" bytes\n");
}

static void cmd_findstr(const char* needle) {
    if (!needle || needle[0] == '\0') {
        terminal_write("Usage: findstr <text>\n");
        return;
    }
    const char* names[3] = { "kernel.c", "boot.s", "linker.ld" };
    char* bufs[3] = { sys_kernel_c, sys_boot_s, sys_linker_ld };
    for (int i = 0; i < 3; i++) {
        if (mf_contains_sub(bufs[i], needle)) {
            terminal_write("  match in ");
            terminal_write(names[i]);
            terminal_write("\n");
        }
    }
}

static void cmd_replace_file(const char* rest) {
    char fname[32], old_s[64], new_s[64];
    int p = 0, k = 0;
    while (rest[p] && rest[p] != ' ' && k < 31) fname[k++] = rest[p++];
    fname[k] = '\0';
    while (rest[p] == ' ') p++;

    k = 0;
    while (rest[p] && rest[p] != ' ' && k < 63) old_s[k++] = rest[p++];
    old_s[k] = '\0';
    while (rest[p] == ' ') p++;

    k = 0;
    while (rest[p] && k < 63) new_s[k++] = rest[p++];
    new_s[k] = '\0';

    char* buf = get_sysfile_buf(fname);
    if (!buf || old_s[0] == '\0') {
        terminal_write("Usage: replace <kernel.c|boot.s|linker.ld> <old> <new>\n");
        return;
    }

    int olen = mf_strlen(old_s);
    int nlen = mf_strlen(new_s);
    char out[1024];
    int o = 0, i = 0;
    bool replaced = false;

    while (buf[i] != '\0' && o < 1020) {
        if (mf_strncmp(buf + i, old_s, olen) == 0 && (o + nlen < 1020)) {
            mf_strcpy(out + o, new_s);
            o += nlen;
            i += olen;
            replaced = true;
        } else {
            out[o++] = buf[i++];
        }
    }
    out[o] = '\0';
    mf_strcpy(buf, out);
    terminal_write(replaced ? "[FILE] Replaced text.\n" : "[FILE] Target text not found.\n");
}

static void cmd_cat_file(const char* name) {
    char* buf = get_sysfile_buf(name);
    if (!buf) {
        terminal_write("Unknown file. Try: kernel.c, boot.s, linker.ld\n");
        return;
    }
    terminal_write("--- ");
    terminal_write(name);
    terminal_write(" ---\n");
    terminal_write(buf);
    terminal_write("\n");
}

static void cmd_clear_file(const char* name) {
    char* buf = get_sysfile_buf(name);
    if (!buf) {
        terminal_write("Unknown file. Try: kernel.c, boot.s, linker.ld\n");
        return;
    }
    buf[0] = '\0';
    if (mf_strcmp(name, "kernel.c") == 0) {
        mirage_trigger_panic("kernel.c was deleted from the VM filesystem");
    }
    terminal_write("[FILE] Cleared ");
    terminal_write(name);
    terminal_write(".\n");
}

static void split_file_and_text(const char* arg, char* fname_out, size_t fname_cap, const char** text_out) {
    size_t i = 0;
    while (arg[i] && arg[i] != ' ' && i + 1 < fname_cap) {
        fname_out[i] = arg[i];
        i++;
    }
    fname_out[i] = '\0';
    while (arg[i] == ' ') i++;
    *text_out = arg + i;
}

static void cmd_append_file(const char* arg) {
    char fname[32];
    const char* text = "";
    split_file_and_text(arg, fname, sizeof(fname), &text);
    char* buf = get_sysfile_buf(fname);
    if (!buf) {
        terminal_write("Usage: append <kernel.c|boot.s|linker.ld> <line>\n");
        return;
    }
    int cur = mf_strlen(buf);
    int add = mf_strlen(text);
    if (cur + add + 2 >= 1024) {
        terminal_write("[FILE] Buffer full.\n");
        return;
    }
    mf_strcpy(buf + cur, text);
    mf_strcpy(buf + cur + add, "\n");
    terminal_write("[FILE] Appended line to ");
    terminal_write(fname);
    terminal_write(".\n");
}

static void cmd_writefile(const char* arg) {
    char fname[32];
    const char* text = "";
    split_file_and_text(arg, fname, sizeof(fname), &text);
    char* buf = get_sysfile_buf(fname);
    if (!buf) {
        terminal_write("Usage: writefile <kernel.c|boot.s|linker.ld> <line>\n");
        return;
    }
    int add = mf_strlen(text);
    if (add + 2 >= 1024) {
        terminal_write("[FILE] Line too long.\n");
        return;
    }
    mf_strcpy(buf, text);
    mf_strcpy(buf + add, "\n");
    terminal_write("[FILE] Overwrote ");
    terminal_write(fname);
    terminal_write(".\n");
}

static void cmd_edit_boot_devices(void) {
    static const char* devs[4] = {
        "hda (ATA LBA28 / APFS)",
        "cdrom (ATAPI ISO9660)",
        "apfs-part1 (LBA 2048)",
        "netboot (PXE / QEMU)"
    };
    int idx = 0;
    for (int i = 0; i < 4; i++) {
        if (mf_strcmp(boot_device, devs[i]) == 0) idx = i;
    }

    terminal_write("=== EDIT BOOT DEVICES (boot.s) ===\n");
    terminal_write("Current boot device: ");
    terminal_write(boot_device);
    terminal_write("\nPick boot device (1-4), or type extra lines for boot.s (/save or /cancel):\n");
    for (int i = 0; i < 4; i++) {
        terminal_write("  ");
        print_uint((uint32_t)(i + 1));
        terminal_write(") ");
        terminal_write(devs[i]);
        terminal_write("\n");
    }

    char draft[1024];
    mf_strcpy(draft, sys_boot_s);

    while (1) {
        char line[128];
        int pos = 0;
        terminal_write("boot.s> ");
        while (1) {
            uint8_t sc = mf_poll_scancode_blocking();
            if (sc & 0x80) continue;
            if (sc == 0x1C) {
                line[pos] = '\0';
                terminal_write("\n");
                break;
            } else if (sc == 0x0E) {
                if (pos > 0) {
                    pos--;
                    terminal_write("\b \b");
                }
            } else {
                char ch = mf_scancode_to_ascii(sc);
                if (ch && pos < 126) {
                    line[pos++] = ch;
                    char out[2] = { ch, '\0' };
                    terminal_write(out);
                }
            }
        }

        if (mf_strcmp(line, "/cancel") == 0) {
            terminal_write("[BOOT.S] Cancelled.\n");
            return;
        }
        if (mf_strcmp(line, "/save") == 0) {
            mf_strcpy(sys_boot_s, draft);
            terminal_write("[BOOT.S] Saved boot device: ");
            terminal_write(boot_device);
            terminal_write("\n");
            return;
        }
        if (mf_strcmp(line, "1") == 0 || mf_strcmp(line, "2") == 0 ||
            mf_strcmp(line, "3") == 0 || mf_strcmp(line, "4") == 0) {
            idx = line[0] - '1';
            mf_strcpy(boot_device, devs[idx]);
            terminal_write("[BOOT.S] Active boot device set to: ");
            terminal_write(boot_device);
            terminal_write(" (type /save to keep or /cancel)\n");
            continue;
        }

        int cur_len = mf_strlen(draft);
        int add_len = mf_strlen(line);
        if (cur_len + add_len + 2 < 1024) {
            mf_strcpy(draft + cur_len, line);
            mf_strcpy(draft + cur_len + add_len, "\n");
            terminal_write("[BOOT.S] Appended line (/save or /cancel).\n");
        }
    }
}

static void cmd_edit_file(const char* name) {
    if (mf_strcmp(name, "boot.s") == 0) {
        cmd_edit_boot_devices();
        return;
    }

    char* buf = get_sysfile_buf(name);
    if (!buf) {
        terminal_write("Unknown file. Try: kernel.c, boot.s, linker.ld\n");
        return;
    }

    terminal_write("=== EDITING ");
    terminal_write(name);
    terminal_write(" (Type line + Enter, /save to keep, /cancel to abort) ===\n");

    char draft[1024];
    mf_strcpy(draft, buf);

    while (1) {
        char line[128];
        int pos = 0;
        terminal_write("> ");
        while (1) {
            uint8_t sc = mf_poll_scancode_blocking();
            if (sc & 0x80) continue;
            if (sc == 0x1C) {
                line[pos] = '\0';
                terminal_write("\n");
                break;
            } else if (sc == 0x0E) {
                if (pos > 0) {
                    pos--;
                    terminal_write("\b \b");
                }
            } else {
                char ch = mf_scancode_to_ascii(sc);
                if (ch && pos < 126) {
                    line[pos++] = ch;
                    char out[2] = { ch, '\0' };
                    terminal_write(out);
                }
            }
        }

        if (mf_strcmp(line, "/cancel") == 0) {
            terminal_write("[EDIT] Cancelled without saving.\n");
            return;
        }
        if (mf_strcmp(line, "/save") == 0) {
            mf_strcpy(buf, draft);
            terminal_write("[EDIT] Saved ");
            terminal_write(name);
            terminal_write(".\n");
            return;
        }

        int cur_len = mf_strlen(draft);
        int add_len = mf_strlen(line);
        if (cur_len + add_len + 2 < 1024) {
            mf_strcpy(draft + cur_len, line);
            mf_strcpy(draft + cur_len + add_len, "\n");
            terminal_write("[EDIT] Appended line (/save or /cancel).\n");
        } else {
            terminal_write("[EDIT] Buffer full (/save or /cancel).\n");
        }
    }
}

bool mirage_handle_command(const char* raw_cmd) {
    while (*raw_cmd == ' ') raw_cmd++;
    if (*raw_cmd == '\0') return false;

    cmd_counter++;
    if (mf_strlen(raw_cmd) < 128) mf_strcpy(last_cmd, raw_cmd);

    if (mf_strcmp(raw_cmd, "darnux?news") == 0 || mf_strcmp(raw_cmd, "news") == 0) {
        cmd_darnux_news();
        return true;
    }
    if (mf_strcmp(raw_cmd, "uname") == 0) {
        terminal_write("Darnux-Kernel i386 Darwin-VerBOOT freestanding\n");
        return true;
    }
    if (mf_strcmp(raw_cmd, "ver") == 0) {
        terminal_write("Darnux-Kernel v1.0 (MirageOSD lineage) | Darwin VerBOOT\n");
        return true;
    }
    if (mf_strcmp(raw_cmd, "uptime") == 0 || mf_strcmp(raw_cmd, "mem") == 0) {
        terminal_write("Commands run: ");
        print_uint(cmd_counter);
        terminal_write(" | Last cmd: ");
        terminal_write(last_cmd);
        terminal_write(" | RAM: 64MB QEMU\n");
        return true;
    }
    if (mf_strncmp(raw_cmd, "echo ", 5) == 0) {
        terminal_write(raw_cmd + 5);
        terminal_write("\n");
        return true;
    }
    if (mf_strcmp(raw_cmd, "panic") == 0) {
        mirage_trigger_panic("Simulated Darnux-Kernel trap #0D (manual panic command)");
        return true;
    }
    if (mf_strcmp(raw_cmd, "fastfetch") == 0) {
        cmd_fastfetch();
        return true;
    }
    if (mf_strcmp(raw_cmd, "ascii") == 0) {
        print_ascii_logo("darnux");
        return true;
    }
    if (mf_strncmp(raw_cmd, "ascii ", 6) == 0) {
        print_ascii_logo(raw_cmd + 6);
        return true;
    }
    if (mf_strcmp(raw_cmd, "disks") == 0 || mf_strcmp(raw_cmd, "partinfo") == 0 || mf_strcmp(raw_cmd, "apfsinfo") == 0) {
        cmd_disks_and_apfs(false);
        return true;
    }
    if (mf_strcmp(raw_cmd, "apfsdump") == 0) {
        cmd_apfsdump();
        return true;
    }
    if (mf_strcmp(raw_cmd, "formatapfs") == 0) {
        cmd_disks_and_apfs(true);
        return true;
    }
    if (mf_strcmp(raw_cmd, "installkernel") == 0) {
        cmd_install_kernel_partition();
        return true;
    }
    if (mf_strcmp(raw_cmd, "cocoa") == 0 || mf_strcmp(raw_cmd, "pkglist") == 0 || mf_strcmp(raw_cmd, "apps") == 0) {
        cmd_cocoa_list();
        return true;
    }
    if (mf_strcmp(raw_cmd, "installed") == 0) {
        cmd_installed_apps();
        return true;
    }
    if (mf_strncmp(raw_cmd, "pkginstall zed cocoa ", 21) == 0) {
        cmd_pkginstall_zed_cocoa(raw_cmd + 21);
        return true;
    }
    if (mf_strncmp(raw_cmd, "run ", 4) == 0) {
        cmd_run_cocoa_app(raw_cmd + 4);
        return true;
    }
    if (mf_strcmp(raw_cmd, "lsfiles") == 0) {
        cmd_lsfiles();
        return true;
    }
    if (mf_strcmp(raw_cmd, "tree") == 0) {
        cmd_tree();
        return true;
    }
    if (mf_strncmp(raw_cmd, "wc ", 3) == 0) {
        cmd_wc_file(raw_cmd + 3);
        return true;
    }
    if (mf_strncmp(raw_cmd, "findstr ", 8) == 0) {
        cmd_findstr(raw_cmd + 8);
        return true;
    }
    if (mf_strncmp(raw_cmd, "replace ", 8) == 0) {
        cmd_replace_file(raw_cmd + 8);
        return true;
    }
    if (mf_strncmp(raw_cmd, "edit ", 5) == 0) {
        cmd_edit_file(raw_cmd + 5);
        return true;
    }
    if (mf_strncmp(raw_cmd, "cat ", 4) == 0) {
        cmd_cat_file(raw_cmd + 4);
        return true;
    }
    if (mf_strncmp(raw_cmd, "append ", 7) == 0) {
        cmd_append_file(raw_cmd + 7);
        return true;
    }
    if (mf_strncmp(raw_cmd, "writefile ", 10) == 0) {
        cmd_writefile(raw_cmd + 10);
        return true;
    }
    if (mf_strncmp(raw_cmd, "clearfile ", 10) == 0) {
        cmd_clear_file(raw_cmd + 10);
        return true;
    }
    if (mf_strncmp(raw_cmd, "rm ", 3) == 0) {
        cmd_clear_file(raw_cmd + 3);
        return true;
    }
    if (mf_strcmp(raw_cmd, "help") == 0) {
        terminal_write(
            "Darnux-Kernel commands:\n"
            "  darnux?news / news / uname / ver / uptime / mem / echo <txt> / panic\n"
            "  fastfetch / ascii [darnux|cocoa] / tree\n"
            "  disks / partinfo / apfsinfo / apfsdump / formatapfs / installkernel\n"
            "  cocoa / apps / pkglist / installed / pkginstall zed cocoa <app> / run <app>\n"
            "  lsfiles / cat / edit / append / writefile / clearfile / rm / replace / wc / findstr\n"
        );
        return true;
    }
    return false;
}

void mirage_boot_entry(void) {
    int choice = mirage_grub_menu();
    mf_play_boot_chime();
    if (choice == 0) {
        mirage_verbose_boot_10s();
    } else if (choice == 2) {
        cmd_cocoa_list();
    } else if (choice == 3) {
        cmd_install_kernel_partition();
    }

    print_etched_shell_banner();
    cmd_fastfetch();
}