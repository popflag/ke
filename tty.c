/*
 * TTY handling for QEmacs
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

static void tty_resize(int sig);
static void term_exit(void);

static struct termios oldtty;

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

    atexit(term_exit);
    signal(SIGWINCH, tty_resize);
    tty_resize(0);
}

void term_close(void)
{
    /* go to the last line */
    printf("\e[%d;%dH\e[K", screen.height, 1);
    fflush(stdout);
}

static void term_exit(void)
{
    tcsetattr (0, TCSANOW, &oldtty);
}

static void tty_resize(int sig)
{
    Screen *s = &screen;
    struct winsize ws;

    s->width = 80;
    s->height = 24;
    if (ioctl(0, TIOCGWINSZ, &ws) == 0) {
        s->width = ws.ws_col;
        s->height = ws.ws_row;
    }
    if (s->shadow)
        free(s->shadow);
    s->shadow = malloc(s->width * s->height * sizeof(unsigned int));
    memset(s->shadow, 0, s->width * s->height * sizeof(unsigned int));
    global_state.width = s->width;
    global_state.height = s->height - 2;
}

/* str is a unicode string. Its higher bits may contain
   attributes. The special fill character 'FILL_CHAR' is used when we
   deal with double width chars. */
void term_print_at(int x, int y, const unsigned int *str, int len)
{
    unsigned int *ptr;
    int charset, cc;
    char buf[10];
    Screen *sc = &screen;
                       
    ptr = sc->shadow + y * sc->width + x;
    if (memcmp(ptr, str, len * sizeof(int)) != 0) {
        memcpy(ptr, str, len * sizeof(int));
	printf("\e[%d;%dH", y + 1, x + 1);
        charset = sc->charset;
        for (; len > 0; len--) {
	    cc = *str++;
            if (cc == FILL_CHAR)
                continue;
            /* do not display escape codes */
            if (cc < 32 || (cc >= 128 && cc < 128 + 32)) {
                buf[0] = '.';
                buf[1] = '\0';
            } else {
                unicode_to_charset(buf, cc, charset);
            }
            printf("%s", buf);
        }
    }
}

void term_flush(void)
{
    fflush(stdout);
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
    int ch, n;

    for(;;) {
        ch = get_unicode_key();
        if (ch == '\e') {
            ch = get_unicode_key();
            if (ch == '[' || ch == 'O') {
                n = 0;
                for(;;) {
                    ch = get_unicode_key();
                    if (!isdigit(ch)) {
                        switch(ch) {
                        case '~':
                            return KEY_ESC1(n);
                        default:
                            /* xterm CTRL-arrows */
                            if (n == 5 && ch >= 'A' && ch <= 'D')
                                ch += 'a' - 'A';
                            return KEY_ESC1(ch);
                        }
                    } else {
                        n = n * 10 + ch - '0';
                    }
                }
            } else {
                return KEY_META(ch);
            }
        } else if (ch == CTRL('x')) {
            ch = get_unicode_key();
            if (ch == '\r') {
                ch = get_unicode_key();
                return KEY_CTRLXRET(ch);
            } else {
                return KEY_CTRLX(ch);
            }
        } else {
            return ch;
        }
    }
}

