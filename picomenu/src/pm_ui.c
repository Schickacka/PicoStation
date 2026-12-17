#include "pm_ui.h"
#include "pm_font_sprites.h"
#include "ps1/gpucmd.h"
#include "ps1/registers.h"

#define FONT_FIRST_CHAR  0x21
#define FONT_SPACE_WIDTH 4
#define FONT_TAB_WIDTH   32
#define FONT_LINE_HEIGHT 13

void pmDrawSolidRect(DMAChain *chain, int x, int y, int w, int h, RgbColor color) {
    uint32_t *ptr = allocatePacket(chain, 3);
    ptr[0] = gp0_rgb(color.r, color.g, color.b) | gp0_rectangle(false, false, false);
    ptr[1] = gp0_xy(x, y);
    ptr[2] = gp0_xy(w, h);
}

void pmDrawBox(DMAChain *chain, int x, int y, int w, int h, bool bordered,
                RgbColor fill, bool semiTrans) {
    uint32_t *ptr = allocatePacket(chain, 3);
    ptr[0] = gp0_rgb(fill.r, fill.g, fill.b) | gp0_rectangle(false, semiTrans, false);
    ptr[1] = gp0_xy(x, y);
    ptr[2] = gp0_xy(w, h);

    if (bordered) {
        ptr = allocatePacket(chain, 7);
        ptr[0] = gp0_rgb(g_cfg.frame.r, g_cfg.frame.g, g_cfg.frame.b) | 0x48000000u; // Poly-line
        ptr[1] = gp0_xy(x - 1, y - 1);
        ptr[2] = gp0_xy(x + w, y - 1);
        ptr[3] = gp0_xy(x + w, y + h);
        ptr[4] = gp0_xy(x - 1, y + h);
        ptr[5] = gp0_xy(x - 1, y - 1);
        ptr[6] = 0x50005000u; // Poly-line terminator
    }
}

void pmDrawTexture(DMAChain *chain, const TextureInfo *tex, int x, int y) {
    uint32_t *ptr = allocatePacket(chain, 5);
    ptr[0] = gp0_texpage(tex->page, false, false);
    ptr[1] = gp0_rectangle(true, true, true);
    ptr[2] = gp0_xy(x, y);
    ptr[3] = gp0_uv(tex->u, tex->v, tex->clut);
    ptr[4] = gp0_xy(tex->width, tex->height);
}

void pmDrawTextureOpaque(DMAChain *chain, const TextureInfo *tex, int x, int y) {
    uint32_t *ptr = allocatePacket(chain, 5);
    ptr[0] = gp0_texpage(tex->page, false, false);
    ptr[1] = gp0_rectangle(true, true, false);
    ptr[2] = gp0_xy(x, y);
    ptr[3] = gp0_uv(tex->u, tex->v, tex->clut);
    ptr[4] = gp0_xy(tex->width, tex->height);
}

static const PmSpriteInfo *lookupGlyph(uint8_t ch) {
    if (ch < FONT_FIRST_CHAR || (ch > 0x98 && ch < 0xA0)) {
        ch = 0x7F;
    }
    // Exact PM sprite table layout (FUN_80011e18):
    //   0x21..0x98 -> indices   0..119 (120 entries, no gap slots for 0x99..0x9F)
    //   0xA0..0xFF -> indices 120..215 (96 Latin-1 entries)
    if (ch < 0xA0) {
        return &pmFontSprites[ch - FONT_FIRST_CHAR];
    }
    return &pmFontSprites[120 + (ch - 0xA0)];
}

/* The 8bpp font texture stores the directional arrows (0x88/0x89) with
 * yellow indices (0x21/0x1F) on transparent 0x04, unlike normal glyphs which
 * use white index 0x22 modulated by g_cfg.text. Patch the 24x8 VRAM region
 * (u=0..23, y=94..101) in place so arrows follow the active text color without
 * modifying the source pm_font_tex.dat asset. */
void pmPatchFontArrowGlyphs(const uint8_t *fontTex) {
    uint8_t buf[24 * 8] __attribute__((aligned(4)));
    for (int y = 0; y < 8; y++) {
        const uint8_t *src = fontTex + (94 + y) * 96;
        for (int x = 0; x < 24; x++) {
            uint8_t px = src[x];
            buf[y * 24 + x] = (px != 0x04) ? 0x22 : px;
        }
    }
    sendVRAMData(buf, 640, 94, 12, 8);
    waitForDMADone();
    GPU_GP0 = 0x01000000u; /* flush GPU texture cache after VRAM write */
}

int pmMeasureString(const char *str) {
    int width = 0;
    for (; *str; str++) {
        uint8_t ch = (uint8_t)*str;
        if (ch == ' ') {
            width += FONT_SPACE_WIDTH;
        } else if (ch == '\t') {
            width = (width + FONT_TAB_WIDTH) & ~(FONT_TAB_WIDTH - 1);
        } else if (ch == '\n' || ch == '\r') {
            break;
        } else {
            width += lookupGlyph(ch)->width;
        }
    }
    return width;
}

void pmPrintString(DMAChain *chain, const TextureInfo *font, int x, int y,
                    const char *str, int maxX) {
    int curX = x;
    int curY = y;

    uint32_t *ptr = allocatePacket(chain, 1);
    ptr[0] = gp0_texpage(font->page, false, false);

    for (; *str; str++) {
        uint8_t ch = (uint8_t)*str;
        if (ch == ' ') {
            curX += FONT_SPACE_WIDTH;
            continue;
        }
        if (ch == '\t') {
            curX = (curX + FONT_TAB_WIDTH) & ~(FONT_TAB_WIDTH - 1);
            continue;
        }
        if (ch == '\n') {
            curX = x;
            curY += FONT_LINE_HEIGHT;
            continue;
        }
        if (ch == '\r') {
            continue;
        }

        const PmSpriteInfo *sp = lookupGlyph(ch);
        // PlayStation icon glyphs (0x80..0x98) use untinted texture (raw color); text uses g_cfg.text.
        // Directional arrows (0x88/0x89) are patched to white index 0x22 in VRAM so they
        // modulate with g_cfg.text exactly like normal letters.
        bool rawIcon = (ch >= 0x80 && ch <= 0x98 && ch != 0x88 && ch != 0x89);

        if (curX + sp->width <= maxX) {
            if (rawIcon) {
                ptr = allocatePacket(chain, 4);
                ptr[0] = gp0_rectangle(true, true, true);
                ptr[1] = gp0_xy(curX, curY);
                ptr[2] = gp0_uv(font->u + sp->x, font->v + sp->y, font->clut);
                ptr[3] = gp0_xy(sp->width, sp->height);
            } else {
                ptr = allocatePacket(chain, 4);
                ptr[0] = gp0_rgb(g_cfg.text.r, g_cfg.text.g, g_cfg.text.b) |
                         gp0_rectangle(true, false, false);
                ptr[1] = gp0_xy(curX, curY);
                ptr[2] = gp0_uv(font->u + sp->x, font->v + sp->y, font->clut);
                ptr[3] = gp0_xy(sp->width, sp->height);
            }
        }
        curX += sp->width;
    }
}
