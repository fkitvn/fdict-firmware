#pragma once
/* FDict: <endian.h> cho espeak-ng tren ESP-IDF (newlib chi co <machine/endian.h>/<sys/endian.h>). */
#if defined(__has_include_next)
#if __has_include_next(<endian.h>)
#include_next <endian.h>
#else
#include <machine/endian.h>
#endif
#else
#include <machine/endian.h>
#endif
