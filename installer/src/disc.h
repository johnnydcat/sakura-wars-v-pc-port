// Wii disc image reader: ISO, WBFS (also split .wbfs/.wbf1...), CISO. Decrypts the data partition and walks
// its file system. Only what the installer needs: identify, read main.dol, extract files/.
#ifndef SWV_INSTALL_DISC_H
#define SWV_INSTALL_DISC_H
#include <stdint.h>
#include <stdio.h>

typedef struct disc disc;

typedef struct {
  char path[1024];   // relative path with '/' separators (as on the disc)
  uint64_t offset;   // in the decrypted partition
  uint64_t size;
} disc_file;

// Opens the container and reads the unencrypted headers (game ID, title, partition table, ticket). Returns
// NULL and fills err on failure. The file system is not readable before disc_unlock.
disc* disc_open(const char* path, char* err, size_t errn);
// 1 if the data partition is encrypted, i.e. disc_unlock needs the Wii common key (every normal dump).
int disc_needs_key(const disc* d);
// Decrypts the title key with the 16-byte Wii common key supplied by the caller (NULL for an unencrypted
// image), checks that the partition's boot header decrypts to the disc's game ID and reads the file table.
// 0 on success; on failure disc_error says why (a wrong key ends here). The key is not kept.
int disc_unlock(disc* d, const uint8_t* common_key);
void disc_close(disc* d);

const char* disc_format(const disc* d);       // "ISO", "WBFS", "CISO"
const char* disc_game_id(const disc* d);      // 6 characters
const char* disc_title(const disc* d);
int disc_number(const disc* d);
int disc_revision(const disc* d);

int disc_file_count(const disc* d);
const disc_file* disc_file_at(const disc* d, int i);
uint64_t disc_total_file_bytes(const disc* d);
int disc_dir_count(const disc* d);            // directories of the file table (so that empty ones can be created)
const char* disc_dir_at(const disc* d, int i);

// Reads from the decrypted data partition. 0 on success.
int disc_part_read(disc* d, uint64_t off, void* buf, size_t len);
// main.dol: allocates *out (caller frees). 0 on success.
int disc_read_dol(disc* d, uint8_t** out, size_t* size);
const char* disc_error(const disc* d);
#endif
