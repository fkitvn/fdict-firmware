/* FDict: blob giong en-hfc-26k nhung trong app (EMBED_FILES). */
#include "snt_tiny_model.h"

extern const uint8_t _binary_tiny_f16_bin_start[];
extern const uint8_t _binary_tiny_f16_bin_end[];

const uint8_t *snt_tiny_model_en_hfc_26k(size_t *bytes)
{
    if (bytes) *bytes = (size_t)(_binary_tiny_f16_bin_end - _binary_tiny_f16_bin_start);
    return _binary_tiny_f16_bin_start;
}
