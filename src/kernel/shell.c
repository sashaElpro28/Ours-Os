/* SPDX-License-Identifier: GPL-2.0-only */

#include "shell.h"
#include "serial.h"
#include "keyboard.h"
#include "cpu.h"
#include "video.h"
#include "fat.h"

#include <stdbool.h>
#include <stdint.h>

static char shell_line[SHELL_MAX_LINE + 1];
static uint32_t shell_pos = 0u;
static uint64_t shell_line_y = 140u;

static void shell_putc(char c) {
    if (c == '\n') {
        shell_line_y += 12u;
        serial_write("\n");
    } else {
        video_draw_char(40, shell_line_y, c, 0xFFFFFF, 0xFFFFFFFFu);
        serial_write(&c);
    }
}

static void shell_print(const char *text) {
    while (*text != '\0') {
        shell_putc(*text);
        ++text;
    }
}

static void shell_print_line(const char *text) {
    shell_print(text);
    shell_putc('\n');
}

static void shell_clear_line(void) {
    /* Efface la ligne actuelle en redessinant avec le fond. */
    video_draw_rect(40, shell_line_y, (uint64_t)SHELL_MAX_LINE * 9u, 12u, 0x00222244);
    shell_pos = 0u;
    shell_line[0] = '\0';
}

static void shell_prompt(void) {
    shell_line_y += 12u;
    shell_print("OurOS> ");
}

/* Comparaison de chaînes simple (évite string.h). */
static bool shell_strcmp(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) return false;
        ++a;
        ++b;
    }
    return *a == *b;
}

static void shell_process_command(void) {
    if (shell_pos == 0u) {
        shell_prompt();
        return;
    }

    shell_line[shell_pos] = '\0';

    if (shell_strcmp(shell_line, "help")) {
        shell_print_line("Commandes disponibles :");
        shell_print_line("  help    - affiche cette aide");
        shell_print_line("  ls      - liste les fichiers du disque");
        shell_print_line("  clear   - efface l'écran");
        shell_print_line("  reboot  - redémarre le système");
    } else if (shell_strcmp(shell_line, "ls")) {
        shell_print_line("Fichiers sur le disque :");
        struct fat_file *files = fat_get_files();
        uint32_t count = fat_get_file_count();
        if (count == 0u) {
            shell_print_line("  (aucun fichier)");
        } else {
            for (uint32_t i = 0; i < count; ++i) {
                char line[80];
                uint32_t pos = 0;
                for (uint32_t j = 0; j < FAT_MAX_FILENAME && files[i].name[j] != '\0'; ++j) {
                    line[pos++] = files[i].name[j];
                }
                bool has_ext = false;
                for (uint32_t j = 0; j < 3u && files[i].extension[j] != '\0'; ++j) {
                    if (!has_ext) { line[pos++] = '.'; has_ext = true; }
                    line[pos++] = files[i].extension[j];
                }
                line[pos++] = ' ';
                line[pos++] = '(';
                char size_buf[12];
                uint32_t s = files[i].size;
                uint32_t slen = 0;
                if (s == 0u) { size_buf[slen++] = '0'; } else {
                    while (s > 0u) { size_buf[slen++] = (char)('0' + s % 10u); s /= 10u; }
                }
                while (slen > 0u) { line[pos++] = size_buf[--slen]; }
                line[pos++] = ')';
                line[pos] = '\0';
                shell_print("  ");
                shell_print(line);
                shell_putc('\n');
            }
        }
    } else if (shell_strcmp(shell_line, "clear")) {
        video_clear(0x00222244);
        video_draw_title_bar("OurOS Shell", 0xFFFFFF, 0x004488);
        shell_line_y = 100u;
    } else if (shell_strcmp(shell_line, "reboot")) {
        shell_print_line("Redémarrage...");
        cpu_disable_interrupts();
        cpu_out8(0x64u, 0xFEu);
        for (;;) {
            cpu_halt();
        }
    } else if (shell_strcmp(shell_line, "usermode")) {
        shell_print_line("Bascule en mode utilisateur (anneau 3)...");
        shell_print_line("Appel système SYSCALL_ENTER_USER");
        /* L'utilisateur doit appeler int 0x80 avec eax=5 depuis son propre code. */
        shell_print_line("Utilisez int 0x80, eax=5 depuis un programme utilisateur.");
    } else {
        shell_print("Commande inconnue: ");
        shell_print(shell_line);
        shell_putc('\n');
    }

    shell_clear_line();
    shell_prompt();
}

/* Mapping scancode -> caractère (maj/minuscules non gérées pour l'instant). */
static char shell_scancode_to_char(uint8_t scancode) {
    /* Scancodes make codes pour les touches alphanumériques communes. */
    switch (scancode) {
        case 0x02: return '1';
        case 0x03: return '2';
        case 0x04: return '3';
        case 0x05: return '4';
        case 0x06: return '5';
        case 0x07: return '6';
        case 0x08: return '7';
        case 0x09: return '8';
        case 0x0A: return '9';
        case 0x0B: return '0';
        case 0x0C: return '-';
        case 0x0D: return '=';
        case 0x0E: return '\b'; /* Backspace */
        case 0x0F: return '\t';  /* Tab */
        case 0x10: return 'q';
        case 0x11: return 'w';
        case 0x12: return 'e';
        case 0x13: return 'r';
        case 0x14: return 't';
        case 0x15: return 'y';
        case 0x16: return 'u';
        case 0x17: return 'i';
        case 0x18: return 'o';
        case 0x19: return 'p';
        case 0x1A: return '[';
        case 0x1B: return ']';
        case 0x1C: return '\n'; /* Enter */
        case 0x1E: return 'a';
        case 0x1F: return 's';
        case 0x20: return 'd';
        case 0x21: return 'f';
        case 0x22: return 'g';
        case 0x23: return 'h';
        case 0x24: return 'j';
        case 0x25: return 'k';
        case 0x26: return 'l';
        case 0x27: return ';';
        case 0x28: return '\'';
        case 0x29: return '`';
        case 0x2A: return 0;  /* Shift gauche */
        case 0x2C: return 'z';
        case 0x2D: return 'x';
        case 0x2E: return 'c';
        case 0x2F: return 'v';
        case 0x30: return 'b';
        case 0x31: return 'n';
        case 0x32: return 'm';
        case 0x33: return ',';
        case 0x34: return '.';
        case 0x35: return '/';
        case 0x36: return 0;  /* Shift droit */
        case 0x39: return ' '; /* Espace */
        default:   return 0;
    }
}

__attribute__((noreturn)) void shell_start(void) {
    video_clear(0x00222244);
    video_draw_title_bar("OurOS Shell", 0xFFFFFF, 0x004488);
    shell_line_y = 100u;
    shell_print_line("Bienvenue sur OurOS x86-64");
    shell_print_line("Tapez 'help' pour la liste des commandes.");
    shell_prompt();

    for (;;) {
        __asm__ volatile ("hlt");

        while (keyboard_has_scancode()) {
            uint8_t scancode = keyboard_read_scancode();

            /* Ignore les break codes (touche relâchée, bit 7 set). */
            if ((scancode & 0x80u) != 0u) {
                continue;
            }

            /* Shift gauche/droit : ignorer pour l'instant. */
            if (scancode == 0x2Au || scancode == 0x36u) {
                continue;
            }

            char c = shell_scancode_to_char(scancode);

            if (c == '\b') {
                /* Backspace : efface le dernier caractère. */
                if (shell_pos > 0u) {
                    --shell_pos;
                    shell_line[shell_pos] = '\0';
                    video_draw_char(40 + shell_pos * 9u, shell_line_y, ' ',
                                    0xFFFFFF, 0x00222244);
                }
            } else if (c == '\n') {
                /* Entrée : exécute la commande. */
                shell_putc('\n');
                shell_process_command();
            } else if (c != 0 && shell_pos < SHELL_MAX_LINE) {
                /* Caractère normal : ajoute à la ligne. */
                shell_line[shell_pos++] = c;
                shell_line[shell_pos] = '\0';
                video_draw_char(40 + (shell_pos - 1u) * 9u, shell_line_y, c,
                                0xFFFFFF, 0x00222244);
            }
        }
    }
}
