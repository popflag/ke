typedef unsigned char u8;
struct EditState;

/* charset.c */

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
enum Charset detect_charset (const unsigned char *buf, int size);

/* buffer.c */

#define MAX_PAGE_SIZE 4096
//#define MAX_PAGE_SIZE 16

#define NB_LOGS_MAX 50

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
    /* undo system */
    int save_log;    /* if true, each buffer operation is loged */
    int log_first_index, log_new_index, log_current;
    struct LogBuffer *log_table;
    int nb_logs;

    /* file info */
    char filename[256];
    char *name;
} EditBuffer;

/* the log buffer is used for the undo operation */
enum LogOperation {
    LOGOP_FREE = 0,
    LOGOP_WRITE,
    LOGOP_INSERT,
    LOGOP_DELETE,
};

typedef struct LogBuffer {
    u8 op;
    u8 was_modified;
    int offset;
    int size;
    EditBuffer eb;
} LogBuffer;

int eb_read(EditBuffer *b, int offset, u8 *buf, int size);
void eb_write(EditBuffer *b, int offset, u8 *buf, int size);
void eb_insert_buffer(EditBuffer *dest, int dest_offset, 
                      EditBuffer *src, int src_offset, 
                      int size);
void eb_insert(EditBuffer *b, int offset, u8 *buf, int size);
void eb_delete(EditBuffer *b, int offset, int size);
void log_reset(EditBuffer *b);
void eb_flush(EditBuffer *b);
int eb_nextc(EditBuffer *b, int offset, int *next_ptr);
int eb_prevc(EditBuffer *b, int offset, int *prev_ptr);
int eb_goto_pos(EditBuffer *b, int line1, int col1);
int eb_get_pos(EditBuffer *b, int *line_ptr, int *col_ptr, int offset);
void do_undo(struct EditState *s, int dummy);


/* tty.c */

#define KEY_META(c) ((c) | 0xe000)
#define KEY_ESC1(c) ((c) | 0xe100)
#define KEY_CTRLX(c) ((c) | 0xe200)
#define KEY_CTRLXRET(c) ((c) | 0xe300)
#define KEY_CTRL(c) ((c) & 0x1f)
#define KEY_SPECIAL(c) (((c) >= 0xe000 && (c) < 0xf000) || ((c) >= 0 && (c) < 32))

#define MAX_SCREEN_WIDTH 256
#define FILL_CHAR 0xffffffff

typedef struct Screen {
    int width, height;
    unsigned int *shadow; /* the screen is stored in unicode */
    enum Charset charset; /* the charset of the TTY */
} Screen;

extern Screen screen;

void term_init(void);
void term_close(void);
void term_print_at(int x, int y, const unsigned int *str, int len);
void term_flush(void);

int get_unicode_key(void);
int get_key(void);


/* qe.c */

typedef struct EditState {
    EditBuffer b;
    int offset;     /* offset of the cursor */
    /* on screen */
    int line_top; /* character on top of the screen */
    int offset_top; 
    int insert;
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
    /* compose state for input method */
    int input_method; /* current input method */
    int selected_input_method; /* selected input method (used to switch) */
    unsigned int compose_buf[20];
    int compose_len;
    int compose_start_offset;
} EditState;

#define INPUTMETHOD_NOMATCH   (-1)
#define INPUTMETHOD_MORECHARS (-2)

typedef struct InputMethod {
    const char *name;
    /* input match returns: 
       ch >= 0 if a character ch of len '*match_len_ptr' in buf was found, 
       INPUTMETHOD_NOMATCH if no match was found 
       INPUTMETHOD_MORECHARS if more chars need to be typed to find
       a suitable completion 
     */
    int (*input_match)(int *match_len_ptr, 
                       const u8 *data, const unsigned int *buf, int len);
    const u8 *data;
} InputMethod;

int default_input(int *match_len_ptr,
                  const u8 *data, const unsigned int *buf, int len);
int unicode_input(int *match_len_ptr,
                  const u8 *data, const unsigned int *buf, int len);
int kmap_input(int *match_len_ptr,
               const u8 *data, const unsigned int *buf, int len);
extern const InputMethod input_methods[];

extern EditState global_state;
void put_status(EditState *s, const char *fmt, ...);
