/*
 * TTY handling for QEmacs
 * Copyright (c) 2000, 2001 Fabrice Bellard.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include <termios.h>
#include <unistd.h>
#include <fcntl.h>
#include <ctype.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/time.h>

#include "qe.h"

/* compared with memcmp(), so there must be no padding */
typedef struct TTYChar {
    unsigned int ch; /* unicode char or TTY_CHAR_xxx */
    unsigned short bgcolor;
    unsigned short fgcolor;
} TTYChar;

#define TTY_CHAR_NONE    0xffffffff /* second column of a wide char */
#define TTY_CHAR_CLUSTER 0x200000   /* + index in TTYState.clusters */

/* A char followed by its combining chars. As the cells only contain
   the index, identical clusters must share the same entry. */
typedef struct TTYCluster {
    int len; /* 0 if free */
    unsigned int chars[1 + MAX_COMBINING];
} TTYCluster;

#define MAX_CLUSTERS 2048

enum InputState {
    IS_NORM,
    IS_ESC,
    IS_CSI,
    IS_ESC2,
};

typedef struct TTYState {
    TTYChar *old_screen;
    TTYChar *screen;
    unsigned char *line_updated;
    struct termios oldtty;
    int cursor_x, cursor_y;
    TTYCluster clusters[MAX_CLUSTERS];
    /* input handling */
    enum InputState input_state;
    int input_param;
    UTF8Stream utf8_stream;
} TTYState;

static void tty_resize(int sig);
static void term_exit(void);
static void tty_read_handler(void *opaque);

static struct TTYState tty_state;
static QEditScreen *tty_screen;
static const char *tty_charset_name; /* set by the -charset option */

static int term_probe(void)
{
    return 1;
}

static QEDisplay tty_dpy;


#define MAX_WH 500

/* return (0,0) if error */
static void get_cursor_pos(int *pw, int *ph)
{
    int w, h, c, state;
    printf("\033[6n");
    fflush(stdout);
    w = 0;
    h = 0;
    state = 0;
    for(;;) {
        c = getchar();
        switch(state) {
        case 0:
            if (c == 27)
                state = 1;
            break;
        case 1:
            if (c == '[')
                state = 2;
            else
                state = 0;
            break;
        case 2:
            if (c >= '0' && c <= '9') {
                h = h * 10 + c - '0';
            } else if (c == ';') {
                state = 3;
            } else {
                goto fail;
            }
            break;
        case 3:
            if (c >= '0' && c <= '9') {
                w = w * 10 + c - '0';
            } else if (c == 'R') {
                goto the_end;
            } else {
                goto fail;
            }
            break;
        }
    }
 the_end:
    *pw = w;
    *ph = h;
    return;
 fail:
    *pw = 0;
    *ph = 0;
}

/* get the screen size using VT100 commands */
static void tty_get_screen_size(int *pw, int *ph)
{
    int w, h;
    printf("\033[%d;%dH", MAX_WH, MAX_WH);
    get_cursor_pos(&w, &h);
    if (h < 1 || w < 1 || h > MAX_WH || w > MAX_WH) {
        w = 80;
        h = 25;
    }
    *pw = w;
    *ph = h;
}

static int term_init(QEditScreen *s, int w, int h)
{
    TTYState *ts;
    struct termios tty;
    struct sigaction sig;

    if (tty_charset_name) {
        s->charset = find_charset(tty_charset_name);
        if (s->charset != &charset_utf8 && s->charset != &charset_8859_1) {
            fprintf(stderr, "Unsupported terminal charset '%s'\n",
                    tty_charset_name);
            return -1;
        }
    } else {
        s->charset = get_locale_charset();
    }

    memcpy(&s->dpy, &tty_dpy, sizeof(QEDisplay));

    tty_screen = s;
    ts = &tty_state;
    s->private = ts;
    s->media = CSS_MEDIA_TTY;

    tcgetattr (0, &tty);
    ts->oldtty = tty;

    tty.c_iflag &= ~(IGNBRK|BRKINT|PARMRK|ISTRIP
                          |INLCR|IGNCR|ICRNL|IXON);
    tty.c_oflag |= OPOST;
    tty.c_lflag &= ~(ECHO|ECHONL|ICANON|IEXTEN|ISIG);
    tty.c_cflag &= ~(CSIZE|PARENB);
    tty.c_cflag |= CS8;
    tty.c_cc[VMIN] = 1;
    tty.c_cc[VTIME] = 0;
    
    tcsetattr (0, TCSANOW, &tty);

    atexit(term_exit);

    sig.sa_handler = tty_resize;
    sigemptyset(&sig.sa_mask);
    sig.sa_flags = 0;
    sigaction(SIGWINCH, &sig, NULL);
    fcntl(0, F_SETFL, O_NONBLOCK);
    /* If stdout is to a pty, make sure we aren't in nonblocking mode.
     * Otherwise, the printf()s in term_flush() can fail with EAGAIN,
     * causing repaint errors when running in an xterm or in a screen
     * session. */
    fcntl(1, F_SETFL, 0);

    set_read_handler(0, tty_read_handler, s);

    tty_resize(-1);
    return 0;
}

static void term_close(QEditScreen *s)
{
    fcntl(0, F_SETFL, 0);
    /* go to the last line */
    printf("\033[%d;%dH\033[m\033[K", s->height, 1);
    fflush(stdout);
}

static void term_exit(void)
{
    QEditScreen *s = tty_screen;
    TTYState *ts = s->private;

    tcsetattr (0, TCSANOW, &ts->oldtty);
}

static void tty_resize(int sig)
{
    QEditScreen *s = tty_screen;
    TTYState *ts = s->private;
    int size, i;

    if (sig == -1) {
        tty_get_screen_size(&s->width, &s->height);
    } else {
        struct winsize ws;
        s->width = 80;
        s->height = 24;
        if (ioctl(0, TIOCGWINSZ, &ws) == 0) {
            s->width = ws.ws_col;
            s->height = ws.ws_row;
        }
    }
    
    size = s->width * s->height * sizeof(TTYChar);
    ts->old_screen = realloc(ts->old_screen, size);
    ts->screen = realloc(ts->screen, size);
    ts->line_updated = realloc(ts->line_updated, s->height);
    
    memset(ts->old_screen, 0, size);
    for(i = 0; i < s->width * s->height; i++) {
        ts->screen[i].ch = ' ';
        ts->screen[i].bgcolor = 0;
        ts->screen[i].fgcolor = 7;
    }
    memset(ts->clusters, 0, sizeof(ts->clusters));
    memset(ts->line_updated, 1, s->height);

    s->clip_x1 = 0;
    s->clip_y1 = 0;
    s->clip_x2 = s->width;
    s->clip_y2 = s->height;
}

static void term_cursor_at(QEditScreen *s, int x1, int y1, int w, int h)
{
    TTYState *ts = s->private;
    ts->cursor_x = x1;
    ts->cursor_y = y1;
}

static int term_is_user_input_pending(QEditScreen *s)
{
    fd_set rfds;
    struct timeval tv;
    
    tv.tv_sec = 0;
    tv.tv_usec = 0;
    FD_ZERO(&rfds);
    FD_SET(0, &rfds);
    if (select(1, &rfds, NULL, NULL, &tv) > 0)
        return 1;
    else
        return 0;
}

static void tty_handle_char(TTYState *ts, int ch)
{
    QEEvent ev1, *ev = &ev1;

    switch(ts->input_state) {
    case IS_NORM:
        if (ch == '\033')
            ts->input_state = IS_ESC;
        else
            goto the_end;
        break;
    case IS_ESC:
        if (ch == '[') {
            ts->input_state = IS_CSI;
            ts->input_param = 0;
        } else if (ch == 'O') {
            ts->input_state = IS_ESC2;
        } else {
            ch = KEY_META(ch);
            ts->input_state = IS_NORM;
            goto the_end;
        }
        break;
    case IS_CSI:
        if (ch < '0' || ch > '9') {
            ts->input_state = IS_NORM;
            switch(ch) {
            case '~':
                ch = KEY_ESC1(ts->input_param);
                goto the_end;
            case 'H':
                ch = KEY_HOME;
                goto the_end;
            case 'F':
                ch = KEY_END;
                goto the_end;
            case 'Z':
                ch = KEY_SHIFT_TAB;
                goto the_end;
            default:
                /* xterm CTRL-arrows */
                if (ts->input_param == 5 && ch >= 'A' && ch <= 'D')
                    ch += 'a' - 'A';
                ch = KEY_ESC1(ch);
                goto the_end;
            }
        } else {
            ts->input_param = ts->input_param * 10 + ch - '0';
        }
        break;
    case IS_ESC2:
        /* xterm fn */
        ts->input_state = IS_NORM;
        if (ch >= 'P' && ch <= 'S') {
            ch = KEY_F1 + ch - 'P';
        the_end:
            ev->key_event.type = QE_KEY_EVENT;
            ev->key_event.key = ch;
            qe_handle_event(ev);
        }
        break;
    }
}

static void tty_read_handler(void *opaque)
{
    QEditScreen *s = opaque;
    TTYState *ts = s->private;
    unsigned char byte;
    int chars[MAX_CHAR_BYTES], i, n, c;

    if (read(0, &byte, 1) != 1)
        return;

    if (s->charset == &charset_utf8) {
        n = utf8_stream_decode(&ts->utf8_stream, byte, chars);
    } else {
        chars[0] = byte;
        n = 1;
    }
    for(i = 0; i < n; i++) {
        c = chars[i];
        if (is_raw_byte(c)) {
            /* an invalid sequence typed on the keyboard gives a
               single U+FFFD */
            if (i > 0 && is_raw_byte(chars[i - 1]))
                continue;
            c = INVALID_CHAR;
        }
        tty_handle_char(ts, c);
    }
}

static inline int color_dist(unsigned int c1, unsigned c2)
{

    return (abs( (c1 & 0xff) - (c2 & 0xff)) +
            2 * abs( ((c1 >> 8) & 0xff) - ((c2 >> 8) & 0xff)) +
            abs( ((c1 >> 16) & 0xff) - ((c2 >> 16) & 0xff)));
}

#define NB_COLORS 8

unsigned int tty_colors[NB_COLORS] = {
    QERGB(0x00, 0x00, 0x00),
    QERGB(0xff, 0x00, 0x00),
    QERGB(0x00, 0xff, 0x00),
    QERGB(0xff, 0xff, 0x00),
    QERGB(0x00, 0x00, 0xff),
    QERGB(0xff, 0x00, 0xff),
    QERGB(0x00, 0xff, 0xff),
    QERGB(0xff, 0xff, 0xff),
};

static int get_tty_color(QEColor color)
{
    int i, cmin, dmin, d;
    
    dmin = MAXINT;
    cmin = 0;
    for(i=0;i<NB_COLORS;i++) {
        d = color_dist(color, tty_colors[i]);
        if (d < dmin) {
            cmin = i;
            dmin = d;
        }
    }
    return cmin;
}

static void term_fill_rectangle(QEditScreen *s,
                                int x1, int y1, int w, int h, QEColor color)
{
    TTYState *ts = s->private;
    int x2 = x1 + w;
    int y2 = y1 + h;
    int x, y;
    TTYChar *ptr;
    int wrap = s->width - w;
    int bgcolor;

    ptr = ts->screen + y1 * s->width + x1;
    if (color == QECOLOR_XOR) {
        for(y=y1;y<y2;y++) {
            ts->line_updated[y] = 1;
            for(x=x1;x<x2;x++) {
                ptr->bgcolor ^= 7;
                ptr->fgcolor ^= 7;
                ptr++;
            }
            ptr += wrap;
        }
    } else {
        bgcolor = get_tty_color(color);
        for(y=y1;y<y2;y++) {
            ts->line_updated[y] = 1;
            for(x=x1;x<x2;x++) {
                ptr->bgcolor = bgcolor;
                ptr->ch = ' ';
                ptr->fgcolor = 7;
                ptr++;
            }
            ptr += wrap;
        }
    }
}

/* XXX: could alloc font in wrapper */
static QEFont *term_open_font(QEditScreen *s,
                              int style, int size)
{
    QEFont *font;
    font = malloc(sizeof(QEFont));
    if (!font)
        return NULL;
    font->ascent = 0;
    font->descent = 1;
    font->private = NULL;
    return font;
}

static void term_close_font(QEditScreen *s, QEFont *font)
{
    free(font);
}

static void term_text_metrics(QEditScreen *s, QEFont *font, 
                              QECharMetrics *metrics,
                              const unsigned int *str, int len)
{
    int i, x;
    metrics->font_ascent = font->ascent;
    metrics->font_descent = font->descent;
    x = 0;
    for(i=0;i<len;i++)
        x += unicode_char_width(str[i]);
    metrics->width = x;
}
        
/* free the clusters which are no longer on the screen. 'old_screen' is
   also used: otherwise a modified cell could keep the same index and
   would not be redrawn. */
static void tty_free_clusters(QEditScreen *s)
{
    TTYState *ts = s->private;
    unsigned char used[MAX_CLUSTERS];
    unsigned int n;
    int i;

    memset(used, 0, sizeof(used));
    for(i = 0; i < s->width * s->height; i++) {
        n = ts->screen[i].ch - TTY_CHAR_CLUSTER;
        if (n < MAX_CLUSTERS)
            used[n] = 1;
        n = ts->old_screen[i].ch - TTY_CHAR_CLUSTER;
        if (n < MAX_CLUSTERS)
            used[n] = 1;
    }
    for(i = 0; i < MAX_CLUSTERS; i++) {
        if (!used[i])
            ts->clusters[i].len = 0;
    }
}

/* return the cell value for a char followed by combining chars */
static unsigned int tty_get_cluster(QEditScreen *s,
                                    const unsigned int *str, int len)
{
    TTYState *ts = s->private;
    TTYCluster *p, *p_free;
    int i, pass;

    if (len > 1 + MAX_COMBINING)
        len = 1 + MAX_COMBINING;
    for(pass = 0; pass < 2; pass++) {
        p_free = NULL;
        for(i = 0; i < MAX_CLUSTERS; i++) {
            p = &ts->clusters[i];
            if (p->len == len &&
                !memcmp(p->chars, str, len * sizeof(unsigned int)))
                return TTY_CHAR_CLUSTER + i;
            if (p->len == 0 && !p_free)
                p_free = p;
        }
        if (p_free) {
            p_free->len = len;
            memcpy(p_free->chars, str, len * sizeof(unsigned int));
            return TTY_CHAR_CLUSTER + (p_free - ts->clusters);
        }
        tty_free_clusters(s);
    }
    /* too many clusters: only display the base char */
    return str[0];
}

static void term_draw_text(QEditScreen *s, QEFont *font, 
                           int x, int y, const unsigned int *str, int len,
                           QEColor color)
{
    TTYState *ts = s->private;
    TTYChar *ptr;
    int fgcolor, w, n;
    unsigned int cc;
    
    if (y < s->clip_y1 ||
        y >= s->clip_y2 || 
        x >= s->clip_x2)
        return;
    
    ts->line_updated[y] = 1;
    fgcolor = get_tty_color(color);
    ptr = ts->screen + y * s->width;

    if (x < s->clip_x1) {
        ptr += s->clip_x1;
        /* left clip */
        while (len > 0) {
            cc = *str++;
            len--;
            w = unicode_char_width(cc);
            x += w;
            if (x >= s->clip_x1) {
                /* now we are on the screen. need to put spaces for
                   wide chars */
                n = x;
                if (s->clip_x2 < n)
                    n = s->clip_x2;
                n -= s->clip_x1;
                for(; n > 0; n--) {
                    ptr->fgcolor = fgcolor;
                    ptr->ch = ' ';
                    ptr++;
                }
                break;
            }
        }
    } else {
        ptr += x;
    }
    for (; len > 0; str += n, len -= n) {
        cc = str[0];
        w = unicode_char_width(cc);
        n = 1;
        while (n < len && unicode_char_width(str[n]) == 0)
            n++;
        if (w == 0)
            continue; /* no previous char */
        if (x + w > s->clip_x2) {
            /* put spaces for a partially clipped wide char */
            for(; x < s->clip_x2; x++) {
                ptr->fgcolor = fgcolor;
                ptr->ch = ' ';
                ptr++;
            }
            break;
        }
        if (n > 1)
            cc = tty_get_cluster(s, str, n);
        ptr->fgcolor = fgcolor;
        ptr->ch = cc;
        ptr++;
        if (w == 2) {
            ptr->fgcolor = fgcolor;
            ptr->ch = TTY_CHAR_NONE;
            ptr++;
        }
        x += w;
    }
}

static void term_set_clip(QEditScreen *s,
                          int x, int y, int w, int h)
{
}

/* output one char which uses 'width' columns */
static void tty_output_char(QEditScreen *s, unsigned int c, int width)
{
    unsigned char buf[MAX_CHAR_BYTES + 1], *q;

    if (c < 32 || (c >= 127 && c < 128 + 32) || (c >= 0xd800 && c < 0xe000)) {
        /* do not display escape codes or invalid codes */
        putchar('.');
        return;
    }
    q = s->charset->encode_func(s->charset, buf, c);
    if (q) {
        fwrite(buf, 1, q - buf, stdout);
    } else {
        while (width-- > 0)
            putchar('?');
    }
}

static void term_flush(QEditScreen *s)
{
    TTYState *ts = s->private;
    TTYChar *ptr, *optr;
    const unsigned int *chars;
    int x, y, w, i, len, bgcolor, fgcolor;
    unsigned int cc;

    bgcolor = -1;
    fgcolor = -1;
            
    for(y=0;y<s->height;y++) {
        if (!ts->line_updated[y])
            continue;
        ts->line_updated[y] = 0;
        ptr = ts->screen + y * s->width;
        optr = ts->old_screen + y * s->width;
        if (memcmp(ptr, optr, sizeof(TTYChar) * s->width) == 0)
            continue;

        /* XXX: currently, we update the whole line */
        printf("\033[%d;%dH", y + 1, 1);
        for(x = 0; x < s->width; x += w) {
            cc = ptr[x].ch;
            chars = &cc;
            len = 1;
            if (cc == TTY_CHAR_NONE) {
                /* the first column was overwritten */
                cc = ' ';
            } else if (cc >= TTY_CHAR_CLUSTER) {
                chars = ts->clusters[cc - TTY_CHAR_CLUSTER].chars;
                len = ts->clusters[cc - TTY_CHAR_CLUSTER].len;
            }
            w = unicode_char_width(chars[0]);
            if (w == 2 &&
                (x + 1 >= s->width || ptr[x + 1].ch != TTY_CHAR_NONE)) {
                /* the second column was overwritten */
                cc = ' ';
                chars = &cc;
                len = 1;
                w = 1;
            } else if (w == 0) {
                w = 1;
            }

            /* output attributes */
            if ((fgcolor != ptr[x].fgcolor && cc != ' ') ||
                bgcolor != ptr[x].bgcolor) {
                fgcolor = ptr[x].fgcolor;
                bgcolor = ptr[x].bgcolor;
                printf("\033[;%d;%dm", 30 + fgcolor, 40 + bgcolor);
            }

            if (s->charset == &charset_utf8 &&
                (len > 1 || unicode_width_varies(chars[0]))) {
                /* The terminal may move its cursor by another number
                   of columns: erase the cell, then put the cursor
                   where we want after the char. */
                printf("%*s\033[%d;%dH", w, "", y + 1, x + 1);
                for(i = 0; i < len; i++)
                    tty_output_char(s, chars[i], w);
                if (x + w < s->width)
                    printf("\033[%d;%dH", y + 1, x + w + 1);
            } else {
                for(i = 0; i < len; i++)
                    tty_output_char(s, chars[i], w);
            }
        }
        /* update old screen data */
        memcpy(optr, ptr, sizeof(TTYChar) * s->width);
    }

    printf("\033[%d;%dH", ts->cursor_y + 1, ts->cursor_x + 1);
    fflush(stdout);
}


static QEDisplay tty_dpy = {
    "vt100",
    term_probe,
    term_init,
    term_close,
    term_cursor_at,
    term_flush,
    term_is_user_input_pending,
    term_fill_rectangle,
    term_open_font,
    term_close_font,
    term_text_metrics,
    term_draw_text,
    term_set_clip,
    NULL, /* no selection handling */
    NULL, /* no selection handling */
};

static CmdOptionDef cmd_options[] = {
    { "charset", "charset", CMD_OPT_STRING | CMD_OPT_ARG,
      "set terminal charset (utf-8 or 8859-1)",
      {string_ptr: &tty_charset_name} },
    { NULL },
};

static int tty_init(void)
{
    qe_register_cmd_line_options(cmd_options);
    return qe_register_display(&tty_dpy);
}

qe_module_init(tty_init);
