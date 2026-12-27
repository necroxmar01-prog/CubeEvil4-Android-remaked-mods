// Files of the mods from the app's shop (DevJunior, 26.12.2026: "nadie tendría acceso a esos archivos dentro del
// dispositivo"): they lie enciphered in the app's own internal folder, with a key made on this device (ShopFile.java).
#pragma once
#include <cstdio>

// fopen(path, "rb") for a file that may be one of them: read, seek and tell see the plain file. Any other file is opened
// as it is; null when it cannot be opened or its key is not here.
FILE* re4_mod_fopen(const char* path);

// whether the file is one of them (enciphered)
bool re4_mod_shut(const char* path);

// ChaCha20 (RFC 8439) with the 32-bit block counter starting at offset / 64: n bytes of the stream from `offset` on,
// XORed onto p
void re4_shop_cipher(const unsigned char key[32], const unsigned char nonce[12], unsigned long long offset,
                     unsigned char* p, size_t n);
