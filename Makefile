########################################################
# Configuration
#
# Define CONFIG_TINY to have the smallest version (all other defines
# are set to default values)
#CONFIG_TINY=y
#
# Define CONFIG_X11 to add X11 support (tty is still supported)
# Define CONFIG_XFT to add X11 antialiased/Truetype fonts support with Xft.
CONFIG_X11=y
#CONFIG_XFT=y
#
# Define CONFIG_ALL_MODES to include all edit modes
#
CONFIG_ALL_MODES=y
#
# Define CONFIG_UNICODE_JOIN to include unicode bidi/script handling
#
CONFIG_UNICODE_JOIN=y
# 
# Define CONFIG_ALL_KMAPS it to include generic key map handling
#
CONFIG_ALL_KMAPS=y
#
# Define it to include HTML/XML/CSS2 graphical display and editing
#
CONFIG_HTML=y
#
# Define it to include graphical docbook mode
#
CONFIG_DOCBOOK=y
#
# Define it to include dynamic loaded module support
#
#CONFIG_DLL=y
#
# Define CONFIG_WIN32 to test windows compiling
#
#CONFIG_WIN32=y

HOST_CC=gcc
CC=$(HOST_CC)
PROFILE=
CFLAGS=-Wall -O2 -g $(PROFILE)
#CFLAGS+=-fomit-frame-pointer
#CPU dependent flags
CFLAGS+=-m386 -malign-functions=0
LDFLAGS= $(PROFILE)
STRIP=strip -s -R .comment -R .note
DEFINES=
prefix=/usr/local

########################################################
# do not modify after this

ifdef CONFIG_DOCBOOK
CONFIG_HTML=y
endif

ifdef CONFIG_TINY
CONFIG_X11=
CONFIG_ALL_MODES=
CONFIG_UNICODE_JOIN=
CONFIG_ALL_KMAPS=
CONFIG_HTML=
DEFINES+=-DCONFIG_TINY
endif

ifdef CONFIG_WIN32
CC=i386-mingw32msvc-gcc
STRIP=i386-mingw32msvc-strip
CONFIG_ALL_KMAPS=
CONFIG_X11=
CONFIG_DLL=
EXE=.exe
endif

QE_VERSION=0.3pre11

DEFINES+=-DQE_VERSION=\"$(QE_VERSION)\"

ifdef CONFIG_ALL_KMAPS
DEFINES+= -DCONFIG_ALL_KMAPS
endif
ifdef CONFIG_UNICODE_JOIN
DEFINES+= -DCONFIG_UNICODE_JOIN
endif
ifdef CONFIG_ALL_MODES
DEFINES+= -DCONFIG_ALL_MODES
endif
ifdef CONFIG_DLL
DEFINES+= -DCONFIG_DLL
LIBS+=-ldl
# export some qemacs symbols
LDFLAGS+=-Wl,-E
endif

OBJS=qe.o charset.o buffer.o \
     input.o unicode_join.o display.o util.o hex.o list.o
ifndef CONFIG_WIN32
OBJS+= tty.o 
endif

ifdef CONFIG_ALL_MODES
OBJS+= unihex.o clang.o xml.o mpeg.o bufed.o
ifndef CONFIG_WIN32
OBJS+= shell.o dired.o 
endif
endif

ifdef CONFIG_X11
OBJS+= x11.o
ifdef CONFIG_XFT
DEFINES+= -DCONFIG_XFT
LIBS+=-lXft
endif
LIBS+= -L/usr/X11R6/lib -lX11
endif

ifdef CONFIG_HTML
OBJS+=css.o cssparse.o html.o default_style.o
endif

ifdef CONFIG_DOCBOOK
OBJS+=docbook.o docbook_style.o
endif

ifdef CONFIG_UNICODE_JOIN
OBJS+= arabic.o indic.o qfribidi.o unihex.o
endif

ifdef CONFIG_FB
# not terminated yet
OBJS+= cfb.o
endif

# must be the last object
OBJS+= qeend.o

TARGETS=qe$(EXE)

all: $(TARGETS)

qe_g: $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

qe$(EXE): qe_g
	cp $< $@
	$(STRIP) $@
	@ls -l $@

qe.o: qe.c qe.h qfribidi.h

html.o: html.c css.h qe.h

css.o: css.c css.h qfribidi.h cssid.h

cssparse.o: cssparse.c css.h cssid.h

charset.o: charset.c qe.h

buffer.o: buffer.c qe.h

tty.o: tty.c qe.h

qfribidi.o: qfribidi.c qfribidi.h

%.o : %.c
	$(CC) $(DEFINES) $(CFLAGS) -o $@ -c $<

clean:
	rm -f *.o *~ TAGS gmon.out core \
           qe qe_g qe.exe qfribidi kmaptoqe ligtoqe csstoqe

install: qe qe.1
	install -m 755 qe $(prefix)/bin
	mkdir -p $(prefix)/share/qe
	install kmaps ligatures $(prefix)/share/qe
	install qe.1 $(prefix)/man/man1

TAGS: force
	etags *.[ch]

force:

#
# tar archive for distribution
#

FILES=Changelog COPYING README TODO qe.1 config.eg \
Makefile qe.tcc qemacs.spec \
cfb.h hex.c charset.c html.c qe.c htmlent.h qe.h tty.c \
css.c cssid.h indic.c unicode_join.c css.h input.c qeconfig.h \
cssparse.c qeend.c unihex.c arabic.c csstoqe.c kmaptoqe.c util.c \
bufed.c default_style.c qestyles.h x11.c buffer.c ligtoqe.c \
qfribidi.c clang.c xml.c dired.c list.c qfribidi.h cfb.c \
display.c mpeg.c shell.c \
docbook.c docbook.css docbook_style.c \
unifont.lig kmaps default_style.css xterm-146-dw-patch \
ligatures \
tests/HELLO.txt tests/TestPage.txt tests/test-hebrew \
tests/test-capital-rtl tests/test-capital-rtl.ref \
plugin-example/Makefile  plugin-example/my_plugin.c

FILE=qemacs-$(QE_VERSION)
FILES:=$(addprefix $(FILE)/,$(FILES))

tar:
	rm -rf /tmp/$(FILE)
	cp -r ../qemacs /tmp/$(FILE)
	( cd /tmp ; tar zcvf ~/$(FILE).tar.gz $(FILES) )
	rm -rf /tmp/$(FILE)

#
# Test for bidir algorithm
#
qfribidi: qfribidi.c
	$(HOST_CC) $(CFLAGS) -DTEST -o $@ $<

#
# build default style sheet file
#
csstoqe: csstoqe.c
	$(HOST_CC) $(CFLAGS) -o $@ $<

default_style.c: default_style.css csstoqe
	./csstoqe qe_default_style_sheet < $< > $@

docbook_style.c: docbook.css csstoqe
	./csstoqe docbook_style < $< > $@

#
# build ligature table
#
ligtoqe: ligtoqe.c
	$(HOST_CC) $(CFLAGS) -o $@ $<

ligatures: unifont.lig ligtoqe
	./ligtoqe unifont.lig $@

#
# Only useful if you want to build your own maps from yudit maps
#
KMAPS=Arabic.kmap ArmenianEast.kmap ArmenianWest.kmap Chinese-CJ.kmap \
      Cyrillic.kmap Czech.kmap DE-RU.kmap Danish.kmap Dutch.kmap \
      Esperanto.kmap Ethiopic.kmap French.kmap Georgian.kmap German.kmap \
      Greek.kmap GreekMono.kmap Guarani.kmap Hebrew.kmap Hungarian.kmap \
      KOI8_R.kmap Kana.kmap Lithuanian.kmap Mnemonic.kmap Polish.kmap \
      Russian.kmap SGML.kmap TeX.kmap Troff.kmap VNtelex.kmap \
      Vietnamese.kmap XKB_iso8859-4.kmap
#     Hangul.kmap Hangul2.kmap Hangul3.kmap Unicode2.kmap 
KMAPS_DIR=/usr/local/share/yudit/data
KMAPS:=$(addprefix $(KMAPS_DIR)/, $(KMAPS))

kmaptoqe: kmaptoqe.c
	$(CC) $(CFLAGS) -o $@ $<

kmaps: kmaptoqe $(KMAPS)
	./kmaptoqe $@ $(KMAPS)
