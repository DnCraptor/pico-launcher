#pragma once
struct FATFS {int unused;};
enum FRESULT {FR_OK, FR_DISK_ERR};
FRESULT f_mount(FATFS*, const char*, int);
