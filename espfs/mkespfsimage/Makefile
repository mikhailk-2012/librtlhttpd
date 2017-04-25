GZIP_COMPRESSION ?= no
USE_HEATSHRINK ?= yes

HOSTCC ?= gcc
CFLAGS=-I../../lib/heatshrink -I../../include -I.. -std=gnu99 -s
ifeq ("$(GZIP_COMPRESSION)","yes")
CFLAGS		+= -DESPFS_GZIP -lz
endif

ifeq ("$(USE_HEATSHRINK)","yes")
CFLAGS		+= -DESPFS_HEATSHRINK
endif

SRC = main.c heatshrink_encoder.c
TARGET=mkespfsimage

all:
	$(HOSTCC) $(CFLAGS) $(SRC) -o $(TARGET) 

clean:
	rm -f $(TARGET) $(OBJS)
