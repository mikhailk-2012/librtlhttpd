
#httpd options
GZIP_COMPRESSION ?= no
COMPRESS_W_YUI ?= no
YUI-COMPRESSOR ?= /usr/bin/yui-compressor
USE_HEATSHRINK ?= yes
HTTPD_WEBSOCKETS ?= yes
#USE_OPENSDK ?= no
HTTPD_MAX_CONNECTIONS ?= 5
#For FreeRTOS
HTTPD_STACKSIZE ?= 4096


FREERTOS ?= yes

INCLUDES += libesphttpd/include libesphttpd/espfs libesphttpd/lib/heatshrink

ADD_SRC_C += libesphttpd/soc/soc_rtl8710_httpd_func.c
ADD_SRC_C += libesphttpd/espfs/espfs.c libesphttpd/espfs/heatshrink_decoder.c
#ADD_SRC_C += libesphttpd/core/sha1.c 
ADD_SRC_C += libesphttpd/core/base64.c libesphttpd/core/auth.c
ADD_SRC_C += libesphttpd/core/httpd-freertos.c libesphttpd/core/httpd.c
ADD_SRC_C += libesphttpd/core/httpdespfs.c
ADD_SRC_C += libesphttpd/util/captdns.c
ADD_SRC_C += libesphttpd/util/cgiwebsocket.c
ADD_SRC_C += libesphttpd/util/cgiflash_rtl.c


CFLAGS += -DFREERTOS
CFLAGS += -DHTTPD_MAX_CONNECTIONS=$(HTTPD_MAX_CONNECTIONS)
CFLAGS += -DHTTPD_STACKSIZE=$(HTTPD_STACKSIZE)

ifeq ("$(GZIP_COMPRESSION)","yes")
CFLAGS		+= -DGZIP_COMPRESSION
endif

ifeq ("$(USE_HEATSHRINK)","yes")
CFLAGS		+= -DESPFS_HEATSHRINK
endif

ifeq ("$(HTTPD_WEBSOCKETS)","yes")
CFLAGS		+= -DHTTPD_WEBSOCKETS
endif


