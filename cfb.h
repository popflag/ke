#include "ufrender.h"

typedef struct CFBFont {
    UniFontData *font;
    struct CFBFont *next;
} CFBFont;

typedef struct CFBContext {
    unsigned char *base;
    int bpp;   /* number of bytes per pixel */
    int depth; /* number of color bits per pixel */
    int wrap;
    unsigned int (*get_color)(unsigned int);
    void (*draw_glyph)(QEditScreen *s,
                       int x1, int y1, int w, int h, QEColor color,
                       unsigned char *glyph, int glyph_wrap);
    CFBFont *current_font;
    CFBFont *first_font;
} CFBContext;

void cfb_init(QEditScreen *s, void *base, int wrap, int depth);
