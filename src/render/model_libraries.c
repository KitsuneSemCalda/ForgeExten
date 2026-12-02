/* The implementations of the single-header libraries that read models. */
#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include <stb_image.h>

/* The implementation of the library that bakes the letters of the HUD. */
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>
