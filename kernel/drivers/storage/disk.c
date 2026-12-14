#include <stdint.h>
#include "../../include/ata.h"
#include "../../include/arch.h"
#include "../../include/disk.h"

#define SECTOR_SIZE 512u
#define MBR_PARTITIONS 4u

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void number(char *out, uint32_t value)
{
    char tmp[11];
    unsigned n = 0;
    if (!value) {
        out[0] = '0';
        out[1] = 0;
        return;
    }
    while (value && n < sizeof(tmp)) {
        tmp[n++] = (char)('0' + value % 10u);
        value /= 10u;
    }
    unsigned i = 0;
    while (n) out[i++] = tmp[--n];
    out[i] = 0;
}

static void partition_line(char *out, unsigned index, uint8_t type,
                           uint32_t start, uint32_t count)
{
    static const char hex[] = "0123456789ABCDEF";
    char a[11], b[11];
    number(a, start);
    number(b, count);
    unsigned n = 0;
    const char prefix[] = "PART ";
    for (unsigned i = 0; i < sizeof(prefix) - 1; ++i) out[n++] = prefix[i];
    out[n++] = (char)('1' + index);
    out[n++] = ' ';
    out[n++] = 'T';
    out[n++] = 'Y';
    out[n++] = 'P';
    out[n++] = 'E';
    out[n++] = ' ';
    out[n++] = hex[type >> 4];
    out[n++] = hex[type & 15u];
    out[n++] = ' ';
    out[n++] = 'L';
    out[n++] = 'B';
    out[n++] = 'A';
    out[n++] = ' ';
    for (unsigned i = 0; a[i]; ++i) out[n++] = a[i];
    out[n++] = ' ';
    out[n++] = 'S';
    out[n++] = 'E';
    out[n++] = 'C';
    out[n++] = 'T';
    out[n++] = ' ';
    for (unsigned i = 0; b[i]; ++i) out[n++] = b[i];
    out[n] = 0;
}

void disk_command(unsigned argc, char *argv[], disk_output_fn output,
                  uint32_t accent, uint32_t text, uint32_t muted)
{
    if (!output) return;
    const char *sub = argc > 1 ? argv[1] : "list";

    if (!ata_is_ready()) {
        output("NO ATA PRIMARY-MASTER DISK DETECTED", 0, muted);
        output("ONLY THE PRIMARY-MASTER PIO DEVICE IS SUPPORTED", 1, text);
        return;
    }

    if (sub[0] == 'f' || sub[0] == 'F') {
        output("DISK FORMATTING IS NOT ENABLED", 0, muted);
        output("CURRENT DRIVER EXPOSES ONLY THE PRIMARY-MASTER DISK", 1, text);
        output("THAT MAY BE THE OS BOOT DISK; REFUSING TO ERASE IT", 2, muted);
        output("READ-ONLY DISK INVENTORY IS AVAILABLE: DISK LIST", 3, accent);
        return;
    }

    if (sub[0] != 'l' && sub[0] != 'L' &&
        sub[0] != 'i' && sub[0] != 'I') {
        output("USAGE: DISK [LIST|INFO|FORMAT]", 0, muted);
        output("LIST AND INFO ARE READ-ONLY", 1, text);
        return;
    }

    uint32_t sectors = ata_sector_count();
    char capacity[11];
    number(capacity, sectors);
    output("ATA PRIMARY-MASTER DISK", 0, accent);
    output("INTERFACE: LEGACY ATA PIO / LBA28", 1, text);
    output("SECTOR SIZE: 512 BYTES", 2, text);
    output("SECTOR COUNT:", 3, text);
    output(capacity, 4, accent);

    if (sub[0] == 'i' || sub[0] == 'I') return;

    uint8_t mbr[SECTOR_SIZE];
    if (!ata_read_sector(0, mbr)) {
        output("MBR READ FAILED", 5, muted);
        return;
    }
    if (mbr[510] != 0x55 || mbr[511] != 0xAA) {
        output("NO VALID MBR SIGNATURE; PARTITION TABLE UNKNOWN", 5, muted);
        return;
    }

    unsigned shown = 0;
    for (unsigned i = 0; i < MBR_PARTITIONS; ++i) {
        const uint8_t *p = mbr + 446u + i * 16u;
        uint8_t type = p[4];
        uint32_t start = le32(p + 8);
        uint32_t count = le32(p + 12);
        if (!type || !count) continue;
        if (start >= sectors || count > sectors - start) {
            output("PARTITION ENTRY EXCEEDS DISK CAPACITY", 5 + shown, muted);
            ++shown;
            continue;
        }
        char line[64];
        partition_line(line, i, type, start, count);
        output(line, 5 + shown, text);
        ++shown;
        if (shown == 3) break;
    }
    if (!shown) output("NO NON-EMPTY MBR PARTITIONS FOUND", 5, muted);
    output("DISK LIST IS READ-ONLY; NO SECTORS WERE CHANGED", 8, muted);
}
