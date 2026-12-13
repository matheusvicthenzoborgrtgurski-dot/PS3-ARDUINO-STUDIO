#include <stdlib.h>
#include <ppu-types.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include "rsxutil.h"
#include "ui.h"

// Stage 1 diagnostic: initialize FreeType and open the packaged fonts,
// but do not rasterize glyphs or write pixels directly into RSX memory.
static FT_Library ft = 0;
static FT_Face regularFace = 0;
static FT_Face monoFace = 0;
static int fontStatus = 0;

static void release_fonts(void)
{
    if (monoFace) {
        FT_Done_Face(monoFace);
        monoFace = 0;
    }
    if (regularFace) {
        FT_Done_Face(regularFace);
        regularFace = 0;
    }
    if (ft) {
        FT_Done_FreeType(ft);
        ft = 0;
    }
}

int ui_init(void)
{
    release_fonts();
    fontStatus = 0;

    if (FT_Init_FreeType(&ft) != 0) {
        fontStatus = 1;
        return 0;
    }

    // Installed PKG title ID is ARDUINO1; use an absolute path instead
    // of relying on the process current working directory.
    if (FT_New_Face(ft,
        "/dev_hdd0/game/ARDUINO1/USRDIR/assets/fonts/Inter-Regular.otf",
        0, &regularFace) != 0) {
        fontStatus = 2;
        release_fonts();
        return 0;
    }

    if (FT_New_Face(ft,
        "/dev_hdd0/game/ARDUINO1/USRDIR/assets/fonts/Go-Mono-Regular.ttf",
        0, &monoFace) != 0) {
        fontStatus = 3;
        release_fonts();
        return 0;
    }

    fontStatus = 4;
    return 1;
}

void ui_shutdown(void)
{
    release_fonts();
}

void ui_draw(void)
{
    // Use the RSX clear path only for this diagnostic build.
    // This deliberately avoids CPU writes into RSX framebuffer memory.
    if (!context) return;

    rsxSetClearColor(context, fontStatus == 4 ? 0x29243F : 0x163A46);
    rsxSetClearDepthStencil(context, 0xffff);
    rsxClearSurface(context,
        GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B |
        GCM_CLEAR_A | GCM_CLEAR_S | GCM_CLEAR_Z);
}
