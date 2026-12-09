#ifndef WEB_PORT_WEB_COMPAT_H
#define WEB_PORT_WEB_COMPAT_H

#include "string.h"
#include <math.h>
#include "tex_len.h"

/*
 * The PAL GameCube file-select uses separate German-only vertex arrays that
 * are not part of the web asset set. Reuse the original generic vertex arrays
 * for the browser target; console platform builds retain their own paths.
 */
#if PLATFORM_WEB
/* IDO's libm data symbol is the standard quiet NaN on WASM. */
#ifndef __libm_qnan_f
#define __libm_qnan_f NAN
#endif
#define gOptionsMenuHeadersGERVtx gOptionsMenuHeadersVtx
#define gOptionsMenuSettingsGERVtx gOptionsMenuSettingsVtx
#endif

#ifndef bzero
#define bzero(destination, length) memset((destination), 0, (length))
#endif

#ifndef bcopy
#define bcopy(source, destination, length) memmove((destination), (source), (length))
#endif

#endif
