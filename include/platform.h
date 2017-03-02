#ifndef PLATFORM_H
#define PLATFORM_H


#ifdef FREERTOS

typedef struct RtosConnType RtosConnType;
typedef RtosConnType* ConnTypePtr;

#include "logging.h"


//#define httpd_printf(fmt, ...) DiagPrintf(fmt, ##__VA_ARGS__)
//#define httpd_printf(fmt, ...)
#define malloc pvPortMalloc
#define free   vPortFree

#endif
#endif
