#ifndef CARSONOS_DISK_H
#define CARSONOS_DISK_H

#include <stdint.h>

typedef void (*disk_output_fn)(const char *message, unsigned row, uint32_t color);

/* Read-only inventory of the ATA primary-master disk and its MBR partitions. */
void disk_command(unsigned argc, char *argv[], disk_output_fn output,
                  uint32_t accent, uint32_t text, uint32_t muted);

#endif
