/*
 * QEmacs, tiny but powerful multimode editor
 * Copyright (c) 2000 Fabrice Bellard.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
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
#include <sys/mman.h>
#include <assert.h>

#include "qe.h"
#include "qfribidi.h"

#define MAX_PAGE_SIZE 4096

#define PG_READ_ONLY  0x0001 /* the page is read only */
#define PG_VALID_POS  0x0002 /* set if the nb_lines / col fields are up to date */

typedef struct Page {
    int size; /* data size */ 
    u8 *data;
    int flags;
    /* the following are needed to handle line / column computation */
    int nb_lines; /* Number of '\n' in data */
    int col;      /* Number of chars since the last '\n' */
} Page;

typedef struct EditBuffer {
    Page *page_table;
    int nb_pages;
    int mark;       /* current mark (moved with text) */
    int total_size; /* total size of the buffer */
    int modified;
    /* page cache */
    Page *cur_page;
    int cur_offset;
    int file_handle; /* if the file is kept open because it is mapped,
                        its handle is there */
    enum Charset charset;
} EditBuffer;

/* the log buffer is used for the undo operation */
enum LogOperation {
    LOGOP_WRITE,
    LOGOP_INSERT,
    LOGOP_DELETE,
};

typedef struct LogBuffer {
    struct LogBuffer *next;
    enum LogOperation op;
    int offset;
    int size;
    u8 data[1];
} LogBuffer;

const char *charset_str[2] = {
    "ISO_8859-1",
    "UTF8",
};

typedef struct EditState {
    EditBuffer b;
    int offset;     /* offset of the cursor */
    /* on screen */
    int line_top; /* character on top of the screen */
    int offset_top; 
    int insert;
    /* yank buffer */
    u8 *yank_buffer;
    int yank_buffer_size;
    /* file info */
    char filename[256];
    char *name;
    /* mode specific info */
    int mode_num;
    int disp_width;  /* width in hex or ascii mode */
    int hex_mode; /* for hex mode : select hex or ascii column */
    int hex_nibble;
    int mini_buffer; /* TRUE if mini buffer (single line) editing */
    int abort;
    int bidir;
    /* display area info */
    int width, height;
    int ytop;
    int show_status;
    const char *prompt;
    struct Screen *screen;
} EditState;

typedef struct ModeDef {
    const char *name;
    void (*display)(EditState *);
} ModeDef;

typedef struct KeyDef {
    unsigned short key;
    short val;
    void (*action)(EditState *s, int val);
} KeyDef;

typedef struct Screen {
    int width, height;
    unsigned int *screen; /* the screen is stored in unicode */
    enum Charset charset; /* the charset of the TTY */
} Screen;

void display_text(EditState *s);
void display_hex(EditState *s);
void bidir_move_to(EditState *s, int offset, int *offset_ptr, int dir);

/* tty interface */

#define KEY_META(c) ((c) | 0xe000)
#define KEY_ESC1(c) ((c) | 0xe100)
#define KEY_CTRLX(c) ((c) | 0xe200)
#define KEY_CTRL(c) ((c) & 0x1f)
#define KEY_SPECIAL(c) (((c) >= 0xe000 && (c) < 0xf000) || ((c) >= 0 && (c) < 32))

int get_unicode_key(void);
int get_key(void);
void print_at(EditState *s, int y, const unsigned int *str);
void print_at_byte(EditState *s, int y, const char *str);
void put_status(EditState *s, const char *fmt, ...);

enum {
    MODE_TEXT,
    MODE_ASCII,
    MODE_HEX,
    MODE_LINE,
    MODE_NB,
};

ModeDef mode_table[] = {
    { "text", display_text },
    { "ascii", display_hex },
    { "hex", display_hex },
    { "line", display_text },
};
    
/************************************************************/
/* undo buffer */

void eb_addlog(EditBuffer *b, enum LogOperation op, 
               int offset, int size)
{
}

/************************************************************/
/* basic access to the edit buffer */

void eb_insert(EditBuffer *b, int offset, u8 *buf, int size);

/* find a page at a given offset */
static Page *find_page(EditBuffer *b, int *offset_ptr)
{
    Page *p;
    int offset;

    offset = *offset_ptr;
    if (b->cur_page && offset >= b->cur_offset && 
        offset < b->cur_offset + b->cur_page->size) {
        /* use the cache */
        *offset_ptr -= b->cur_offset;
        return b->cur_page;
    } else {
        p = b->page_table;
        while (offset >= p->size) {
            offset -= p->size;
            p++;
        }
        b->cur_page = p;
        b->cur_offset = *offset_ptr - offset;
        *offset_ptr = offset;
        return p;
    }
}

/* prepare a page to be written */
static void update_page(Page *p)
{
    u8 * buf;
    /* if the page is read only, copy it */
    if (p->flags & PG_READ_ONLY) {
        buf = malloc(p->size);
        /* XXX: should return an error */
        if (!buf)
            return;
        memcpy(buf, p->data,p->size);
        p->data = buf;
        p->flags &= ~PG_READ_ONLY;
    }
    p->flags &= ~PG_VALID_POS;
}

/* Read or write in the buffer. We must have 0 <= offset < b->total_size */
void eb_rw(EditBuffer *b, int offset, u8 *buf, int size, int do_write)
{
    Page *p;
    int len;

    if (size == 0)
        return;

    if (do_write)
	eb_addlog(b, LOGOP_WRITE, offset, size);	
    
    p = find_page(b, &offset);
    while (size > 0) {
        len = p->size - offset;
        if (len > size)
            len = size;
        if (do_write) {
            update_page(p);
            memcpy(p->data + offset, buf, len);
        } else {
            memcpy(buf, p->data + offset, len);
        }
        buf += len;
        size -= len;
        offset += len;
        if (offset >= p->size) {
            p++;
            offset = 0;
        }
    }
}

/* We must have: 0 <= offset < b->total_size */
void eb_read(EditBuffer *b, int offset, u8 *buf, int size)
{
    eb_rw(b, offset, buf, size, 0);
}

/* Note: eb_write can be used to insert after the end of the buffer */
void eb_write(EditBuffer *b, int offset, u8 *buf, int size)
{
    int len;

    if ((offset + size) > b->total_size) {
        len = b->total_size - offset;
        eb_rw(b, offset, buf, len, 1);
        size -= len;
        buf += len;
        eb_insert(b, offset, buf, size);
    } else {
        eb_rw(b, offset, buf, size, 1);
    }
    b->modified = 1;
}

/* internal function for insertion */
static void eb_insert1(EditBuffer *b, int page_index, u8 *buf, int size)
{
    int len, n;
    Page *p;

    if (page_index < b->nb_pages) {
        p = b->page_table + page_index;
        len = MAX_PAGE_SIZE - p->size;
        if (len > size)
            len = size;
        if (len > 0) {
            update_page(p);
            p->data = realloc(p->data, p->size + len);
            memmove(p->data + len, 
                    p->data, p->size);
            memcpy(p->data, buf + size - len, len);
            size -= len;
            p->size += len;
        }
    }
    
    /* now add new pages if necessary */
    
    n = (size + MAX_PAGE_SIZE - 1) / MAX_PAGE_SIZE;
    if (n > 0) {
        b->nb_pages += n;
        b->page_table = realloc(b->page_table, b->nb_pages * sizeof(Page));
        p = b->page_table + page_index;
        memmove(p + n, p, 
                sizeof(Page) * (b->nb_pages - n - page_index));
        while (size > 0) {
            len = size;
            if (len > MAX_PAGE_SIZE)
                len = MAX_PAGE_SIZE;
            p->size = len;
            p->data = malloc(len);
            p->flags = 0;
            memcpy(p->data, buf, len);
            buf += len;
            size -= len;
            p++;
        }
    }
}

/* We must have : 0 <= offset <= b->total_size */
void eb_insert(EditBuffer *b, int offset, u8 *buf, int size)
{
    int len, len_out, page_index;
    Page *p;

    /* mark handling */
    if (b->mark >= offset)
        b->mark += size;
    b->total_size += size;
    b->modified = 1;
    eb_addlog(b, LOGOP_INSERT, offset, size);

    /* find the correct page */
    p = b->page_table;
    if (offset > 0) {
        offset--;
        p = find_page(b, &offset);
        offset++;

        /* compute what we can insert in current page */
        len = MAX_PAGE_SIZE - offset;
        if (len > size)
            len = size;
        /* number of bytes to put in next pages */
        len_out = p->size + len - MAX_PAGE_SIZE;
        page_index = p - b->page_table;
        if (len_out > 0)
            eb_insert1(b, page_index + 1, 
                       p->data + p->size - len_out, len_out);
        else
            len_out = 0;
        /* now we can insert in current page */
        if (len > 0) {
            p = b->page_table + page_index;
            update_page(p);
            p->size += len - len_out;
            p->data = realloc(p->data, p->size);
            memmove(p->data + offset + len, 
                    p->data + offset, p->size - (offset + len));
            memcpy(p->data + offset, buf, len);
            buf += len;
            size -= len;
        }
    } else {
        page_index = -1;
    }
    /* insert the remaining data in the next pages */
    if (size > 0)
        eb_insert1(b, page_index + 1, buf, size);

    /* the page cache is no longer valid */
    b->cur_page = NULL;
}

/* We must have : 0 <= offset <= b->total_size */
void eb_delete(EditBuffer *b, int offset, int size)
{
    int n, len;
    Page *del_start, *p;

    if (offset >= b->total_size)
        return;

    /* mark handling */
    if (b->mark >= offset) {
        b->mark -= size;
        if (b->mark < offset)
            b->mark = offset;
    }
    b->total_size -= size;
    b->modified = 1;
    eb_addlog(b, LOGOP_DELETE, offset, size);

    /* find the correct page */
    p = find_page(b, &offset);
    n = 0;
    del_start = NULL;
    while (size > 0) {
        len = p->size - offset;
        if (len > size)
            len = size;
        if (len == p->size) {
            if (!del_start)
                del_start = p;
            /* we cannot free if read only */
            if (!(p->flags & PG_READ_ONLY))
                free(p->data);
            p++;
            offset = 0;
            n++;
        } else {
            update_page(p);
            memmove(p->data + offset, p->data + offset + len, 
                    p->size - offset - len);
            p->size -= len;
            p->data = realloc(p->data, p->size);
            offset += len;
            if (offset >= p->size) {
                p++;
                offset = 0;
            }
        }
        size -= len;
    }

    /* now delete the requested pages */
    if (n > 0) {
        b->nb_pages -= n;
        memmove(del_start, del_start + n, 
                (b->page_table + b->nb_pages - del_start) * sizeof(Page));
        b->page_table = realloc(b->page_table, b->nb_pages * sizeof(Page));
    }

    /* the page cache is no longer valid */
    b->cur_page = NULL;
}

void eb_flush(EditBuffer *b)
{
    eb_delete(b, 0, b->total_size);
    if (b->file_handle > 0)
        close(b->file_handle);

    memset(b, 0, sizeof(EditBuffer));
}

/************************************************************/
/* charset handling  */

/************************************************************/
/* line related functions */

int eb_nextc(EditBuffer *b, int offset, int *next_ptr)
{
    u8 buf[10];
    int ch, len;

    if (offset >= b->total_size) {
        offset = b->total_size;
        ch = '\n';
    } else {
        eb_read(b, offset++, buf, 1);
        len = charset_length(buf[0], b->charset) - 1;
        if (len > 0) {
            if ((offset + len) > b->total_size) {
                ch = buf[0];
                goto the_end;
            }
            eb_read(b, offset, buf + 1, len);
            offset += len;
        }
        ch = charset_to_unicode(buf, b->charset);
    }
 the_end:
    if (next_ptr)
        *next_ptr = offset;
    return ch;
}

int eb_prevc(EditBuffer *b, int offset, int *prev_ptr)
{
    int ch;
    u8 buf[10], *q;

    if (offset <= 0) {
        offset = 0;
        ch = '\n';
    } else {
        /* XXX: it cannot be generic here. Should use the
           line/column system to be really generic */
        offset--;
        q = buf + sizeof(buf) - 1;
        eb_read(b, offset, q, 1);
        if (b->charset == CHARSET_UTF8) {
            while (*q >= 0x80 && *q < 0xc0) {
                if (offset == 0 || q == buf) {
                    /* error : take only previous char */
                    offset += buf - 1 - q;
                    ch = buf[sizeof(buf) - 1];
                    goto the_end;
                }
                offset--;
                q--;
                eb_read(b, offset, q, 1);
            }
            ch = charset_to_unicode(q, b->charset);
        } else {
            ch = *q;
        }
    }
 the_end:
    if (prev_ptr)
        *prev_ptr = offset;
    return ch;
}

/* return the number of lines and column position for a buffer */
void get_pos(u8 *buf, int size, int *line_ptr, int *col_ptr, int charset)
{
    u8 *p, *p1, *lp;
    int line, len, col;

    line = 0;
    p = buf;
    lp = p;
    p1 = p + size;
    for(;;) {
        p = memchr(p, '\n', p1 - p);
        if (!p)
            break;
        p++;
        lp = p;
        line++;
    }
    /* now compute number of chars (potential problem if out of block,
       but for UTF8 it works) */
    col = 0;
    while (lp < p1) {
        len = charset_length(*lp, charset);
        lp += len;
        col++;
    }
    *line_ptr = line;
    *col_ptr = col;
}

int eb_goto_pos(EditBuffer *b, int line1, int col1)
{
    Page *p, *p_end;
    int line2, col2, line, col, offset, offset1;
    u8 *q, *q_end;

    line = 0;
    col = 0;
    offset = 0;
    p = b->page_table;
    p_end = b->page_table + b->nb_pages;
    while (p < p_end) {
        if (!(p->flags & PG_VALID_POS)) {
            p->flags |= PG_VALID_POS;
            get_pos(p->data, p->size, &p->nb_lines, &p->col, b->charset);
        }
        line2 = line + p->nb_lines;
        if (p->nb_lines)
            col2 = 0;
        col2 = col + p->col;
        if (line2 > line1 || (line2 == line1 && col2 >= col1)) {
            /* compute offset */
            q = p->data;
            q_end = p->data + p->size;
            /* seek to the correct line */
            while (line < line1) {
                col = 0;
                q = memchr(q, '\n', q_end - q) + 1;
                line++;
            }
            /* test if we want to go after the end of the line */
            offset += q - p->data;
            while (col < col1 && eb_nextc(b, offset, &offset1) != '\n') {
                col++;
                offset = offset1;
            }
            return offset;
        }
        line = line2;
        col = col2;
        offset += p->size;
        p++;
    }
    return b->total_size;
}
        
int eb_get_pos(EditBuffer *b, int *line_ptr, int *col_ptr, int offset)
{
    Page *p, *p_end;
    int line, col, line1, col1;

    line = 0;
    col = 0;
    p = b->page_table;
    p_end = p + b->nb_pages;
    for(;;) {
        if (p >= p_end)
            goto the_end;
        if (offset < p->size)
            break;
        if (!(p->flags & PG_VALID_POS)) {
            p->flags |= PG_VALID_POS;
            get_pos(p->data, p->size, &p->nb_lines, &p->col, b->charset);
        }
        line += p->nb_lines;
        if (p->nb_lines)
            col = 0;
        col += p->col;
        offset -= p->size;
        p++;
    }
    get_pos(p->data, offset, &line1, &col1, b->charset);
    line += line1;
    if (line1)
        col = 0;
    col += col1;
 the_end:
    *line_ptr = line;
    *col_ptr = col;
    return line;
}

/* basic editing functions */
void do_bof(EditState *s, int dummy)
{
    s->offset = 0;
}

void do_eof(EditState *s, int dummy)
{
    s->offset = s->b.total_size;
}

void do_bol(EditState *s, int dummy)
{
    int line, col;
    eb_get_pos(&s->b, &line, &col, s->offset);
    s->offset = eb_goto_pos(&s->b, line, 0);
}

void do_eol(EditState *s, int dummy)
{
    int c, offset1;

    for(;;) {
        c = eb_nextc(&s->b, s->offset, &offset1);
        if (c == '\n')
            break;
        s->offset = offset1;
    }
}

void do_page_down(EditState *s, int dir)
{
    int line, col, offset;

    if (s->mode_num == MODE_TEXT || 
        s->mode_num == MODE_LINE) {
        eb_get_pos(&s->b, &line, &col, s->offset);
        line += (s->height - 1) * dir;
        s->offset = eb_goto_pos(&s->b, line, col);
    } else {
        offset = s->offset + dir * s->height * s->disp_width;
        if (offset < 0)
            offset = 0;
        else if (offset >= s->b.total_size)
            offset = s->b.total_size - 1;
        s->offset = offset;
    }
}

int isword(int c)
{
    /* XXX: any unicode char >= 128 is considered as word. */
    return (c >= 'a' && c <= 'z') ||
        (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') ||
        (c == '_');
}

static void word_right(EditState *s, int w)
{
    int c, offset1;

    for(;;) {
        if (s->offset >= s->b.total_size)
            break;
        c = eb_nextc(&s->b, s->offset, &offset1);
        if (isword(c) == w)
            break;
        s->offset = offset1;
    }
}

static void word_left(EditState *s, int w)
{
    int c, offset1;

    for(;;) {
        if (s->offset == 0)
            break;
        c = eb_prevc(&s->b, s->offset, &offset1);
        if (isword(c) == w)
            break;
        s->offset = offset1;
    }
}

void do_word_right(EditState *s, int dir)
{
    int max, n;

    if (s->mode_num == MODE_TEXT ||
        s->mode_num == MODE_LINE) {
        if (dir > 0) {
            word_right(s, 1);
            word_right(s, 0);
        } else {
            word_left(s, 1);
            word_left(s, 0);
        }
    } else {
        s->disp_width += dir;
        max = s->width;
        if (s->mode_num == MODE_HEX) {
            /* estimate the number of displayed chars */
            max -= 10 + 3;
            n = max / (4 * 8 + 1);
            max = (max - n) / 4;
            if (max < 1)
                max = 1;
        }
        if (s->disp_width < 1)
            s->disp_width = 1;
        else if (s->disp_width > max)
            s->disp_width = max;
    }
}

void do_delete_char(EditState *s, int dummy)
{
    int offset1;

    eb_nextc(&s->b, s->offset, &offset1);
    eb_delete(&s->b, s->offset, offset1 - s->offset);
}

void do_backspace(EditState *s, int dummy)
{
    int offset1;

    eb_prevc(&s->b, s->offset, &offset1);
    if (offset1 < s->offset) {
        eb_delete(&s->b, offset1, s->offset - offset1);
        s->offset = offset1;
    }
}


void do_down(EditState *s, int dir)
{
    int line, col, offset;
    
    if (s->mode_num == MODE_TEXT ||
        s->mode_num == MODE_LINE) {
        line = eb_get_pos(&s->b, &line, &col, s->offset);
        line += dir;
        s->offset = eb_goto_pos(&s->b, line, col);
    } else {
        offset = s->offset + dir * s->disp_width;
        if (offset < 0)
            offset = 0;
        else if (offset >= s->b.total_size)
            offset = s->b.total_size;
        s->offset = offset;
    }
}

void do_right(EditState *s, int dir)
{
    if (s->mode_num == MODE_TEXT ||
        s->mode_num == MODE_LINE) {
        if (s->bidir) {
            bidir_move_to(s, s->offset, &s->offset, dir);
        } else {
            if (dir > 0)
                eb_nextc(&s->b, s->offset, &s->offset);
            else
                eb_prevc(&s->b, s->offset, &s->offset);
        }
    } else {
        s->offset += dir;
        if (s->offset < 0)
            s->offset = 0;
        else if (s->offset > s->b.total_size)
            s->offset = s->b.total_size;
    }
}

static int to_hex(int key)
{
    if (key >= '0' && key <= '9')
        return key - '0';
    else if (key >= 'a' && key <= 'f')
        return key - 'a' + 10;
    else if (key >= 'A' && key <= 'F')
        return key - 'A' + 10;
    else
        return -1;
}

void do_char(EditState *s, int key)
{
    int h;
    u8 ch;

    if (s->mode_num == MODE_HEX && 
        s->hex_mode) {
        unsigned char cur_ch;

        h = to_hex(key);
        if (h < 0)
            return;
        if (s->insert && s->hex_nibble == 0) {
            ch = h << 4;
            eb_insert(&s->b, s->offset, &ch, 1);
            s->hex_nibble = 1;
        } else {
            eb_read(&s->b, s->offset, &cur_ch, 1);
            if (s->hex_nibble != 0)
                ch = (cur_ch & 0xf0) | h;
            else
                ch = (cur_ch & 0x0f) | (h << 4);
            eb_write(&s->b, s->offset, &ch, 1);
            s->hex_nibble = !s->hex_nibble;
            if (s->hex_nibble == 0 && s->offset < s->b.total_size - 1)
                s->offset++;
        }
    } else {
        int cur_ch, len, cur_len, offset1;
        char buf[10];

        cur_ch = eb_nextc(&s->b, s->offset, &offset1);
        cur_len = offset1 - s->offset;
        len = unicode_to_charset(buf, key, s->b.charset);
        if (s->insert || cur_ch == '\n') {
            /* insert one char */
            eb_insert(&s->b, s->offset, buf, len);
        } else if (cur_len == len) {
            eb_write(&s->b, s->offset, buf, len);
        } else {
            eb_delete(&s->b, s->offset, cur_len);
            eb_insert(&s->b, s->offset, buf, len);
        }
        s->offset += len;
    }
}

void do_quote(EditState *s, int dummy)
{
    int ch;

    ch = get_unicode_key();
    if (ch >= 0)
        do_char(s, ch);
}

void do_insert(EditState *s, int dummy)
{
    s->insert = !s->insert;
}

void do_return(EditState *s, int dummy)
{
    u8 ch;
    if (s->mode_num == MODE_LINE) {
        s->abort = 1;
    } else {
        ch = '\n';
        eb_insert(&s->b, s->offset, &ch, 1);
        s->offset++;
    }
}

void do_break(EditState *s, int dummy)
{
    if (s->mode_num == MODE_LINE)
        s->abort = 2;
}


/* block functions */
void do_set_mark(EditState *s, int dummy)
{
    s->b.mark = s->offset;
}

void do_kill_region(EditState *s, int kill)
{
    int len, p1, p2, tmp, offset1;

    p2 = s->offset;
    if (kill == 2) {
        /* kill line */
        if (eb_nextc(&s->b, p2, &offset1) == '\n') {
            p1 = offset1;
        } else {
            p1 = p2;
            while (eb_nextc(&s->b, p1, &offset1) != '\n') {
                p1 = offset1;
            }
        }
    } else {
        /* kill/copy region */
        p1 = s->b.mark;
    }

    if (p1 > p2) {
        tmp = p1;
        p1 = p2;
        p2 = tmp;
    }
    len = p2 - p1;
    if (s->yank_buffer)
        free(s->yank_buffer);
    s->yank_buffer = malloc(len);
    if (s->yank_buffer) {
        eb_read(&s->b, p1, s->yank_buffer, len);
        s->yank_buffer_size = len;
    }
    if (kill) {
        eb_delete(&s->b, p1, len);
        s->offset = p1;
    }
}

void do_yank(EditState *s, int dummy)
{
    if (s->yank_buffer) {
        eb_insert(&s->b, s->offset, s->yank_buffer, s->yank_buffer_size);
        s->offset += s->yank_buffer_size;
    }
}

void do_cycle_mode(EditState *s, int dummy)
{
    int mode;

    mode = s->mode_num;
    if (++mode == MODE_LINE)
        mode = 0;
    s->mode_num = mode;
    switch(mode) {
    case MODE_TEXT:
        break;
    case MODE_ASCII:
        s->disp_width = 80;
        s->hex_mode = 0;
        break;
    case MODE_HEX:
        s->disp_width = 16;
        s->hex_mode = 1;
        s->hex_nibble = 0;
        break;
    }
}

void do_tab(EditState *s, int dummy)
{
    if (s->mode_num == MODE_HEX) {
        s->hex_mode = !s->hex_mode;
    } else {
        do_char(s, 9);
    }
}

void do_cycle_charset(EditState *s, int dummy)
{
    if (++s->b.charset == CHARSET_NB)
        s->b.charset = 0;
}

void do_toggle_bidir(EditState *s, int dummy)
{
    s->bidir = !s->bidir;
}

/************************************************************/
/* buffer I/O */

#define IOBUF_SIZE 32768

int load_buffer(EditBuffer *b, char *filename, int offset)
{
    int fd, len;
    unsigned char buf[IOBUF_SIZE];

    fd = open(filename, O_RDONLY);
    if (fd < 0)
        return -1;

    for(;;) {
        len = read(fd, buf, IOBUF_SIZE);
        if (len < 0) {
            close(fd);
            return -1;
        }
        if (len == 0)
            break;
        eb_insert(b, offset, buf, len);
        offset += len;
    }
    close(fd);
    return 0;
}

int mmap_buffer(EditBuffer *b, char *filename)
{
    int fd, len, file_size, n, size;
    u8 *file_ptr, *ptr;
    Page *p;

    fd = open(filename, O_RDONLY);
    if (fd < 0)
        return -1;
    file_size = lseek(fd, 0, SEEK_END);
    file_ptr = mmap(NULL, file_size, PROT_READ, MAP_SHARED, fd, 0);
    if (file_ptr == MAP_FAILED) {
        close(fd);
        return -1;
    }
    n = (file_size + MAX_PAGE_SIZE - 1) / MAX_PAGE_SIZE;
    p = malloc(n * sizeof(Page));
    if (!p) {
        close(fd);
        return -1;
    }
    b->page_table = p;
    b->total_size = file_size;
    b->nb_pages = n;
    size = file_size;
    ptr = file_ptr;
    while (size > 0) {
        len = size;
        if (len > MAX_PAGE_SIZE)
            len = MAX_PAGE_SIZE;
        p->data = ptr;
        p->size = len;
        p->flags = PG_READ_ONLY;
        ptr += len;
        size -= len;
        p++;
    }
    b->file_handle = fd;
    return 0;
}

int save_buffer(EditBuffer *b, char *filename)
{
    int fd, len, size;
    unsigned char buf[IOBUF_SIZE];
    
    /* backup old file */
    strcpy(buf, filename);
    strcat(buf, "~");
    rename(filename, buf);

    fd = open(filename, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return -1;

    size = b->total_size;
    while (size > 0) {
        len = size;
        if (len > IOBUF_SIZE)
            len = IOBUF_SIZE;
        eb_read(b, b->total_size - size, buf, len);
        len = write(fd, buf, len);
        if (len < 0) {
            close(fd);
            return -1;
        }
        size -= len;
    }
    close(fd);
    b->modified = 0;
    return 0;
}

void do_quit(EditState *s, int dummy);
void do_load(EditState *s, int dummy);
void do_break(EditState *s, int dummy);
void do_insert_file(EditState *s, int dummy);
void do_save(EditState *s, int save_as);
void do_search(EditState *s, int dir);

#define TAB_SIZE 8

#define CMD(a,b,c) { a, c, b },

KeyDef key_table[] = {
    CMD( KEY_ESC1('A'), do_down, -1 )
    CMD( KEY_ESC1('B'), do_down, 1 )
    CMD( KEY_ESC1('C'), do_right, 1 )
    CMD( KEY_ESC1('D'), do_right, -1 )
    CMD( KEY_ESC1('c'), do_word_right, 1 )
    CMD( KEY_ESC1('d'), do_word_right, -1 )
    CMD( KEY_ESC1('5'), do_page_down, -1 )
    CMD( KEY_ESC1('6'), do_page_down, 1 )
    CMD( KEY_CTRL('a'), do_bol, 0 )
    CMD( KEY_ESC1('7'), do_bol, 0 )
    CMD( KEY_ESC1('H'), do_bol, 0 )
    CMD( KEY_CTRL('e'), do_eol, 0 )
    CMD( KEY_ESC1('8'), do_eol, 0 )
    CMD( KEY_ESC1('F'), do_eol, 0 )
    CMD( KEY_ESC1('2'), do_insert, 0 )
    CMD( KEY_CTRL('d'), do_delete_char, 0 )
    CMD( KEY_ESC1('3'), do_delete_char, 0 )
    CMD( 127, do_backspace, 0 )
    CMD( KEY_CTRL('k'), do_kill_region, 2 )
    CMD( 0, do_set_mark, 0 )
    CMD( KEY_CTRL('w'), do_kill_region, 1 )
    CMD( KEY_META('w'), do_kill_region, 0 )
    CMD( KEY_META('<'), do_bof, 0 )
    CMD( KEY_META('>'), do_eof, 0 )
    CMD( KEY_META('m'), do_cycle_mode, 0 )
    CMD( KEY_CTRL('y'), do_yank, 0 )
    CMD( KEY_CTRL('i'), do_tab, 0 )
    CMD( KEY_CTRL('q'), do_quote, 0 )
    CMD( KEY_CTRLX(CTRL('s')), do_save, 0 )
    CMD( KEY_CTRLX(CTRL('w')), do_save, 1 )
    CMD( KEY_CTRLX(CTRL('c')), do_quit, 0 )
    CMD( KEY_CTRLX(CTRL('f')), do_load, 0 )
    CMD( KEY_CTRLX('f'), do_cycle_charset, 0 )
    CMD( KEY_CTRLX('b'), do_toggle_bidir, 0 )
    CMD( KEY_CTRLX('i'), do_insert_file, 0 )
    CMD( KEY_CTRL('g'), do_break, 0 )
    CMD( KEY_CTRL('s'), do_search, 1 )
    CMD( KEY_CTRL('r'), do_search, -1 )
    CMD( '\r', do_return, 0 )
    CMD( 0xffff, NULL, 0 )
};

void display_status(EditState *s, int xc, int yc, int rtl)
{
    int percent;
    char buf[256], *q;
    int line_num, col_num;

    if (s->show_status) {
	printf("\e[7m");
        percent = 0;
        if (s->b.total_size > 0)
            percent = (s->offset * 100) / s->b.total_size;
        
        q = buf;
        q += sprintf(q, "--:%s  %-20s  (%s", 
                     s->b.modified ? "**" : "--",
                     s->name,
                     mode_table[s->mode_num].name);
        if (!s->insert)
            q+=sprintf(q, " Ovwrt");
        q += sprintf(q, ")--");
        if (s->mode_num == MODE_TEXT) {
            eb_get_pos(&s->b, &line_num, &col_num, s->offset);
            q += sprintf(q, "L%d--C%d--%s", 
                         line_num + 1, col_num + 1, charset_str[s->b.charset]);
            if (s->bidir) {
                q += sprintf(q, "--%s", rtl ? "RTL" : "LTR");
            }
        } else {
            q += sprintf(q, "0x%x", 
                         s->offset);
        }
        q += sprintf(q, "--%d%%", percent);
        while (q < buf + s->width)
            *q++ = '-';
        *q = '\0';
        print_at_byte(s, s->height, buf);
	printf("\e[m");
    }
    printf("\e[%d;%dH", s->ytop + yc + 1, xc + 1);
    fflush(stdout);
}

#define LINE_MAX_SIZE 256

int bidir_compute(EditState *s, int *offset_ptr, 
                  unsigned int *buf1, short *pos_V_to_L, 
                  FriBidiCharType *base_ptr, int *cursor_pos_ptr,
                  int *offset_table, FriBidiCharType *cursor_type)
{
    unsigned int buf[LINE_MAX_SIZE], *q;
    unsigned char embedding_level[LINE_MAX_SIZE];
    int offset, offset1, c, cursor_pos, len;
    FriBidiCharType base;

    offset = *offset_ptr;
    q = buf;

    if (s->offset_top == 0 && s->prompt) {
        const char *p;
        p = s->prompt;
        while (*p) {
            if (offset_table)
                offset_table[q-buf] = offset;
            *q++ = *p++;
        }
    }

    cursor_pos = -1;
    for(;;) {
        if (offset_table)
            offset_table[q-buf] = offset;
        if (offset >= s->b.total_size) {
            if (s->offset >= s->b.total_size)
                cursor_pos = q - buf;
            break;
        }
        c = eb_nextc(&s->b, offset, &offset1);
        if (s->offset >= offset && s->offset < offset1) {
            cursor_pos = q - buf;
        }
        if (c == '\n') {
            offset = offset1;
            break;
        }
        if ((q - buf) < LINE_MAX_SIZE) {
            *q++ = c;
        }
        offset = offset1;
    }
    base = FRIBIDI_TYPE_N;
    len = q - buf;
    fribidi_log2vis(buf, len, &base, buf1, pos_V_to_L, embedding_level);

    *offset_ptr = offset;
    *base_ptr = base;
    *cursor_pos_ptr = cursor_pos;
    if (cursor_type) {
        if (cursor_pos >= 0 && cursor_pos < len)
            *cursor_type = embedding_level[cursor_pos] & 1;
        else
            *cursor_type = base;
    }
    return len;
}


void bidir_move_to(EditState *s, int offset, int *offset_ptr, int dir)
{
    int offset1, cursor_pos, i, len, offset_start;
    short pos_V_to_L[LINE_MAX_SIZE+2];
    int offset_table[LINE_MAX_SIZE + 1];
    FriBidiCharType base;

    for(;;) {
        if (offset <= 0)
            break;
        if (eb_prevc(&s->b, offset, &offset1) == '\n')
            break;
        offset = offset1;
    }
    offset_start = offset;
    
    len = bidir_compute(s, &offset, NULL, pos_V_to_L + 1, &base, &cursor_pos,
                        offset_table, NULL);
    /* logical to visual */
    for(i=0;i<len;i++) {
        if (pos_V_to_L[i + 1] == cursor_pos) {
            cursor_pos = i;
            break;
        }
    }
            
    if (base == FRIBIDI_TYPE_RTL) {
        if (cursor_pos == len)
            cursor_pos = -1;
        pos_V_to_L[0] = len;
    } else {
        pos_V_to_L[len + 1] = len;
    }
    /* at this stage, 0 <= cursor_pos <= len if LTR or 
       -1 <= cursor_pos <= len - 1 if RTL */

    cursor_pos += dir;
    if ((cursor_pos > len && base != FRIBIDI_TYPE_RTL) ||
        (cursor_pos < -1 && base == FRIBIDI_TYPE_RTL)) {
        *offset_ptr = offset;
    } else if ((cursor_pos < 0 && base != FRIBIDI_TYPE_RTL) ||
               (cursor_pos >= len && base == FRIBIDI_TYPE_RTL)) {
        eb_prevc(&s->b, offset_start, offset_ptr);
    } else {
        cursor_pos = pos_V_to_L[cursor_pos + 1];
        *offset_ptr = offset_table[cursor_pos];
    }
}

/* display a line in LTR or RTL mode. */
void display_line(EditState *s, int y, 
                  unsigned int *buf, int len, FriBidiCharType dir)
{
    unsigned int buf1[len + 1];
    int i;

    if (dir == FRIBIDI_TYPE_RTL) {
        for(i=0;i<len;i++) 
            buf1[len-1-i] = buf[i];
        buf1[len] = '\0';
        print_at(s, y, buf1);
    } else {
        print_at(s, y, buf);
    }
}


void display_text(EditState *s)
{
    int xstart, i, x, y, xc, yc, c, eof;
    int offset, offset1, line_num, col_num;
    unsigned int buf[LINE_MAX_SIZE+1], *q;
    unsigned int *q1;
    unsigned int buf2[LINE_MAX_SIZE+1];
    short pos_L_to_V[LINE_MAX_SIZE+1];
    FriBidiCharType base, cursor_type, rtl;
    int len, cursor_pos;
    
    eb_get_pos(&s->b, &line_num, &col_num, s->offset);
    if (line_num < s->line_top)
        s->line_top = line_num;
    if (line_num > s->line_top + s->height - 1)
        s->line_top = line_num - (s->height - 1);

    offset = eb_goto_pos(&s->b, s->line_top, 0);
    s->offset_top = offset;
    xc = 0;
    yc = 0;
    rtl = 0;
    eof = 0;
    for(y=0;y<s->height;y++) {
        if (s->bidir) {
            /* bidir display */
            len = bidir_compute(s, &offset, buf2, pos_L_to_V,
                                &base, &cursor_pos, NULL, &cursor_type);
            if (cursor_pos >= 0 && cursor_pos < len) {
                for(i=0;i<len;i++) {
                    if (pos_L_to_V[i] == cursor_pos) {
                        cursor_pos = i;
                        break;
                    }
                }
            }
            if (base == FRIBIDI_TYPE_RTL)
                q1 = buf2 + len - 1;
            else
                q1 = buf2;
        } else {
            base = FRIBIDI_TYPE_LTR;
            q1 = NULL;
            len = 0;
            cursor_pos = -1;
        }

        q = buf;
        x = 0;
        xstart = 0;
        if (!q1 && y == 0 && s->prompt) {
            const char *p;
            p = s->prompt;
            while (*p) {
                *q++ = *p++;
                x++;
            }
        }
        for(;;) {
            if (q1) {
                if ((base != FRIBIDI_TYPE_RTL && (q1 - buf2) >= len) ||
                    (base == FRIBIDI_TYPE_RTL && q1 < buf2)) {
                    if (cursor_pos == len && !eof) {
                        xc = x - xstart;
                        if (base == FRIBIDI_TYPE_RTL)
                            xc = s->width - 1 - xc;
                        yc = y;
                        rtl = cursor_type;
                        eof = 1;
                    }
                    goto eol;
                } else {
                    if ((q1 - buf2) == cursor_pos) {
                        xc = x - xstart;
                        if (base == FRIBIDI_TYPE_RTL)
                            xc = s->width - 1 - xc;
                        yc = y;
                        rtl = cursor_type;
                    }
                    if (base == FRIBIDI_TYPE_RTL)
                        c = *q1--;
                    else
                        c = *q1++;
                }
            } else {
                /* get the char from the buffer directly */
                if (offset >= s->b.total_size) {
                    /* no more chars : update cursor if necessary */
                    if (!eof && s->offset >= s->b.total_size) {
                        xc = x - xstart;
                        if (base == FRIBIDI_TYPE_RTL)
                            xc = s->width - 1 - xc;
                        yc = y;
                        eof = 1;
                    }
                    goto eol;
                } else {
                    c = eb_nextc(&s->b, offset, &offset1);
                    if (s->offset >= offset && s->offset < offset1) {
                        xc = x - xstart;
                        if (base == FRIBIDI_TYPE_RTL)
                            xc = s->width - 1 - xc;
                        yc = y;
                    }
                }
                offset = offset1;
                if (c == '\n') {
                eol:
                    while ((x - xstart) < s->width) {
                        x++;
                        *q++ = ' ';
                    }
                    *q = '\0';
                    display_line(s, y, buf, q - buf, base);
                    break;
                }
            }
            
            if (c == '\t') {
                do {
                    *q++ = ' ';
                    x++;
                } while ((x % TAB_SIZE) != 0);
            } else if (c < ' ') {
                *q++ = '^';
                *q++ = '@' + c;
                x += 2;
            } else {
                *q++ = c;
                x += unicode_width(c);
            }
            if ((x - xstart) >= (s->width - 1)) {
                c = eb_nextc(&s->b, offset, &offset1);
                if (c != '\n') {
                    *q++ = '\\';
                    *q = '\0';
                    display_line(s, y, buf, q - buf, base);
                    y++;
                    xstart = x;
                    q = buf;
                } else {
                    continue;
                }
            }
        }
    }
    display_status(s, xc, yc, (rtl == FRIBIDI_TYPE_RTL));
}

static int to_disp(int c)
{
    if (c < ' ' || c >= 127)
        c = '.';
    return c;
}

static int align(int a, int n)
{
    return (a/n)*n;
}

void display_hex(EditState *s)
{
    int y, j, xc, yc, size, len;
    int offset;
    char buf1[256], *q;
    u8 buf[256];

    if (s->offset < s->offset_top)
        s->offset_top = align(s->offset, s->disp_width);
    size = s->disp_width * s->height;
    if (s->offset >= (s->offset_top + size))
        s->offset_top = align(s->offset - size + 1 + (s->disp_width - 1), 
                              s->disp_width);
    offset = s->offset_top;
    xc = 0;
    yc = 0;
    for(y=0;y<s->height;y++) {
        len = s->b.total_size - offset;
        q = buf1;
        if (len > 0) {
            if (len > s->disp_width)
                len = s->disp_width;
            eb_read(&s->b, offset, buf, len);
            if (s->mode_num == MODE_HEX) {
                q += sprintf(q, "%08x ", offset);
                for(j=0;j<s->disp_width;j++) {
                    if (s->hex_mode && 
                        (offset + j) == s->offset) {
                        yc = y;
                        xc = q - buf1 + 1 + s->hex_nibble;
                    }
                    if (j < len)
                        q += sprintf(q, " %02x", buf[j]);
                    else
                        q += sprintf(q, "   ");
                    if ((j & 7)== 7)
                        *q++ = ' ';
                }
                *q++ = ' ';
                *q++ = ' ';
            }
            for(j=0;j<len;j++) {
                if (!s->hex_mode && 
                    (offset + j) == s->offset) {
                    yc = y;
                    xc = q - buf1;
                }
                *q++ = to_disp(buf[j]);
            }
            offset += len;
        }
        *q = '\0';
        print_at_byte(s, y, buf1);
    }
    display_status(s, xc, yc, 0);
}


int edit(EditState *s)
{
    KeyDef *d;
    int key;

    for(;;) {
        mode_table[s->mode_num].display(s);
        key = get_key();
        if (s->mode_num != MODE_LINE) {
            put_status(s, "");
        }
        d = key_table;
        while (d->key != 0xffff && d->key != key)
            d++;
        /* special case for hex */
        if (d->key != 0xffff) {
            s->hex_nibble = 0;
            d->action(s, d->val);
            if (s->abort)
                return s->abort;
        } else {
            if (key >= ' ' && key < 0xe000)
                do_char(s, key);
        }
    }
}

EditState global_state;
Screen screen;

/************************************************************/
/* TTY handling */

struct termios oldtty;

void term_init(void)
{
    struct termios tty;
    int y, x;

    tcgetattr (0, &tty);
    oldtty = tty;

    tty.c_iflag &= ~(IGNBRK|BRKINT|PARMRK|ISTRIP
                          |INLCR|IGNCR|ICRNL|IXON);
    tty.c_oflag |= OPOST;
    tty.c_lflag &= ~(ECHO|ECHONL|ICANON|IEXTEN|ISIG);
    tty.c_cflag &= ~(CSIZE|PARENB);
    tty.c_cflag |= CS8;
    
    tcsetattr (0, TCSANOW, &tty);

    /* test UTF8 support by looking at the cursor position (idea from
       Ricardas Cepas <rch@pub.osf.lt>) */
    printf ("\030\032" "\r\xEF\x81\x81" "\033[6n\033D");
    scanf ("\033[%u;%u", &y, &x);/* get cursor position */
    printf("\033[1F" "\033[%uX", (x-1)); /* go back; erase 1 or 3 char */
    if (x == 2)
        screen.charset = CHARSET_UTF8;
}

void term_exit(void)
{
    tcsetattr (0, TCSANOW, &oldtty);
}

void tty_resize(int sig)
{
    Screen *s = &screen;
    struct winsize ws;

    s->width = 80;
    s->height = 24;
    if (ioctl(0, TIOCGWINSZ, &ws) == 0) {
        s->width = ws.ws_col;
        s->height = ws.ws_row;
    }
    if (s->screen)
        free(s->screen);
    s->screen = malloc(s->width * s->height * sizeof(unsigned int));
    memset(s->screen, 0, s->width * s->height * sizeof(unsigned int));
    global_state.width = s->width;
    global_state.height = s->height - 2;
}

void print_at(EditState *e, int y, const unsigned int *str)
{
    unsigned int *ptr;
    const unsigned int *p;
    int wrap, charset;
    char buf[10];
    Screen *s = e->screen;

    y += e->ytop;
    wrap = s->width * sizeof(unsigned int);
    ptr = s->screen + y * s->width;
    charset = s->charset;
    if (memcmp(ptr, str, wrap) != 0) {
        printf("\e[%d;%dH\e[K", y + 1, 1);
        p = str;
        while (*p != 0) {
            unicode_to_charset(buf, *p++, charset);
            printf("%s", buf);
        }
        memcpy(ptr, str, wrap);
    }
}

/* Print in latin 1 charset */
void print_at_byte(EditState *s, int y, const char *str)
{
    unsigned int ubuf[256], *uq;
    const u8 *p;

    /* convert to unicode buf */
    p = (const u8 *)str;
    uq = ubuf;
    while (*p != '\0')
        *uq++ = *p++;
    *uq = 0;
    print_at(s, y, ubuf);
}

void put_status(EditState *s, const char *fmt, ...)
{
    char buf[256];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    print_at_byte(s, screen.height - 1, buf);
    va_end(ap);
}

/* get_key returns an unicode key. Special codes are used for function
   keys */
int get_unicode_key(void)
{
    unsigned char buf[10];
    int len, i;

 again:
    if (read(0, buf, 1) != 1)
        goto again;
    len = charset_length(buf[0], screen.charset);
    for(i=1;i<len;i++) {
        if (read(0, buf + i, 1) != 1)
            goto again;
    }
    return charset_to_unicode(buf, screen.charset);
}

int get_key(void)
{
    int ch, ch1;

    for(;;) {
        ch = get_unicode_key();
        if (ch == '\e') {
            ch = get_unicode_key();
            if (ch == '[' || ch == 'O') {
                ch = get_unicode_key();
                if (isdigit(ch)) {
                    ch1 = get_unicode_key();
                    return KEY_ESC1(ch);
                } else {
                    return KEY_ESC1(ch);
                }
            } else {
                return KEY_META(ch);
            }
        } else if (ch == CTRL('x')) {
            ch = get_unicode_key();
            return KEY_CTRLX(ch);
        } else {
            return ch;
        }
    }
}

void edit_init(EditState *s)
{
    memset(s, 0, sizeof(EditState));
    s->insert = 1;
    s->screen = &screen;
}

void edit_close(EditState *s)
{
    eb_flush(&s->b);
}

int edit_line(char *buf, int buf_size, const char *input, const char *prompt)
{
    EditState s1, *s = &s1;
    int len, ret;

    edit_init(s);
    s->ytop = screen.height - 1;
    s->height = 1;
    s->width = screen.width;
    s->prompt = prompt;
    s->mode_num = MODE_LINE;
    s->bidir = 0;

    ret = edit(s);
    
    len = s->b.total_size;
    if (len > buf_size - 1)
        len = buf_size - 1;
    eb_read(&s->b, 0, buf, len);
    buf[len] = '\0';

    edit_close(s);
    if (ret != 1)
        return -1;
    else
        return len;
}

void do_insert_file(EditState *s, int dummy)
{
    char buf[256];

    if (edit_line(buf, sizeof(buf), NULL, "Insert file: ") > 0) {
        if (load_buffer(&s->b, buf, s->offset) < 0)
            put_status(s, "Could not read %s", buf);
    }
}

void set_filename(EditState *s, char *filename)
{
    char *p;

    strcpy(s->filename, filename);
    s->name = s->filename;
    if ((p=strrchr(s->filename, '/')) != NULL)
        s->name = p + 1;
}

void do_load(EditState *s, int init)
{
    char buf[256];

    if (!init) {
        if (edit_line(buf, sizeof(buf), s->filename, "Find file: ") < 0)
            return;
        set_filename(s, buf);
    }
    eb_flush(&s->b);
    s->offset = 0;

    if (mmap_buffer(&s->b, s->filename) < 0) {
        put_status(s, "(New file)");
    } else {
        put_status(s, "");
    }
}

void do_save(EditState *s, int save_as)
{
    char buf[256];

    if (save_as) {
        if (edit_line(buf, sizeof(buf), s->filename, "Write file: ") < 0)
            return;
        set_filename(s, buf);
    }
    
    save_buffer(&s->b, s->filename);
    put_status(s, "Wrote %s", s->filename);
    s->b.modified = 0;
}

void do_quit(EditState *s, int dummy)
{
    char buf[2];
    if (s->b.modified) {
        if (!(edit_line(buf, sizeof(buf), NULL, "Leave changes ? : ") > 0 &&
              (buf[0] == 'y' || buf[0] == 'Y')))
            return;
    }
    /* go to the last line */
    printf("\e[%d;%dH\e[K", screen.height, 1);
    fflush(stdout);
    exit(1);
}

int eb_search(EditBuffer *b, int offset, int dir, u8 *buf, int size)
{
    int total_size = b->total_size;
    int i;
    unsigned char ch;
    
    if (size == 0)
        return -1;

    if (dir < 0) {
        if (offset > (total_size - size))
            offset = total_size - size;
    } else {
        offset--;
    }
        
    for(;;) {
        offset += dir;
        if (offset < 0)
            return -1;
        if (offset > (total_size - size))
            return -1;

        i = 0;
        for(;;) {
            eb_read(b, offset + i, &ch, 1);
            if (ch != buf[i])
                break;
            i++;
            if (i == size)
                return offset;
        }
    }
}

void usprintf(unsigned int **uq_ptr, const char *fmt, ...)
{
    char buf[80];
    unsigned int *uq = *uq_ptr;
    int len, i;
    va_list ap;

    va_start(ap, fmt);
    len = vsprintf(buf, fmt, ap);
    for(i=0;i<len;i++) 
        *uq++ = ((u8 *)buf)[i];
    *uq_ptr = uq;
    va_end(ap);
}

#define SEARCH_LENGTH 80
#define FOUND_TAG 0x80000000

void do_search(EditState *s, int dir)
{
    int ch, i, len, hex_nibble, h;
    unsigned int ubuf[256], *uq;
    unsigned int search_string[SEARCH_LENGTH], v;
    u8 buf[2*SEARCH_LENGTH], *q; /* XXX: incorrect size */
    int pos, start_offset, found_offset, stack_ptr, search_offset;
    
    pos = 0;
    start_offset = s->offset;
    stack_ptr = 0;
    for(;;) {
        /* prepare the search bytes */
        q = buf;
        search_offset = start_offset;
        hex_nibble = 0;
        for(i=0;i<pos;i++) {
            v = search_string[i];
            if (!(v & FOUND_TAG)) {
                if ((q - buf) < (sizeof(buf) - 10)) {
                    if (s->mode_num == MODE_HEX) {
                        h = to_hex(v);
                        if (h >= 0) {
                            if (hex_nibble == 0)
                                *q = h << 4;
                            else
                                *q++ |= h;
                            hex_nibble ^= 1;
                        }
                    } else {
                        q += unicode_to_charset(q, v, s->b.charset);
                    }
                }
            } else {
                search_offset = (v & ~FOUND_TAG) + dir;
            }
        }
        len = q - buf;
        if (len == 0) {
            s->offset = start_offset;
            found_offset = -1;
        } else {
            found_offset = eb_search(&s->b, search_offset, dir, buf, len);
            if (found_offset >= 0)
                s->offset = found_offset + len;
        }
            
        /* display search string */
        uq = ubuf;
        if (found_offset < 0 && len > 0)
            usprintf(&uq, "Failing ");
        usprintf(&uq, "I-search");
        if (dir < 0)
            usprintf(&uq, " backward");
        usprintf(&uq, ": ");
        for(i=0;i<pos;i++) {
            v = search_string[i];
            if (!(v & FOUND_TAG))
                *uq++ = v;
        }
        *uq = '\0';
        print_at(s, screen.height-1, ubuf);

        /* display text */
        mode_table[s->mode_num].display(s);

        fflush(stdout);

        ch = get_key();
        switch(ch) {
        case 127:
            if (pos > 0)
                pos--;
            break;
        case KEY_CTRL('g'):
            s->offset = start_offset;
            put_status(s, "Quit");
            goto the_end;
        case KEY_CTRL('s'):
            dir = 1;
            goto addpos;
        case KEY_CTRL('r'):
            dir = -1;
        addpos:
            /* add the match position, if any */
            if (pos < SEARCH_LENGTH && found_offset >= 0)
                search_string[pos++] = FOUND_TAG | found_offset;
            break;
        case KEY_CTRL('q'):
            ch = get_unicode_key();
            goto addch; 
        default:
            if (KEY_SPECIAL(ch)) {
                /* exit search mode */
                if (found_offset >= 0) {
                    s->b.mark = found_offset;
                } else {
                    s->b.mark = start_offset;
                }
                put_status(s, "Marked");
                /* XXX: should repost key */
                goto the_end;
            } else {
            addch:
                if (pos < SEARCH_LENGTH) {
                    search_string[pos++] = ch;
                }
            }
            break;
        }
    }
 the_end:
}

int main(int argc, char **argv)
{
    EditState *s = &global_state;

    if (argc != 2) {
        printf("QEmacs version 0.1, Copyright (c) 2000 Fabrice Bellard\n"
               "usage: qe filename\n");
        exit(1);
    }

    charset_init();

    edit_init(s);
    s->show_status = 1;

    term_init();
    atexit(term_exit);
    signal(SIGWINCH, tty_resize);
    tty_resize(0);

    if (argc > 1)
        set_filename(s, argv[1]);
    do_load(s, 1);

    edit(s);

    return 0;
}
