#!/bin/sh
#
# QEmacs can be compiled directly with TinyCC. Launch this script to
# compile and execute qemacs with TinyCC.
#
tcc -lX11 -DQE_VERSION=\"0.3tcc\" \
           -i qe.c -i charset.c -i buffer.c -i input.c -i unicode_join.c \
           -i display.c -i tty.c -i util.c -i hex.c -i list.c \
           -i c_mode.c -i shell.c \
           -i x11.c \
           qeend.c $*
