#pragma once

#include <stdint.h>

#include "esp_err.h"
#include "esp_adc/adc_cali.h"
#include "hal/adc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#if CONFIG_IDF_TARGET_ESP32
#define ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED 1
typedef enum {
    ADC_CALI_LINE_FITTING_EFUSE_VAL_EFUSE_VREF = 0,
    ADC_CALI_LINE_FITTING_EFUSE_VAL_EFUSE_TP = 1,
    ADC_CALI_LINE_FITTING_EFUSE_VAL_DEFAULT_VREF = 2
} adc_cali_line_fitting_efuse_val_t;
typedef struct {
    adc_unit_t unit_id;
    adc_atten_t atten;
    adc_bitwidth_t bitwidth;
    uint32_t default_vref;
} adc_cali_line_fitting_config_t;
esp_err_t adc_cali_scheme_line_fitting_check_efuse(adc_cali_line_fitting_efuse_val_t *out);
esp_err_t adc_cali_create_scheme_line_fitting(const adc_cali_line_fitting_config_t *config,
                                             adc_cali_handle_t *out);
#else
#define ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED 1
typedef struct {
    adc_unit_t unit_id;
    adc_channel_t chan;
    adc_atten_t atten;
    adc_bitwidth_t bitwidth;
} adc_cali_curve_fitting_config_t;
esp_err_t adc_cali_create_scheme_curve_fitting(const adc_cali_curve_fitting_config_t *config,
                                              adc_cali_handle_t *out);
#endif

#ifdef __cplusplus
}
#endif
