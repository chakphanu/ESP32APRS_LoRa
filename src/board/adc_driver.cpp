#include "adc_driver.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

namespace fw::board::adc
{
namespace
{
struct Unit
{
    adc_oneshot_unit_handle_t oneshot;
    adc_cali_handle_t calibration;
};

// The board ADC owner serializes access. Handles survive worker restarts.
Unit units[SOC_ADC_PERIPH_NUM]{};

bool supported(Channel channel)
{
    if (static_cast<unsigned>(channel.unit) >= SOC_ADC_PERIPH_NUM)
        return false;
#if CONFIG_IDF_TARGET_ESP32C3 && !CONFIG_ADC_ONESHOT_FORCE_USE_ADC2_ON_C3
    // ADC2 oneshot is unsupported on C3 due to hardware errata.
    if (channel.unit == ADC_UNIT_2)
        return false;
#endif
    return static_cast<unsigned>(channel.channel) < SOC_ADC_CHANNEL_NUM(channel.unit);
}

bool createCalibration(adc_unit_t unit, adc_cali_handle_t &handle)
{
    adc_cali_handle_t candidate = nullptr;
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t config{};
    // Match Arduino's per-unit scheme, including its C6 channel compensation.
    config.chan = ADC_CHANNEL_0;
    config.unit_id = unit;
    config.atten = ADC_ATTEN_DB_12;
    config.bitwidth = ADC_BITWIDTH_12;
    if (adc_cali_create_scheme_curve_fitting(&config, &candidate) != ESP_OK)
        return false;
#elif ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    adc_cali_line_fitting_config_t config{};
    config.unit_id = unit;
    config.atten = ADC_ATTEN_DB_12;
    config.bitwidth = ADC_BITWIDTH_12;
    if (adc_cali_create_scheme_line_fitting(&config, &candidate) != ESP_OK)
        return false;
#else
#error Unsupported ADC calibration scheme
#endif
    handle = candidate;
    return handle != nullptr;
}

bool configureChannel(Channel channel, Unit &unit)
{
#if CONFIG_IDF_TARGET_ESP32
    if (!unit.calibration)
    {
        // No guessed default voltage; preflight to avoid failed SDK allocation.
        adc_cali_line_fitting_efuse_val_t efuse{};
        if (adc_cali_scheme_line_fitting_check_efuse(&efuse) != ESP_OK ||
            (efuse != ADC_CALI_LINE_FITTING_EFUSE_VAL_EFUSE_TP &&
             efuse != ADC_CALI_LINE_FITTING_EFUSE_VAL_EFUSE_VREF))
            return false;
    }
#endif

    if (!unit.oneshot)
    {
        adc_oneshot_unit_init_cfg_t config{};
        config.unit_id = channel.unit;
        config.ulp_mode = ADC_ULP_MODE_DISABLE;
        adc_oneshot_unit_handle_t candidate = nullptr;
        if (adc_oneshot_new_unit(&config, &candidate) != ESP_OK || !candidate)
            return false;
        unit.oneshot = candidate;
    }

    adc_oneshot_chan_cfg_t config{};
    config.atten = ADC_ATTEN_DB_12;
    config.bitwidth = ADC_BITWIDTH_12;
    if (adc_oneshot_config_channel(unit.oneshot, channel.channel, &config) != ESP_OK)
        return false;

    return unit.calibration || createCalibration(channel.unit, unit.calibration);
}
}

bool resolve(uint16_t pin, Channel &out)
{
    if (pin >= SOC_GPIO_PIN_COUNT)
        return false;
    Channel channel{};
    if (adc_oneshot_io_to_channel(pin, &channel.unit, &channel.channel) != ESP_OK ||
        !supported(channel))
        return false;

    out = channel;
    return true;
}

bool readChannel(Channel channel, bool configure, uint32_t &millivolts)
{
    if (!supported(channel))
        return false;

    Unit &unit = units[channel.unit];
    if (configure && !configureChannel(channel, unit))
        return false;
    if (!unit.oneshot || !unit.calibration)
        return false;

    // The SDK convenience wrapper logs failed reads, including ADC2 timeouts.
    int raw = 0;
    if (adc_oneshot_read(unit.oneshot, channel.channel, &raw) != ESP_OK)
        return false;

    int result = 0;
    if (adc_cali_raw_to_voltage(unit.calibration, raw, &result) != ESP_OK || result < 0)
        return false;

    millivolts = static_cast<uint32_t>(result);
    return true;
}
}
