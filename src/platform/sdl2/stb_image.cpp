// stb_image's implementation, limited to PNG: the only format our assets
// use, and it leaves out the GIF/TGA/etc. decoders.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include <stb_image.h>
