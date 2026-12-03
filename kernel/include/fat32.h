#ifndef CARSONOS_FAT32_H
#define CARSONOS_FAT32_H
#include <stdint.h>
int fs_init(void);
int fs_is_mounted(void);
int fs_read_file(const char *path,uint8_t *buffer,uint32_t capacity,uint32_t *size_out);
typedef void (*fs_write_progress_fn)(uint32_t completed,uint32_t total);
void fs_set_write_progress_hook(fs_write_progress_fn hook);
int fs_write_file(const char *path,const uint8_t *buffer,uint32_t size);
int fs_make_dir(const char *path);
uint32_t fs_volume_sectors(void);
const char *fs_status(void);
int fs_format_fat32(void);
#endif
