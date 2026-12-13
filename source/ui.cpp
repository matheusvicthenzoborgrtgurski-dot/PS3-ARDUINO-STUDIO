#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ppu-types.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include "rsxutil.h"
#include "ui.h"

extern u32 *color_buffer[2];

static FT_Library ft;
static FT_Face regularFace;
static FT_Face monoFace;
static int fontsReady = 0;

static const u32 BG = 0x00161920;
static const u32 PANEL = 0x001D232D;
static const u32 PANEL2 = 0x00232934;
static const u32 LINE = 0x00343D49;
static const u32 TEXT = 0x00E6EBF2;
static const u32 MUTED = 0x008D9AAA;
static const u32 AQUA = 0x0037D6C4;
static const u32 PURPLE = 0x009B83F6;
static const u32 GREEN = 0x0067D69B;

static inline u32 *pixels() { return color_buffer[curr_fb]; }

static void putPixel(int x, int y, u32 color, unsigned char alpha)
{
    if (x < 0 || y < 0 || x >= (int)display_width || y >= (int)display_height || !alpha) return;
    u32 *p = (u32*)((u8*)pixels() + y * color_pitch) + x;
    u32 old = *p;
    unsigned int a = alpha, ia = 255 - a;
    unsigned int r = (((color >> 16) & 255) * a + ((old >> 16) & 255) * ia) / 255;
    unsigned int g = (((color >> 8) & 255) * a + ((old >> 8) & 255) * ia) / 255;
    unsigned int b = ((color & 255) * a + (old & 255) * ia) / 255;
    *p = (r << 16) | (g << 8) | b;
}

static void fill(int x, int y, int w, int h, u32 color)
{
    if (w <= 0 || h <= 0) return;
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx)
            putPixel(xx, yy, color, 255);
}

static void stroke(int x, int y, int w, int h, u32 color)
{
    fill(x, y, w, 1, color); fill(x, y + h - 1, w, 1, color);
    fill(x, y, 1, h, color); fill(x + w - 1, y, 1, h, color);
}

static void text(FT_Face face, const char *s, int x, int baseline, u32 color)
{
    if (!face || !s) return;
    for (const unsigned char *p = (const unsigned char*)s; *p; ++p) {
        if (FT_Load_Char(face, *p, FT_LOAD_RENDER)) continue;
        FT_GlyphSlot g = face->glyph;
        for (unsigned int row = 0; row < g->bitmap.rows; ++row)
            for (unsigned int col = 0; col < g->bitmap.width; ++col) {
                unsigned char a = g->bitmap.buffer[row * g->bitmap.pitch + col];
                putPixel(x + g->bitmap_left + (int)col,
                         baseline - g->bitmap_top + (int)row, color, a);
            }
        x += (int)(g->advance.x >> 6);
    }
}

static void icon(int x, int y, int kind, u32 c)
{
    // Crisp vector-style UI symbols, independent of low-resolution bitmap scaling.
    stroke(x + 4, y + 4, 14, 14, c);
    if (kind == 0) { fill(x+8,y+8,6,6,c); }
    else if (kind == 1) { fill(x+7,y+7,8,2,c); fill(x+7,y+11,8,2,c); }
    else if (kind == 2) { fill(x+7,y+7,8,8,c); }
    else if (kind == 3) { fill(x+8,y+6,2,10,c); fill(x+12,y+6,2,10,c); }
    else if (kind == 4) { fill(x+7,y+7,8,2,c); fill(x+7,y+11,5,2,c); }
    else if (kind == 5) { fill(x+7,y+7,8,8,c); fill(x+10,y+4,2,14,BG); }
}

static void label(const char *s, int x, int y, u32 c)
{
    text(regularFace, s, x, y, c);
}

int ui_init(void)
{
    if (FT_Init_FreeType(&ft)) return 0;
    if (FT_New_Face(ft, "assets/fonts/Inter-Regular.otf", 0, &regularFace)) return 0;
    if (FT_New_Face(ft, "assets/fonts/Go-Mono-Regular.ttf", 0, &monoFace)) return 0;
    FT_Set_Pixel_Sizes(regularFace, 0, display_height >= 900 ? 19 : 15);
    FT_Set_Pixel_Sizes(monoFace, 0, display_height >= 900 ? 18 : 14);
    fontsReady = 1;
    return 1;
}

void ui_shutdown(void)
{
    if (monoFace) FT_Done_Face(monoFace);
    if (regularFace) FT_Done_Face(regularFace);
    if (ft) FT_Done_FreeType(ft);
    monoFace = regularFace = 0; ft = 0; fontsReady = 0;
}

void ui_draw(void)
{
    int w = display_width, h = display_height;
    fill(0, 0, w, h, BG);
    int scale = h >= 900 ? 1 : 0;
    int top = h >= 900 ? 58 : 48;
    int bottom = h >= 900 ? 30 : 25;
    int side = w >= 1600 ? 270 : 225;
    int consoleH = h >= 900 ? 190 : 150;
    int toolbarY = top;

    fill(0, 0, w, top, PANEL);
    fill(0, top - 1, w, 1, LINE);
    fill(18, 12, 25, 25, AQUA);
    label("A", 25, 31, BG);
    label("Arduino Studio", 54, 31, TEXT);
    label("FILE   EDIT   SKETCH   TOOLS   HELP", 230, 30, MUTED);

    // Verify and upload controls
    fill(w - 440, 9, 42, 30, PANEL2); stroke(w - 440, 9, 42, 30, LINE);
    icon(w - 430, 13, 0, AQUA);
    fill(w - 390, 9, 42, 30, PANEL2); stroke(w - 390, 9, 42, 30, LINE);
    icon(w - 380, 13, 2, GREEN);
    fill(w - 335, 9, 315, 30, PANEL2); stroke(w - 335, 9, 315, 30, LINE);
    label("Select Board  |  No board selected", w - 322, 29, TEXT);

    // Left activity rail and explorer
    fill(0, top, 52, h - top - bottom, PANEL);
    fill(51, top, 1, h - top - bottom, LINE);
    const int railY[] = {top+18, top+66, top+114, top+162, top+210, top+258};
    for (int i=0;i<6;i++) icon(15, railY[i], i, i==0?AQUA:MUTED);
    fill(52, top, side - 52, h - top - bottom, PANEL);
    fill(side - 1, top, 1, h - top - bottom, LINE);
    label("SKETCHBOOK", 70, top+27, MUTED);
    label("PS3_Arduino_Studio", 72, top+66, TEXT);
    icon(73, top+78, 1, AQUA); label("  main.ino", 100, top+96, TEXT);
    icon(73, top+111, 1, MUTED); label("  libraries", 100, top+129, MUTED);
    icon(73, top+144, 1, MUTED); label("  examples", 100, top+162, MUTED);
    fill(65, top+184, side-78, 1, LINE);
    label("BOARD MANAGER", 70, top+212, MUTED);
    label("No board selected", 70, top+245, TEXT);
    label("LIBRARY MANAGER", 70, top+292, MUTED);
    label("Installed libraries", 70, top+325, TEXT);

    // Editor workspace
    int editorX = side, editorW = w - side;
    fill(editorX, top, editorW, 37, PANEL2);
    fill(editorX, top+36, editorW, 1, LINE);
    label("main.ino", editorX+22, top+25, TEXT);
    fill(editorX+16, top+35, 82, 2, AQUA);
    int codeTop = top + 62;
    int codeBottom = h - bottom - consoleH;
    fill(editorX, codeBottom, editorW, 1, LINE);
    fill(editorX+14, codeTop-18, 35, codeBottom-codeTop+12, PANEL);
    label("1", editorX+24, codeTop, MUTED);
    label("2", editorX+24, codeTop+29, MUTED);
    label("3", editorX+24, codeTop+58, MUTED);
    label("4", editorX+24, codeTop+87, MUTED);
    label("5", editorX+24, codeTop+116, MUTED);
    label("6", editorX+24, codeTop+145, MUTED);
    label("7", editorX+24, codeTop+174, MUTED);
    if (fontsReady) {
        text(monoFace, "// PS3 Arduino Studio", editorX+68, codeTop, MUTED);
        text(monoFace, "void setup() {", editorX+68, codeTop+29, PURPLE);
        text(monoFace, "  Serial.begin(9600);", editorX+68, codeTop+58, TEXT);
        text(monoFace, "}", editorX+68, codeTop+87, PURPLE);
        text(monoFace, "", editorX+68, codeTop+116, TEXT);
        text(monoFace, "void loop() {", editorX+68, codeTop+145, PURPLE);
        text(monoFace, "}", editorX+68, codeTop+174, PURPLE);
    }

    // Bottom output console
    int cy = h - bottom - consoleH;
    fill(editorX, cy+1, editorW, consoleH-1, PANEL);
    label("OUTPUT", editorX+20, cy+27, TEXT);
    label("SERIAL MONITOR", editorX+105, cy+27, MUTED);
    fill(editorX+16, cy+37, editorW-32, 1, LINE);
    label("PS3 Arduino Studio UI preview", editorX+22, cy+66, AQUA);
    label("Editor visual shell ready  |  Compiler and USB upload not connected yet", editorX+22, cy+91, MUTED);

    // Status bar
    fill(0, h-bottom, w, bottom, PANEL2);
    fill(0, h-bottom, w, 1, LINE);
    label("READY", 16, h-8, GREEN);
    label("Arduino  |  No board selected", side+18, h-8, MUTED);
}
