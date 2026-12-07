#ifndef WEB_PORT_WEB_COMPAT_H
#define WEB_PORT_WEB_COMPAT_H

#include "string.h"
#include "tex_len.h"

#ifndef bzero
#define bzero(destination, length) memset((destination), 0, (length))
#endif

#ifndef bcopy
#define bcopy(source, destination, length) memmove((destination), (source), (length))
#endif

#endif
