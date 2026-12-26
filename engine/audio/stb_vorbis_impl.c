/* Builds the vendored stb_vorbis implementation once (compiled without the project's warning flags). */
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "../../third_party/stb_vorbis/stb_vorbis.c"
