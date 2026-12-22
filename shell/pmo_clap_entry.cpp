// SPDX-License-Identifier: GPL-3.0-or-later
#include <clap/clap.h>

extern "C" {
bool clap_init(const char* plugin_path);
void clap_deinit(void);
const void* clap_get_factory(const char* factory_id);

#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wattributes"
#endif

CLAP_EXPORT extern const clap_plugin_entry_t clap_entry = {CLAP_VERSION, clap_init, clap_deinit,
                                                           clap_get_factory};

#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif
}
