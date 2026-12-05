
#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#define _CRTIMP
#define _CRTIMP2_PURE
#define _VCRTIMP

#define NOMINMAX

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <ole2.h>
#include <exdisp.h>
#include <exdispid.h>
#include <mshtmhst.h>
#include <shellapi.h>
#include "listplug.h"
#include "md4c-html.h"

void dbg_printf(const char* fmt, ...);

#ifdef ACTIVATE_TRACES
#define TRACE(...) dbg_printf(__VA_ARGS__)
#else
#define TRACE(...)
#endif
