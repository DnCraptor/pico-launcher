#ifndef CLASSIC_HANDHELDS_LAUNCHER_HANDOFF_H
#define CLASSIC_HANDHELDS_LAUNCHER_HANDOFF_H

#include <stdint.h>
#include <stddef.h>

/* Scratch 0..3: signature, command, argument, check. Scratch 4..7 are SDK/ROM. */
#define CH_HANDOFF_MAGIC 0x324C4843u /* CHL2 */
#define CH_HANDOFF_FLASH 1u
#define CH_HANDOFF_ENTER_MENU 2u
#define CH_HANDOFF_MENU_READY 3u
#define CH_HANDOFF_OWNER_READY 4u
#define CH_HANDOFF_OWNER_MENU_READY 5u
/* From an application to itself across a reset: copy the embedded Resident to
 * the high flash, then flash the requested UF2. The argument is the path hash,
 * as for FLASH. OVER: the user agreed to lose unidentified high data. */
#define CH_HANDOFF_INSTALL 6u
#define CH_HANDOFF_INSTALL_OVER 7u
#define CH_HANDOFF_PATH_MAX 255u
#define CH_HANDOFF_REQUEST_FILE "/.ch-launcher-request"

static inline uint32_t ch_handoff_check(uint32_t command, uint32_t argument) {
    return ~(CH_HANDOFF_MAGIC ^ command ^ argument);
}

static inline uint32_t ch_handoff_decode(uint32_t signature, uint32_t command,
                                        uint32_t argument, uint32_t check) {
    if (signature != CH_HANDOFF_MAGIC || check != ch_handoff_check(command, argument))
        return 0;
    if (command == CH_HANDOFF_FLASH || command == CH_HANDOFF_INSTALL ||
        command == CH_HANDOFF_INSTALL_OVER)
        return command;
    if ((command == CH_HANDOFF_ENTER_MENU || command == CH_HANDOFF_MENU_READY) && !argument)
        return command;
    if ((command == CH_HANDOFF_OWNER_READY || command == CH_HANDOFF_OWNER_MENU_READY) &&
        (argument & 1u) && argument >= 0x10000001u && argument < 0x10fbf000u)
        return command;
    return 0;
}

/* Root-relative SD path, no drive specifier, no embedded NUL/control bytes.
 * The caller passes the byte count, without a terminating NUL. */
static inline int ch_handoff_valid_path(const char *path, size_t length) {
    if (!path || length < 5 || length > CH_HANDOFF_PATH_MAX ||
        (path[0] != '/' && path[0] != '\\'))
        return 0;
    for (size_t i = 0; i < length; ++i) {
        const unsigned char c = (unsigned char)path[i];
        if (c < 32 || c == 127 || c == ':')
            return 0;
    }
    return path[length - 4] == '.' &&
           (path[length - 3] == 'u' || path[length - 3] == 'U') &&
           (path[length - 2] == 'f' || path[length - 2] == 'F') &&
           path[length - 1] == '2';
}

/* FNV-1a binds the scratch request to the exact file contents (not authentication). */
static inline uint32_t ch_handoff_path_hash(const char *path, size_t length) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < length; ++i) {
        h ^= (uint8_t)path[i];
        h *= 16777619u;
    }
    return h;
}
#endif
