// The engine's C API (libmware), used on iOS where the player runs in-process.
// On macOS the launcher uses the bundled `openmware-player` executable directly.
#include <TargetConditionals.h>
#if TARGET_OS_IOS
#include "mware/mware.h"
#endif
