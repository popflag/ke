OBJS=qe.o charset.o qfribidi.o
CFLAGS=-m386 -Wall -O2 -g
#CFLAGS+=-fomit-frame-pointer
LDFLAGS=

all: qe

qe: $(OBJS)
	gcc $(LDFLAGS) -o $@ $^

%.o : %.c
	gcc $(CFLAGS) -o $@ -c $<

clean:
	rm -f *.o *~ qe

install: qe
	install -s qe /usr/local/bin

tar:
	( cd .. ; tar zcvf qemacs-0.1.tar.gz qemacs --exclude CVS )

qfribidi: qfribidi.c
	gcc $(CFLAGS) -DTEST -o $@ $<
