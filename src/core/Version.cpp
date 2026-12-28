#include "Version.h"

// The only file that is compiled again when the number changes
const char* ek::version() noexcept { return EASYKEYS_VERSION_TEXT; }
