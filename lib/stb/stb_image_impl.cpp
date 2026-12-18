// stb_image (public domain / MIT, github.com/nothings/stb), built for JPEG only.
// Used because planespotters.net serves progressive JPEGs, which LovyanGFX's decoder can't read.
// Large work buffers go to PSRAM.
#include <Arduino.h>
#include <esp32-hal-psram.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_MALLOC(sz) ps_malloc(sz)
#define STBI_REALLOC(p, sz) ps_realloc(p, sz)
#define STBI_FREE(p) free(p)
#include "stb_image.h"
