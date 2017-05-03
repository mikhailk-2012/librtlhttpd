#ifndef PLATFORM_H
#define PLATFORM_H


#ifdef FREERTOS

typedef struct RtosConnType RtosConnType;
typedef RtosConnType* ConnTypePtr;

#include "platform_stdlib.h"
#include "soc_rtl8710_httpd_func.h"
#include "rtl8195a.h"
#include "logging.h"



#define malloc pvPortMalloc
#define free   vPortFree
#define zalloc(p) pvPortZalloc(p)

#define httpd_strcasecmp(x1, x2) __httpd_strcasecmp(x1, x2)



#endif
#endif
