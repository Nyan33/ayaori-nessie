// SPDX-License-Identifier: AGPL-3.0-only
#include "nessie.hpp"
extern "C" AY_EXPORT const AyApi* ayaori_plugin(uint32_t version) {
    return aychip::Device<nessie::Nessie>::api(version);
}
