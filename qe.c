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

#define NB_YANK_BUFFERS 10

const char *charset_str[2] = {
    "8859-1",
    "UTF8",
};

/* yank buffers */
EditBuffer yank_buffers[NB_YANK_BUFFERS];
int yank_current;

typedef struct ModeDef {
    const char *name;
    void (*display)(EditState *);
} ModeDef;

typedef struct KeyDef {
    unsigned short key;
    short val;
    void (*action)(EditState *s, int val);
} KeyDef;

void display_text(EditState *s);
void display_hex(EditState *s);
void bidir_move_to(EditState *s, int offset, int *offset_ptr, int dir);
void print_at(EditState *s, int y, const unsigned int *str);
void print_at_byte(EditState *s, int y, const char *str);
static int to_hex(int key);
int edit_line(char *buf, int buf_size, const char *input, const char *prompt);

enum {
    MODE_TEXT,
    MODE_ASCII,
    MODE_HEX,
    MODE_LINE,
    MODE_NB,
    MODE_CYCLE,
};

ModeDef mode_table[] = {
    { "text", display_text },
    { "ascii", display_hex },
    { "hex", display_hex },
    { "line", display_text },
};


int default_input(int *match_len_ptr, 
                  const u8 *data, const unsigned int *buf, int len)
{
    return INPUTMETHOD_NOMATCH;
}

int unicode_input(int *match_len_ptr, 
                  const u8 *data, const unsigned int *buf, int len)
{
    int i, h, c;
    if (buf[0] != 'x')
        return INPUTMETHOD_NOMATCH;

    c = 0;
    if (len > 5)
        len = 5;
    for(i=1;i<len;i++) {
        h = to_hex(buf[i]);
        if (h == -1)
            return INPUTMETHOD_NOMATCH;
        c = (c << 4) | h;
    }
    if (len == 5) {
        *match_len_ptr = len;
        return c;
    } else {
        return INPUTMETHOD_MORECHARS;
    }
}

#ifdef CONFIG_ALL_KMAPS
int kmap_input(int *match_len_ptr, 
               const u8 *data, const unsigned int *buf, int len)
{
    const u8 *p;
    int c, i, l, l1, match_len, match_char, match_count, match_real_len;
    
    p = data;
    match_len = 0;
    match_real_len = 0;
    match_char = 0;
    match_count = 0;
    for(;;) {
        c = (p[0] << 8) | p[1];
        if (c == 0)
            break;
        l1 = p[2];
        l = l1;
        if (l > len)
          l = len;
        for(i=0;i<l;i++) {
          if (p[3+i] != buf[i])
            goto no_match;
        }
        if (l == match_len) {
            match_count++;
        } else if (l > match_len) {
            match_len = l;
            match_real_len = l1;
            match_char = c;
            match_count = 1;
        }
    no_match:
        p += 3 + l1;
    }

    if (match_len == 0) {
        return INPUTMETHOD_NOMATCH;
    } else if (match_count > 1 || match_real_len > len) {
        return INPUTMETHOD_MORECHARS;
    } else {
        *match_len_ptr = match_len;
        return match_char;
    }
}
#endif

#ifndef CONFIG_ALL_KMAPS
const InputMethod input_methods[] = {
    { "default", default_input, NULL },
    { "unicode", unicode_input, NULL },
    { NULL },
};
#endif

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
    int c, offset1;

    for(;;) {
        if (s->offset <= 0)
            break;
        c = eb_prevc(&s->b, s->offset, &offset1);
        if (c == '\n')
            break;
        s->offset = offset1;
    }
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
        (c == '_') || (c >= 128);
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
        /* special case for composing */
        if (s->compose_len > 0)
            s->compose_len--;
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
        int cur_ch, len, cur_len, offset1, ret, insert;
        char buf[10];

        cur_ch = eb_nextc(&s->b, s->offset, &offset1);
        cur_len = offset1 - s->offset;
        len = unicode_to_charset(buf, key, s->b.charset);
        insert = (s->insert || cur_ch == '\n');
        
        if (insert) {
            const InputMethod *m;
            int match_len, offset, i;
            
            /* use compose system only if insert mode */
            if (s->compose_len == 0) 
                s->compose_start_offset = s->offset;

            /* insert char */
            eb_insert(&s->b, s->offset, buf, len);
            s->offset += len;

            s->compose_buf[s->compose_len++] = key;
            m = &input_methods[s->input_method];

            for(;;) {
                ret = m->input_match(&match_len, m->data, s->compose_buf, 
                                     s->compose_len);
                if (ret == INPUTMETHOD_NOMATCH) {
                    /* no match : reset compose state */
                    s->compose_len = 0;
                    break;
                } else if (ret == INPUTMETHOD_MORECHARS) {
                    /* more chars expected: do nothing and insert current key */
                    break;
                } else {
                    /* match : delete matched chars */
                    key = ret;
                    offset = s->compose_start_offset;
                    for(i=0;i<match_len;i++)
                        eb_nextc(&s->b, offset, &offset);
                    eb_delete(&s->b, s->compose_start_offset, 
                              offset - s->compose_start_offset);
                    s->compose_len -= match_len;
                    memmove(s->compose_buf, s->compose_buf + match_len,
                            s->compose_len * sizeof(int));
                    /* then insert match */
                    len = unicode_to_charset(buf, key, s->b.charset);
                    eb_insert(&s->b, s->compose_start_offset, buf, len);
                    s->offset += len - (offset - s->compose_start_offset);
                    s->compose_start_offset += len;
                    /* if some compose chars are left, we iterate */
                    if (s->compose_len == 0)
                        break;
                }
            }
        } else {
            if (cur_len == len) {
                eb_write(&s->b, s->offset, buf, len);
            } else {
                eb_delete(&s->b, s->offset, cur_len);
                eb_insert(&s->b, s->offset, buf, len);
            }
            s->offset += len;
        }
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
    if (++yank_current == NB_YANK_BUFFERS)
        yank_current = 0;
    eb_flush(&yank_buffers[yank_current]);
    eb_insert_buffer(&yank_buffers[yank_current], 0, &s->b, p1, len);
    if (kill) {
        eb_delete(&s->b, p1, len);
        s->offset = p1;
    }
}

void do_yank(EditState *s, int dummy)
{
    int size;
    size = yank_buffers[yank_current].total_size;
    if (size > 0) {
        eb_insert_buffer(&s->b, s->offset, &yank_buffers[yank_current], 0, size);
        s->offset += size;
    }
}
void do_yank_pop(EditState *s, int dummy)
{
    /* XXX: should verify if last command was a yank */
    do_undo(s, 0);
    /* XXX: not strictly correct if the ring is not full */
    if (--yank_current < 0)
        yank_current = NB_YANK_BUFFERS - 1;
    do_yank(s, 0);
}


void do_set_mode(EditState *s, int mode)
{
    if (mode == MODE_CYCLE) {
        mode = s->mode_num;
        if (++mode == MODE_LINE)
            mode = 0;
    }
    s->mode_num = mode;
    switch(mode) {
    case MODE_TEXT:
        break;
    case MODE_ASCII:
        s->disp_width = screen.width - 10;
        s->hex_mode = 0;
        break;
    case MODE_HEX:
        s->disp_width = 16;
        s->hex_mode = 1;
        s->hex_nibble = 0;
        break;
    }
}

void do_set_input_method(EditState *s, int input_method)
{
    char buf[128];
    const InputMethod *m;

    if (input_method == -1) {
        if (edit_line(buf, sizeof(buf), NULL, "Input method: ") <= 0) 
            return;
        m = input_methods;
        for(;;) {
            if (m->name == NULL) {
                put_status(s, "'%s' not found", buf);
                return;
            }
            if (!strcmp(buf, m->name))
                break;
            m++;
        }
        input_method = m - input_methods;
    }
    s->input_method = input_method;
    s->selected_input_method = input_method;
}

void do_switch_input_method(EditState *s, int dummy)
{
    if (s->input_method == 0)
         s->input_method = s->selected_input_method;
    else
        s->input_method = 0;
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
    log_reset(b);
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
    CMD( KEY_ESC1(5), do_page_down, -1 )
    CMD( KEY_ESC1(6), do_page_down, 1 )
    CMD( KEY_CTRL('a'), do_bol, 0 )
    CMD( KEY_ESC1(7), do_bol, 0 )
    CMD( KEY_ESC1('H'), do_bol, 0 )
    CMD( KEY_CTRL('e'), do_eol, 0 )
    CMD( KEY_ESC1(8), do_eol, 0 )
    CMD( KEY_ESC1('F'), do_eol, 0 )
    CMD( KEY_ESC1(2), do_insert, 0 )
    CMD( KEY_CTRL('d'), do_delete_char, 0 )
    CMD( KEY_ESC1(3), do_delete_char, 0 )
    CMD( 127, do_backspace, 0 )
    CMD( KEY_CTRL('k'), do_kill_region, 2 )
    CMD( 0, do_set_mark, 0 )
    CMD( KEY_CTRL('w'), do_kill_region, 1 )
    CMD( KEY_META('w'), do_kill_region, 0 )
    CMD( KEY_META('<'), do_bof, 0 )
    CMD( KEY_META('>'), do_eof, 0 )
    CMD( KEY_META('m'), do_set_mode, MODE_CYCLE )
    CMD( KEY_CTRL('y'), do_yank, 0 )
    CMD( KEY_META('y'), do_yank_pop, 0 )
    CMD( KEY_CTRL('i'), do_tab, 0 )
    CMD( KEY_CTRL('q'), do_quote, 0 )
    CMD( KEY_CTRLX(KEY_CTRL('s')), do_save, 0 )
    CMD( KEY_CTRLX(KEY_CTRL('w')), do_save, 1 )
    CMD( KEY_CTRLX(KEY_CTRL('c')), do_quit, 0 )
    CMD( KEY_CTRLX(KEY_CTRL('f')), do_load, 0 )
    CMD( KEY_CTRLX('i'), do_insert_file, 0 )
    CMD( KEY_CTRL('g'), do_break, 0 )
    CMD( KEY_CTRL('s'), do_search, 1 )
    CMD( KEY_CTRL('r'), do_search, -1 )
    CMD( KEY_CTRL('_'), do_undo, 0 )
    CMD( KEY_CTRLX('u'), do_undo, 0 )
    CMD( '\r', do_return, 0 )
    /* international */
    CMD( KEY_CTRLXRET('f'), do_cycle_charset, 0 )
    CMD( KEY_CTRLXRET('b'), do_toggle_bidir, 0 )
    CMD( KEY_CTRLXRET(KEY_CTRL('\\')), do_set_input_method, -1 )
    CMD( KEY_CTRL('\\'), do_switch_input_method, 0 )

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
                     s->b.name,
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
            if (s->input_method) {
                q += sprintf(q, "--%s", input_methods[s->input_method].name);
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
                int len;
                len = unicode_width(c);
                x += len;
                *q++ = c;
                while (len > 1) {
                    *q++ = FILL_CHAR;
                    len--;
                }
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
            q += sprintf(q, "%08x ", offset);
            if (s->mode_num == MODE_HEX) {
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

int edit(EditState *s)
{
    KeyDef *d;
    int key;

    for(;;) {
        mode_table[s->mode_num].display(s);
        term_flush();
        key = get_key();
        if (s->mode_num != MODE_LINE) {
            put_status(s, "");
        }
        d = key_table;
        while (d->key != 0xffff && d->key != key)
            d++;
        /* if not undo, reset undo pointer */
        if (d->action != do_undo)
            s->b.log_current = 0;
        if (d->key != 0xffff) {
            /* special case for hex mode */
            s->hex_nibble = 0; 
            /* special case for character composing */
            if (d->action != do_backspace)
                s->compose_len = 0;
            d->action(s, d->val);
            if (s->abort)
                return s->abort;
        } else {
            if (!KEY_SPECIAL(key))
                do_char(s, key);
        }
    }
}

EditState global_state;
Screen screen;

void print_at(EditState *s, int y, const unsigned int *str)
{
    unsigned int ubuf[MAX_SCREEN_WIDTH];
    int x, w, i;
    unsigned int cc, padcc;

    if (s) {
        y = s->ytop + (short)y;
        x = 0;
        w = s->width;
    } else {
        w = screen.width;
        x = 0;
    }

    for(i=0;i<w;i++) {
        cc = str[i];
        if (cc == 0)
            break;
        ubuf[i] = cc;
    }
    padcc = ' ';
    for(;i<w;i++)
        ubuf[i] = padcc;
    term_print_at(x, y, ubuf, w);
}

void put_status(EditState *s, const char *fmt, ...)
{
    char buf[256];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    print_at_byte(NULL, screen.height - 1, buf);
    va_end(ap);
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

    strcpy(s->b.filename, filename);
    s->b.name = s->b.filename;
    if ((p=strrchr(s->b.filename, '/')) != NULL)
        s->b.name = p + 1;
}

int detect_binary(const unsigned char *buf, int size)
{
    int i, c;

    for (i = 0; i < size; i++) {
        c = buf[i];
	if (c < 32 && (c != '\r' && c != '\n' && c != '\t' && c != '\e'))
	    return 1;
    }
    return 0;
}

void do_load(EditState *s, int init)
{
    char buf[1024];
    int len;

    if (!init) {
        if (edit_line(buf, sizeof(buf), s->b.filename, "Find file: ") < 0)
            return;
    } else {
        /* XXX: invalid cast, should use global variable */
        strcpy(buf, (const char *)init);
    }
    eb_flush(&s->b);
    set_filename(s, buf);
    s->offset = 0;
    s->b.save_log = 1;

    if (mmap_buffer(&s->b, s->b.filename) < 0) {
        put_status(s, "(New file)");
    } else {
        put_status(s, "");
    }

    /* autodetect mode/charset */
    len = eb_read(&s->b, 0, buf, sizeof(buf));

    if (detect_binary(buf, len)) {
        do_set_mode(s, MODE_HEX);
        s->b.charset = CHARSET_LATIN1;
    } else {
        s->b.charset = detect_charset(buf, len);
    }
}

void do_save(EditState *s, int save_as)
{
    char buf[256];

    if (save_as) {
        if (edit_line(buf, sizeof(buf), s->b.filename, "Write file: ") < 0)
            return;
        set_filename(s, buf);
    }
    
    save_buffer(&s->b, s->b.filename);
    put_status(s, "Wrote %s", s->b.filename);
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
    s->abort = 2;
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

        term_flush();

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

    if (argc <= 1) {
        printf("QEmacs version 0.2, Copyright (c) 2000 Fabrice Bellard\n"
               "usage: qe filename\n");
        exit(1);
    }

    charset_init();

    edit_init(s);
    s->show_status = 1;

    term_init();

    do_load(s, (int)argv[1]);

    edit(s);

    term_close();
    return 0;
}
