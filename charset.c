/*
 * Charset functions for QEmacs
 * Copyright (c) 2000 Fabrice Bellard.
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
#include <string.h>
#include "qe.h"

const char *charset_str[CHARSET_NB] = {
    "8859-1",
    "UTF8",
};

unsigned char utf8_length[256];

static const unsigned int min_code[7] = {
    0, 0, 0x80, 0x800, 0x10000, 0x00200000, 0x04000000,
};

static const unsigned char first_code_mask[7] = {
    0, 0, 0x1f, 0xf, 0x7, 0x3, 0x1,
};

void charset_init(void)
{
    int l, i, n;

    memset(utf8_length, 0, 256); /* length = 0: invalid char */
    memset(utf8_length, 1, 128);

    i = 0xc0;
    l = 2;
    while (l <= 6) {
        n = first_code_mask[l] + 1;
        while (n > 0) {
            utf8_length[i++] = l;
            n--;
        }
        l++;
    }
}

int unicode_to_charset(char *buf, unsigned int c, int charset)
{
    char *q;

    q = buf;
    switch(charset) {
    default:
    case CHARSET_LATIN1:
        *q++ = c;
        break;
    case CHARSET_UTF8:
        if (c < 0x80) {
            *q++ = c;
        } else {
            if (c < 0x800) {
                *q++ = (c >> 6) | 0xc0;
            } else {
                if (c < 0x10000) {
                    *q++ = (c >> 12) | 0xe0;
                } else {
                    if (c < 0x00200000) {
                        *q++ = (c >> 18) | 0xf0;
                    } else {
                        if (c < 0x04000000) {
                            *q++ = (c >> 24) | 0xf8;
                        } else {
                            *q++ = (c >> 30) | 0xfc;
                            *q++ = ((c >> 24) & 0x3f) | 0x80;
                        }
                        *q++ = ((c >> 18) & 0x3f) | 0x80;
                    }
                    *q++ = ((c >> 12) & 0x3f) | 0x80;
                }
                *q++ = ((c >> 6) & 0x3f) | 0x80;
            }
            *q++ = (c & 0x3f) | 0x80;
        }
        break;
    }
    *q = '\0';
    return q - buf;
}

unsigned int charset_to_unicode(const char *buf1, int charset)
{
    unsigned int c, c1;
    u8 *buf = (u8 *)buf1;
    int i, l;

    switch(charset) {
    default:
    case CHARSET_LATIN1:
        return buf[0];
    case CHARSET_UTF8:
        c = buf[0];
        l = utf8_length[c];
        if (l == 1) {
            /* fast case for ASCII */
            return c;
        } else if (l == 0) {
            return INVALID_CHAR;
        } else {
            c = c & first_code_mask[l];
            for(i=1;i<l;i++) {
                c1 = buf[i];
                if (c1 < 0x80 ||
                    c1 >= 0xc0)
                    return INVALID_CHAR;
                c = (c << 6) | (c1 & 0x3f);
            }
            if (c < min_code[l])
                return INVALID_CHAR;
            /* exclude surrogate pairs and special codes */
            if ((c >= 0xd800 && c <= 0xdfff) ||
                c == 0xfffe || c == 0xffff)
                return INVALID_CHAR;
        }
        return c;
    }
}


/* detect the charset. Actually only UTF8 is detected */
enum Charset detect_charset (const unsigned char *buf, int size)
{
    int i, l, c, has_utf8;

    has_utf8 = 0;
    for(i = 0; i < size;) {
        c = buf[i++];
        if (c >= 0x80 && c < 0xc0)
            goto no_utf8;
        l = utf8_length[c];
        while (l > 1) {
            has_utf8 = 1;
            if (i >= size)
                break;
            c = buf[i++];
            if (!(c >= 0x80 && c < 0xc0)) {
            no_utf8:
                has_utf8 = 0;
                break;
            }
            l--;
        }
    }
    if (has_utf8)
        return CHARSET_UTF8;
    else
        return CHARSET_LATIN1;
}

void umemmove(unsigned int *dest, unsigned int *src, int len)
{
    memmove(dest, src, len * sizeof(unsigned int));
}

int utf8_to_unicode(unsigned int *dest, int dest_length, 
                    const char *str)
{
    const char *p;
    unsigned int *uq, *uq_end, c;

    if (dest_length <= 0)
        return 0;

    p = str;
    uq = dest;
    uq_end = dest + dest_length - 1;
    for(;;) {
        if (uq >= uq_end)
            break;
        c = *(u8 *)p;
        if (c == '\0')
            break;
        if (c >= 128) {
            *uq++ = charset_to_unicode(p, CHARSET_UTF8);
            p += utf8_length[c];
        } else {
            p++;
            *uq++ = c;
        }
    }
    *uq = 0;
    return uq - dest;
}
