#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Blob "SNT1" cua giong en-hfc-26k (24 kHz, ma phoneme Piper en-us, 166 ky hieu), nam trong flash. */
const uint8_t *snt_tiny_model_en_hfc_26k(size_t *bytes);

#ifdef __cplusplus
}
#endif
