########################################################
# Configuration
# 
# Define CONFIG_ALL_KMAPS it to include all key maps
#
#CONFIG_ALL_KMAPS=y

CFLAGS=-Wall -O2 -g 
#CFLAGS+=-fomit-frame-pointer
#CPU dependent flags
CFLAGS+=-m386 -malign-functions=0
LDFLAGS=

########################################################
# do not modify after this

ifdef CONFIG_ALL_KMAPS
DEFINES += -DCONFIG_ALL_KMAPS
endif

OBJS=qe.o charset.o buffer.o tty.o qfribidi.o 
ifdef CONFIG_ALL_KMAPS
OBJS+=kmaps.o
endif

all: qe

qe_g: $(OBJS)
	gcc $(LDFLAGS) -o $@ $^

qe: qe_g
	strip -s -R .comment -R .note -o $@ $<
	@ls -l $@

qe.o: qe.c qe.h qfribidi.h

charset.o: charset.c qe.h

buffer.o: buffer.c qe.h

tty.o: tty.c qe.h

qfribidi.o: qfribidi.c qfribidi.h

%.o : %.c
	gcc $(DEFINES) $(CFLAGS) -o $@ -c $<

clean:
	rm -f *.o *~ qe qe_g qfribidi kmaptoqe

install: qe
	install qe /usr/local/bin

tar:
	( cd .. ; tar zcvf qemacs-0.2.tar.gz qemacs --exclude CVS )

#
# Test for bidir algorithm
#
qfribidi: qfribidi.c
	gcc $(CFLAGS) -DTEST -o $@ $<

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
	gcc $(CFLAGS) -o $@ $<

kmaps.c: kmaptoqe Makefile
	./kmaptoqe $(KMAPS) > kmaps.c
