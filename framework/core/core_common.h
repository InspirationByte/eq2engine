//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2014
//////////////////////////////////////////////////////////////////////////////////
// Description: Common core definitions
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#define CORE_COMMON_H

#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>	// memset

#include <limits.h>
#include <malloc.h>
#include <new>
#include <memory>
#include <optional>
#include <type_traits>
#include <tuple>

#if defined(_INC_MINMAX)
#error Please remove minmax from includes
#endif

//---------------
// config vars

#ifndef __has_feature
// GCC does not have __has_feature...
#define __has_feature(feature) 0
#endif

#if __has_feature(address_sanitizer) || defined(__SANITIZE_ADDRESS__)
// must be disiabled when ASAN is on
#define PPMEM_DISABLED
#endif

#if (defined(_RETAIL) || defined(_PROFILE) || defined(__ANDROID__)) && !defined(PPMEM_DISABLED)
#define PPMEM_DISABLED
#endif // _RETAIL

#if !defined(_RETAIL)
#define IMGUI_ENABLED
#endif

//---------------

#include "platform/platform_defs.h"

#include "ds/common_types.h"
#include "core/InterfaceManager.h"
#include "core/Logger.h"

#include "profiler.h"
#include "ppmem.h"
#include "cmdlib.h"

#include "platform/platform.h"
#include "platform/assert.h"
#include "platform/messagebox.h"
#include "platform/stackalloc.h"
#include "platform/eqatomic.h"
#include "platform/eqtimer.h"

#include "ds/refcounted.h"
#include "ds/weakptr.h"
#include "ds/singleton.h"
#include "ds/rawitem.h"

#include "ds/defer.h"
#include "ds/range_for.h"
#include "ds/fluent.h"
#include "ds/function.h"
#include "ds/IFileStream.h"
#include "ds/MemoryStream.h"

#include "ds/Array.h"
#include "ds/ArrayRef.h"

#include "ds/stringref.h"
#include "ds/eqstring.h"
#include "ds/string_utils.h"

#include "ds/mempool.h"
#include "ds/BitArray.h"
#include "ds/Map.h"
#include "ds/List.h"

#include "platform/eqthread.h"
#include "platform/eqaccess.h"
#include "ds/future.h"

// TODO: include individually when needed
#include "math/math_common.h"
