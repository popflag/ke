
/* charset.c */

typedef unsigned char u8;

enum Charset {
    CHARSET_LATIN1 = 0,
    CHARSET_UTF8,
    CHARSET_NB,
};

void charset_init(void);
int unicode_to_charset(char *buf, unsigned int c, int charset);
unsigned int charset_to_unicode(const char *buf1, int charset);

extern unsigned char utf8_length[256];

extern inline int charset_length(unsigned int c, int charset)
{
    switch(charset) {
    default:
    case CHARSET_LATIN1:
        return 1;
    case CHARSET_UTF8:
        return utf8_length[c];
    }
}

int unicode_width(unsigned int ucs);
