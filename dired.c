/*
 * Directory editor mode for QEmacs.
 * Copyright (c) 2001, 2002 Fabrice Bellard.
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
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <sys/stat.h>
#include <termios.h>
#include "qe.h"

typedef struct ListState {
    int first_item; /* first displayed item */
    int highlighted_item; /* cursor position */
    StringArray items;

    /* dired specific */
    char path[1024];
    EditState *last_active_window;
} ListState;

static void open_new_file(EditState *s);

/* XXX: use a standard text buffer ? */
static void list_display(EditState *s)
{
    QEmacsState *qs = s->qe_state;
    ListState *hs = s->mode_data;
    QEStyleDef default_style, selected_style, *style;
    QEFont *font;
    int y, index, line_height, len, nb_lines;
    StringItem *item;
    unsigned int ubuf[256];

    get_style(s, &default_style, 0);
    get_style(s, &selected_style, QE_STYLE_SELECTION);

    /* draw background */
    fill_rectangle(s->screen, s->xleft, s->ytop, 
                   s->width, s->height, 
                   default_style.bg_color);

    font = select_font(s->screen,
                       default_style.font_style, default_style.font_size);

    line_height = font->ascent + font->descent;

    /* compute first_item if needed */
    nb_lines = s->height / line_height;
    if (hs->highlighted_item < hs->first_item) {
        hs->first_item = hs->highlighted_item;
    } else if (hs->highlighted_item >= hs->first_item + nb_lines) {
        hs->first_item = hs->highlighted_item - (nb_lines - 1);
    }

    /* draw each item */
    y = 0;
    index = hs->first_item;
    while (index < hs->items.nb_items) {
        item = hs->items.items[index];
        /* if selected, draw it specifically */
        if (item->selected) {
            style = &selected_style;
            fill_rectangle(s->screen, s->xleft, s->ytop + y, 
                           s->width, line_height, 
                           style->bg_color);
        } else {
            style = &default_style;
        }
        
        len = utf8_to_unicode(ubuf, sizeof(ubuf) / sizeof(ubuf[0]),
                              item->str);
        draw_text(s->screen, font, s->xleft, s->ytop + y + font->ascent, 
                  ubuf, len, style->fg_color);

        /* draw cursor */
        if (index == hs->highlighted_item &&
            qs->active_window == s) {
            fill_rectangle(s->screen, s->xleft, s->ytop + y, 
                           s->width, line_height, 
                           QECOLOR_XOR);
        }

        index++;
        y += line_height;
        /* stop if enough lines drawn */
        if (y >= s->height)
            break;
    }

    /* open file so that user can see it before it is selected */
    open_new_file(s);
}

static void list_move_up_down(EditState *s, int dir)
{
    ListState *hs = s->mode_data;

    hs->highlighted_item += dir;
    if (hs->highlighted_item < 0)
        hs->highlighted_item = 0;
    else if (hs->highlighted_item >= hs->items.nb_items)
        hs->highlighted_item = hs->items.nb_items - 1;
}

static void list_scroll_up_down(EditState *s, int dir)
{
    QEStyleDef default_style;
    QEFont *font;
    int line_height, step;

    /* compute scroll steps */
    get_style(s, &default_style, 0);
    font = select_font(s->screen,
                       default_style.font_style, default_style.font_size);
    line_height = font->ascent + font->descent;
    
    step = (s->height / line_height) - 1;
    if (step < 1)
        step = 1;
    list_move_up_down(s, dir * step);
}

static void list_move_bol(EditState *s)
{
    ListState *hs = s->mode_data;

    hs->highlighted_item = 0;
}

static void list_move_eol(EditState *s)
{
    ListState *hs = s->mode_data;

    if (hs->items.nb_items > 0)
        hs->highlighted_item = hs->items.nb_items - 1;
}

static void list_toggle_selection(EditState *s)
{
    ListState *hs = s->mode_data;
    int index;

    index = hs->highlighted_item;
    if (index < 0 || index >= hs->items.nb_items)
        return;
    hs->items.items[index]->selected = !hs->items.items[index]->selected;
    list_move_up_down(s, 1);
}

void dired_free(EditState *s)
{
    ListState *hs = s->mode_data;
    int i;
    
    /* free opaques */
    for(i=0;i<hs->items.nb_items;i++) {
        free(hs->items.items[i]->opaque);
    }

    free_strings(&hs->items);

    /* reset cursor position */
    hs->first_item = 0;
    hs->highlighted_item = 0;
}

/* sort alphabetically with directories first */
static int dired_sort_func(const void *p1, const void *p2)
{
    StringItem *item1 = *(StringItem **)p1;
    StringItem *item2 = *(StringItem **)p2;
    int len1, len2, is_dir1, is_dir2;

    len1 = strlen(item1->str);
    len2 = strlen(item2->str);
    is_dir1 = (strchr(item1->str, '/') != NULL);
    is_dir2 = (strchr(item2->str, '/') != NULL);
    
    if (is_dir1 != is_dir2)
        return is_dir2 - is_dir1;
    else
        return strcmp(item1->str, item2->str);
}

#define MAX_COL_FILE_SIZE 32

void build_dired_list(EditState *s, const char *path)
{
    ListState *hs = s->mode_data;
    FindFileState *ffs;
    char filename[1024];
    char line[1024], buf[1024];
    const char *p;
    struct stat st;
    int ct, len;
    StringItem *item;

    /* free previous list, if any */
    dired_free(s);

    canonize_path(hs->path, sizeof(hs->path), path);

    ffs = find_file_open(hs->path, "*");
    while (!find_file_next(ffs, filename, sizeof(filename))) {
        if (lstat(filename, &st) < 0)
            continue;
        p = basename(filename);

        /* exclude redundant '.' and '..' */
        if (!strcmp(p, ".") || !strcmp(p, ".."))
            continue;

        strcpy(line, " ");
        pstrcat(line, sizeof(line), p);
        ct = 0;
        if (S_ISDIR(st.st_mode)) {
            ct = '/';
        } else if (S_ISFIFO(st.st_mode)) {
            ct = '|';
        } else if (S_ISSOCK(st.st_mode)) {
            ct = '=';
        } else if ((st.st_mode & 0111) != 0) {
            ct = '*';
        }
        if (ct) {
            buf[0] = ct;
            buf[1] = '\0';
            pstrcat(line, sizeof(line), buf);
        }
        /* pad with ' ' */
        len = strlen(line);
        while (len < MAX_COL_FILE_SIZE)
            line[len++] = ' ';
        line[len] = '\0';
        /* add file size or file info */
        if (S_ISREG(st.st_mode)) {
            sprintf(buf, "%9ld", (long)st.st_size);
        } else if (S_ISDIR(st.st_mode)) {
            sprintf(buf, "%9s", "<dir>");
        } else if (S_ISCHR(st.st_mode) || S_ISBLK(st.st_mode)) {
            int major, minor;
            major = (st.st_rdev >> 8) & 0xff;
            minor = st.st_rdev & 0xff;
            sprintf(buf, "%c%4d%4d", 
                    S_ISCHR(st.st_mode) ? 'c' : 'b', 
                    major, minor);
        } else if (S_ISLNK(st.st_mode)) {
            pstrcat(line, sizeof(line), "-> ");
            len = readlink(filename, buf, sizeof(buf) - 1);
            if (len < 0)
                len = 0;
            buf[len] = '\0';
        } else {
            buf[0] = '\0';
        }
        pstrcat(line, sizeof(line), buf);
        
        item = add_string(&hs->items, line);
        if (item)
            item->opaque = strdup(p);
    }
    find_file_close(ffs);
    qsort(hs->items.items, hs->items.nb_items, 
          sizeof(StringItem *), dired_sort_func);
}

static void get_dired_filename(EditState *s, 
                               char *buf, int buf_size, int index)
{
    ListState *hs = s->mode_data;
    StringItem *item;

    buf[0] = '\0';
    
    if (index < 0 || index >= hs->items.nb_items)
        return;
    item = hs->items.items[index];
    
    /* build filename */
    pstrcpy(buf, buf_size, hs->path);
    pstrcat(buf, buf_size, "/");
    pstrcat(buf, buf_size, (const char *)item->opaque);
}


/* select current item */
static void dired_select(EditState *s)
{
    ListState *hs = s->mode_data;
    struct stat st;
    char filename[1024];
    EditState *e;

    get_dired_filename(s, filename, sizeof(filename), 
                       hs->highlighted_item);

    /* now we can act */
    if (lstat(filename, &st) < 0)
        return;
    if (S_ISDIR(st.st_mode)) {
        build_dired_list(s, filename);
    } else if (S_ISREG(st.st_mode)) {
        e = hs->last_active_window;
        if (e) {
            /* delete dired window */
            do_delete_window(s, 1);
            /* remove preview flag */
            e->b->flags &= ~BF_PREVIEW;
        } else {
            do_load(s, filename);
        }
    }
}

static void open_new_file(EditState *s)
{
    ListState *hs = s->mode_data;
    EditBuffer *b;
    EditState *e;
    char filename[1024];

    e = hs->last_active_window;
    if (!e)
        return;
    /* close previous temporary buffers, if any */
    b = e->b;
    if ((b->flags & BF_PREVIEW) && !b->modified) {
        switch_to_buffer(e, NULL);
        eb_free(b);
    }

    get_dired_filename(s, filename, sizeof(filename), 
                       hs->highlighted_item);
    if (e) {
        do_load(e, filename);
        /* disable wrapping to get nicer display */
        e->wrap = WRAP_TRUNCATE;
        b = e->b;
        if (!b) {
            b = eb_new("*scratch*", BF_SAVELOG);
            e->b = b;
        }
        /* mark buffer as preview, so that it will get recycled if needed */
        b->flags |= BF_PREVIEW;
    }
}


static void dired_parent(EditState *s)
{
    ListState *hs = s->mode_data;
    char filename[1024];
    
    pstrcpy(filename, sizeof(filename), hs->path);
    pstrcat(filename, sizeof(filename), "/..");

    build_dired_list(s, filename);
}

static int dired_mode_init(EditState *s, ModeSavedData *saved_data)
{
    s->wrap = WRAP_TRUNCATE;
    s->interactive = 1;
    set_colorize_func(s, NULL);

    build_dired_list(s, s->b->filename);

    return 0;
}

static void dired_mode_close(EditState *s)
{
    dired_free(s);
}

/* can only apply dired mode on directories */
static int dired_mode_probe(ModeProbeData *p)
{
    if (S_ISDIR(p->mode))
        return 100;
    else
        return 0;
}

/* insert a window to the left. Close all windows which are totally
   under it (XXX: should try to move them first */
static EditState *insert_window_left(EditBuffer *b, int width, int flags)
{
    QEmacsState *qs = &qe_state;
    EditState *e, *e_next, *e_new;

    for(e = qs->first_window; e != NULL; e = e_next) {
        e_next = e->next_window;
        if (e->minibuf) 
            continue;
        if (e->x2 <= width) {
            edit_close(e);
        } else if (e->x1 < width) {
            e->x1 = width;
        }
    }
     
    e_new = edit_new(b, 0, 0, width, qs->height - qs->status_height, 
                     flags | WF_RSEPARATOR);
    do_refresh(qs->first_window);
    return e_new;
}

ModeDef dired_mode = {
    "dired", 
    instance_size: sizeof(ListState),
    mode_probe: dired_mode_probe,
    mode_init: dired_mode_init,
    mode_close: dired_mode_close,
    display: list_display,
    move_up_down: list_move_up_down,
    move_bol: list_move_bol,
    move_eol: list_move_eol,
    scroll_up_down: list_scroll_up_down,
    mode_flags: MODEF_NOCMD,
};

/* open dired window on the left. The directory of the current file is
   used */
static void do_dired(EditState *s)
{
    ListState *hs;
    QEmacsState *qs = s->qe_state;
    EditBuffer *b;
    EditState *e;
    int width, i;
    char filename[1024], *p;

    b = eb_new("*dired*", BF_READONLY | BF_SYSTEM);

    /* set the filename to the directory of the current file */
    pstrcpy(filename, sizeof(filename), s->b->filename);
    p = strrchr(filename, '/');
    if (p)
        *p = '\0';
    set_filename(b, filename);

    width = qs->width / 4;
    e = insert_window_left(b, width, WF_MODELINE);
    do_set_mode(e, &dired_mode, NULL);
    hs = e->mode_data;

    /* if active file is found, go directly on it */
    for(i=0;i<hs->items.nb_items;i++) {
        get_dired_filename(e, filename, sizeof(filename), i);
        if (!strcmp(filename, s->b->filename)) {
            hs->highlighted_item = i;
            break;
        }
    }

    /* modify active window */
    hs->last_active_window = s;
    qs->active_window = e;
}

/* specific dired commands */
static CmdDef dired_commands[] = {
    CMD0( ' ', KEY_CTRL('t'), "list-toggle_selection", list_toggle_selection)
    CMD0( KEY_RET, KEY_RIGHT, "dired-select", dired_select)
    CMD0( KEY_LEFT, KEY_NONE, "dired-parent", dired_parent)
    CMD_DEF_END,
};

static CmdDef dired_global_commands[] = {
    CMD0( KEY_CTRLX(KEY_CTRL('d')), KEY_NONE, "dired", do_dired)
    CMD_DEF_END,
};

static int dired_init(void)
{
    /* first register mode */
    qe_register_mode(&dired_mode);

    qe_register_cmd_table(dired_commands, "dired");
    qe_register_cmd_table(dired_global_commands, NULL);

    return 0;
}

qe_module_init(dired_init);
