// WebView2Include.h - the one place that includes Windows + WebView2 SDK headers.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objidl.h>
#include <shlwapi.h>

#include <WebView2.h> // from the Microsoft.Web.WebView2 NuGet package

#ifndef _MSC_VER
#include "WebView2MinGW.h"
#endif
