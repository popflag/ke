########################################################
# Configuration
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
# Define it to include HTML/XML graphical display and editing
#
CONFIG_HTML=y

CC=gcc
PROFILE=
CFLAGS=-Wall -O2 -g $(PROFILE)
#CFLAGS+=-fomit-frame-pointer
#CPU dependent flags
CFLAGS+=-m386 -malign-functions=0
LDFLAGS= $(PROFILE)
STRIPOPTS=-s -R .comment -R .note 
DEFINES=
prefix=/usr/local

########################################################
# do not modify after this

QE_VERSION=0.3pre7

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

OBJS=qe.o charset.o buffer.o \
     input.o unicode_join.o display.o tty.o util.o hex.o 

ifdef CONFIG_ALL_MODES
OBJS+= unihex.o c_mode.o mpeg.o shell.o dired.o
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

ifdef CONFIG_UNICODE_JOIN
OBJS+= arabic.o indic.o qfribidi.o unihex.o
endif

ifdef CONFIG_FB
# not terminated yet
OBJS+= cfb.o
endif

# must be the last object
OBJS+= qeend.o

TARGETS=qe

all: $(TARGETS)

qe_g: $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

qe: qe_g
	cp $< $@
	strip $(STRIPOPTS) $@
	@ls -l $@

qe.o: qe.c qe.h qfribidi.h

html.o: html.c css.h qe.h

css.o: css.c css.h qfribidi.h 

cssparse.o: cssparse.c css.h

charset.o: charset.c qe.h

buffer.o: buffer.c qe.h

tty.o: tty.c qe.h

qfribidi.o: qfribidi.c qfribidi.h

%.o : %.c
	$(CC) $(DEFINES) $(CFLAGS) -o $@ -c $<

clean:
	rm -f *.o *~ TAGS gmon.out core \
           qe qe_g qfribidi kmaptoqe ligtoqe csstoqe

install: qe qe.1
	install -m 755 qe $(prefix)/bin
	mkdir -p $(prefix)/share/qe
	install kmaps ligatures $(prefix)/share/qe
	install qe.1 $(prefix)/man/man1


FILE=qemacs-$(QE_VERSION)

tar:
	rm -rf /tmp/$(FILE)
	cp -r ../qemacs /tmp/$(FILE)
	( cd /tmp ; tar zcvf ~/$(FILE).tar.gz $(FILE) --exclude CVS --exclude tmp --exclude .cvsignore --exclude tests )
	rm -rf /tmp/$(FILE)

TAGS: force
	etags *.[ch]

force:

#
# Test for bidir algorithm
#
qfribidi: qfribidi.c
	$(CC) $(CFLAGS) -DTEST -o $@ $<

#
# build default style sheet file
#
csstoqe: csstoqe.c
	$(CC) $(CFLAGS) -o $@ $<

default_style.c: default_style.css csstoqe
	./csstoqe < $< > $@

#
# build ligature table
#
ligtoqe: ligtoqe.c
	$(CC) $(CFLAGS) -o $@ $<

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
