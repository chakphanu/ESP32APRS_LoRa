#include <cassert>
#include <cstddef>
#include <cstring>
#include "adc_driver.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali_scheme.h"

using fw::board::adc::Channel;
using fw::board::adc::resolve;
using fw::board::adc::readChannel;


struct adc_oneshot_unit_ctx_t
{
    bool created;
    unsigned configured;
};
struct adc_cali_scheme_t
{
    bool created;
};

namespace
{
// GPIO mapping from soc/adc_channel.h of the installed ESP-IDF headers.
#if CONFIG_IDF_TARGET_ESP32
constexpr int unit1Pins[] = {36, 37, 38, 39, 32, 33, 34, 35};
constexpr int unit2Pins[] = {4, 0, 2, 15, 13, 12, 14, 27, 25, 26};
constexpr uint16_t firstPin = 32;
constexpr uint16_t secondPin = 35;
constexpr uint16_t otherUnitPin = 0;
constexpr uint16_t invalidPin = 18;
#elif CONFIG_IDF_TARGET_ESP32S3
constexpr int unit1Pins[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
constexpr int unit2Pins[] = {11, 12, 13, 14, 15, 16, 17, 18, 19, 20};
constexpr uint16_t firstPin = 4;
constexpr uint16_t secondPin = 10;
constexpr uint16_t otherUnitPin = 14;
constexpr uint16_t invalidPin = 0;
#elif CONFIG_IDF_TARGET_ESP32C3
constexpr int unit1Pins[] = {0, 1, 2, 3, 4};
constexpr int unit2Pins[] = {5};
constexpr uint16_t firstPin = 0;
constexpr uint16_t secondPin = 4;
constexpr uint16_t invalidPin = 5;
#elif CONFIG_IDF_TARGET_ESP32C6
constexpr int unit1Pins[] = {0, 1, 2, 3, 4, 5, 6};
constexpr uint16_t firstPin = 0;
constexpr uint16_t secondPin = 6;
constexpr uint16_t invalidPin = 7;
#endif

unsigned resolveCalls = 0;
bool mappingFault = false;
#if CONFIG_IDF_TARGET_ESP32C6
bool unitMappingFault = false;
#endif
adc_oneshot_unit_ctx_t units[SOC_ADC_PERIPH_NUM]{};
adc_cali_scheme_t calibration[SOC_ADC_PERIPH_NUM]{};
unsigned unitCalls = 0;
unsigned configCalls = 0;
unsigned calibrationCalls = 0;
unsigned readCalls = 0;
unsigned convertCalls = 0;
unsigned wrapperCalls = 0;
int nextRaw = 1901;
int nextMillivolts = 1234;
adc_oneshot_unit_handle_t lastRead = nullptr;
esp_err_t unitError = ESP_OK;
esp_err_t configError = ESP_OK;
esp_err_t calibrationError = ESP_OK;
esp_err_t readError = ESP_OK;
esp_err_t convertError = ESP_OK;
#if CONFIG_IDF_TARGET_ESP32
unsigned efuseCalls = 0;
esp_err_t efuseError = ESP_OK;
adc_cali_line_fitting_efuse_val_t efuse = ADC_CALI_LINE_FITTING_EFUSE_VAL_EFUSE_TP;
#endif
}

extern "C" esp_err_t adc_oneshot_io_to_channel(int pin, adc_unit_t *unit, adc_channel_t *channel)
{
    ++resolveCalls;
    assert(pin >= 0 && pin < SOC_GPIO_PIN_COUNT);
#if CONFIG_IDF_TARGET_ESP32C6
    if (unitMappingFault)
    {
        *unit = ADC_UNIT_2;
        *channel = ADC_CHANNEL_0;
        return ESP_OK;
    }
#endif
    if (mappingFault)
    {
        // Simulate an SDK mapping that exceeds this target's channel count.
        *unit = ADC_UNIT_1;
        *channel = ADC_CHANNEL_10;
        return ESP_OK;
    }
    for (size_t i = 0; i < sizeof(unit1Pins) / sizeof(unit1Pins[0]); ++i)
    {
        if (unit1Pins[i] == pin)
        {
            *unit = ADC_UNIT_1;
            *channel = static_cast<adc_channel_t>(i);
            return ESP_OK;
        }
    }
#if SOC_ADC_PERIPH_NUM == 2
    for (size_t i = 0; i < sizeof(unit2Pins) / sizeof(unit2Pins[0]); ++i)
    {
        if (unit2Pins[i] == pin)
        {
            *unit = ADC_UNIT_2;
            *channel = static_cast<adc_channel_t>(i);
            return ESP_OK;
        }
    }
#endif
    return ESP_ERR_NOT_FOUND;
}

extern "C" esp_err_t adc_oneshot_new_unit(const adc_oneshot_unit_init_cfg_t *config,
                                          adc_oneshot_unit_handle_t *out)
{
    ++unitCalls;
    assert(static_cast<unsigned>(config->unit_id) < SOC_ADC_PERIPH_NUM);
    assert(config->clk_src == 0 && config->ulp_mode == ADC_ULP_MODE_DISABLE);
    auto &unit = units[config->unit_id];
    assert(!unit.created);
    if (unitError != ESP_OK)
        return unitError;
    unit.created = true;
    *out = &unit;
    return ESP_OK;
}

extern "C" esp_err_t adc_oneshot_config_channel(adc_oneshot_unit_handle_t handle,
                                                adc_channel_t channel,
                                                const adc_oneshot_chan_cfg_t *config)
{
    ++configCalls;
    assert(handle->created);
    [[maybe_unused]] const auto unit = handle - units;
    assert(static_cast<unsigned>(channel) < SOC_ADC_CHANNEL_NUM(unit));
    assert(config->atten == ADC_ATTEN_DB_12 && config->bitwidth == ADC_BITWIDTH_12);
    if (configError != ESP_OK)
        return configError;
    handle->configured |= 1U << channel;
    return ESP_OK;
}

#if CONFIG_IDF_TARGET_ESP32
extern "C" esp_err_t adc_cali_scheme_line_fitting_check_efuse(adc_cali_line_fitting_efuse_val_t *out)
{
    ++efuseCalls;
    if (efuseError != ESP_OK)
        return efuseError;
    *out = efuse;
    return ESP_OK;
}

extern "C" esp_err_t adc_cali_create_scheme_line_fitting(const adc_cali_line_fitting_config_t *config,
                                                         adc_cali_handle_t *out)
#else
extern "C" esp_err_t adc_cali_create_scheme_curve_fitting(const adc_cali_curve_fitting_config_t *config,
                                                          adc_cali_handle_t *out)
#endif
{
    ++calibrationCalls;
    assert(static_cast<unsigned>(config->unit_id) < SOC_ADC_PERIPH_NUM);
    assert(config->atten == ADC_ATTEN_DB_12 && config->bitwidth == ADC_BITWIDTH_12);
#if CONFIG_IDF_TARGET_ESP32
    assert(config->default_vref == 0);
    assert(efuseCalls > 0);
#else
    // Arduino uses channel zero when creating its per-unit calibration.
    assert(config->chan == ADC_CHANNEL_0);
#endif
    auto &cali = calibration[config->unit_id];
    assert(!cali.created);
    if (calibrationError != ESP_OK)
        return calibrationError;
    cali.created = true;
    *out = &cali;
    return ESP_OK;
}

extern "C" esp_err_t adc_oneshot_read(adc_oneshot_unit_handle_t handle,
                                      adc_channel_t channel, int *out)
{
    ++readCalls;
    assert(handle->created);
    assert(handle->configured & (1U << channel));
    lastRead = nullptr;
    if (readError != ESP_OK)
        return readError;
    lastRead = handle;
    *out = nextRaw;
    return ESP_OK;
}

extern "C" esp_err_t adc_cali_raw_to_voltage(adc_cali_handle_t cali, int raw, int *out)
{
    ++convertCalls;
    assert(cali->created && lastRead);
    assert(cali - calibration == lastRead - units);
    assert(raw == nextRaw);
    lastRead = nullptr;
    if (convertError != ESP_OK)
        return convertError;
    *out = nextMillivolts;
    return ESP_OK;
}

extern "C" esp_err_t adc_oneshot_get_calibrated_result(adc_oneshot_unit_handle_t handle,
                                                       adc_cali_handle_t cali,
                                                       adc_channel_t channel, int *out)
{
    // The SDK wrapper logs when either step fails. Count calls for the regression.
    ++wrapperCalls;
    int raw = 0;
    const esp_err_t err = adc_oneshot_read(handle, channel, &raw);
    if (err != ESP_OK)
        return err;
    return adc_cali_raw_to_voltage(cali, raw, out);
}

namespace
{
void expectMapping(uint16_t pin, adc_unit_t unit, adc_channel_t channel)
{
    Channel out{};
    assert(resolve(pin, out));
    assert(out.unit == unit && out.channel == channel);
}

void mapping()
{
#if CONFIG_IDF_TARGET_ESP32
    expectMapping(32, ADC_UNIT_1, ADC_CHANNEL_4);
    expectMapping(secondPin, ADC_UNIT_1, ADC_CHANNEL_7);
    expectMapping(otherUnitPin, ADC_UNIT_2, ADC_CHANNEL_1);
#elif CONFIG_IDF_TARGET_ESP32S3
    expectMapping(4, ADC_UNIT_1, ADC_CHANNEL_3);
    expectMapping(secondPin, ADC_UNIT_1, ADC_CHANNEL_9);
    expectMapping(otherUnitPin, ADC_UNIT_2, ADC_CHANNEL_3);
#elif CONFIG_IDF_TARGET_ESP32C3
    expectMapping(0, ADC_UNIT_1, ADC_CHANNEL_0);
    expectMapping(secondPin, ADC_UNIT_1, ADC_CHANNEL_4);
#elif CONFIG_IDF_TARGET_ESP32C6
    expectMapping(0, ADC_UNIT_1, ADC_CHANNEL_0);
    expectMapping(secondPin, ADC_UNIT_1, ADC_CHANNEL_6);
#endif
    Channel out{ADC_UNIT_1, ADC_CHANNEL_3};
    assert(!resolve(invalidPin, out));
#if CONFIG_IDF_TARGET_ESP32C3
    assert(!resolve(6, out));
#endif
    assert(out.unit == ADC_UNIT_1 && out.channel == ADC_CHANNEL_3);
    const unsigned oldCalls = resolveCalls;
    assert(!resolve(260, out));
    assert(!resolve(65535, out));
    assert(!resolve(SOC_GPIO_PIN_COUNT, out));
    assert(resolveCalls == oldCalls);
    assert(out.unit == ADC_UNIT_1 && out.channel == ADC_CHANNEL_3);

    mappingFault = true;
    assert(!resolve(firstPin, out));
    assert(out.unit == ADC_UNIT_1 && out.channel == ADC_CHANNEL_3);
#if CONFIG_IDF_TARGET_ESP32C6
    mappingFault = false;
    unitMappingFault = true;
    assert(!resolve(firstPin, out));
    assert(out.unit == ADC_UNIT_1 && out.channel == ADC_CHANNEL_3);
#endif
}
Channel resolved(uint16_t pin)
{
    Channel out{};
    assert(resolve(pin, out));
    return out;
}

void reuse()
{
    const Channel first = resolved(firstPin);
    const Channel second = resolved(secondPin);
    uint32_t mv = 9999;
    assert(!readChannel(second, false, mv));
    assert(mv == 9999 && unitCalls == 0 && calibrationCalls == 0 &&
           configCalls == 0 && readCalls == 0);

    // Start with a nonzero channel to verify the legacy calibration config.
    assert(readChannel(second, true, mv));
    assert(mv == 1234);
    assert(unitCalls == 1 && calibrationCalls == 1 && configCalls == 1 && readCalls == 1);
    nextMillivolts = 0;
    assert(readChannel(second, false, mv));
    assert(mv == 0);
    assert(readChannel(first, true, mv));
    for (int i = 0; i < 1000; ++i)
    {
        nextMillivolts = i;
        assert(readChannel(first, false, mv));
        assert(mv == static_cast<uint32_t>(i));
        assert(readChannel(second, false, mv));
        assert(mv == static_cast<uint32_t>(i));
    }
    assert(unitCalls == 1 && calibrationCalls == 1 && configCalls == 2 && readCalls == 2003);
#if CONFIG_IDF_TARGET_ESP32
    assert(efuseCalls == 1);
#endif

    // A changed pin mux requires reconfiguration even for an existing channel.
    units[first.unit].configured &= ~(1U << first.channel);
    assert(readChannel(first, true, mv));
    assert(unitCalls == 1 && calibrationCalls == 1 && configCalls == 3 && readCalls == 2004);

#if CONFIG_IDF_TARGET_ESP32 || CONFIG_IDF_TARGET_ESP32S3
    const Channel other = resolved(otherUnitPin);
    assert(!readChannel(other, false, mv));
    assert(unitCalls == 1 && calibrationCalls == 1 && configCalls == 3 && readCalls == 2004);
    assert(readChannel(other, true, mv));
    assert(readChannel(second, false, mv));
    assert(unitCalls == 2 && calibrationCalls == 2 && configCalls == 4 && readCalls == 2006);
#endif
}

void retry()
{
    const Channel first = resolved(firstPin);
    const Channel second = resolved(secondPin);
    uint32_t mv = 9999;

    assert(!readChannel({ADC_UNIT_1, ADC_CHANNEL_10}, true, mv));
#if CONFIG_IDF_TARGET_ESP32C3 || CONFIG_IDF_TARGET_ESP32C6
    assert(!readChannel({ADC_UNIT_2, ADC_CHANNEL_0}, true, mv));
#endif
    assert(unitCalls == 0 && calibrationCalls == 0 && configCalls == 0 && readCalls == 0);

    unitError = ESP_ERR_NO_MEM;
    assert(!readChannel(first, true, mv));
    assert(mv == 9999 && unitCalls == 1 && configCalls == 0 && calibrationCalls == 0 && readCalls == 0);
    assert(!readChannel(first, false, mv));
    assert(unitCalls == 1 && configCalls == 0 && calibrationCalls == 0 && readCalls == 0);
    unitError = ESP_OK;

    configError = ESP_ERR_INVALID_STATE;
    assert(!readChannel(first, true, mv));
    assert(mv == 9999 && unitCalls == 2 && configCalls == 1 && calibrationCalls == 0 && readCalls == 0);
    configError = ESP_OK;

    calibrationError = ESP_ERR_NO_MEM;
    assert(!readChannel(first, true, mv));
    assert(mv == 9999 && unitCalls == 2 && configCalls == 2 && calibrationCalls == 1 && readCalls == 0);
    assert(!readChannel(first, false, mv));
    assert(unitCalls == 2 && configCalls == 2 && calibrationCalls == 1 && readCalls == 0);
    calibrationError = ESP_OK;

    assert(readChannel(first, true, mv));
    assert(mv == 1234 && unitCalls == 2 && configCalls == 3 && calibrationCalls == 2 && readCalls == 1);

    // Failure to configure a new channel leaves the first channel usable.
    configError = ESP_ERR_INVALID_STATE;
    assert(!readChannel(second, true, mv));
    assert(mv == 1234 && unitCalls == 2 && configCalls == 4 && calibrationCalls == 2 && readCalls == 1);
    assert(readChannel(first, false, mv));
    configError = ESP_OK;

    // A failed conversion after configuration can be retried as a new binding.
    readError = ESP_ERR_TIMEOUT;
    assert(!readChannel(second, true, mv));
    assert(mv == 1234 && unitCalls == 2 && configCalls == 5 && calibrationCalls == 2 && readCalls == 3);
    readError = ESP_OK;
    nextMillivolts = 42;
    assert(readChannel(second, true, mv));
    assert(mv == 42 && unitCalls == 2 && configCalls == 6 && calibrationCalls == 2 && readCalls == 4);

    // Timeout on an established binding must not look like a successful zero.
    readError = ESP_ERR_TIMEOUT;
    nextMillivolts = 0;
    assert(!readChannel(second, false, mv));
    assert(mv == 42);
    readError = ESP_OK;
    assert(readChannel(second, false, mv));
    assert(mv == 0 && unitCalls == 2 && configCalls == 6 && calibrationCalls == 2 && readCalls == 6);

    // The SDK calibration result is signed even on successful conversion.
    mv = 42;
    nextMillivolts = -1;
    assert(!readChannel(second, false, mv));
    assert(mv == 42);
    nextMillivolts = 5000;
    assert(readChannel(second, false, mv));
    assert(mv == 5000);
    nextMillivolts = 0;
    assert(readChannel(second, false, mv));
    assert(mv == 0 && unitCalls == 2 && configCalls == 6 && calibrationCalls == 2 && readCalls == 9);
}

void directConversion()
{
#if CONFIG_IDF_TARGET_ESP32 || CONFIG_IDF_TARGET_ESP32S3
    // ADC2 can return a timeout while in use by Wi-Fi.
    const Channel channel = resolved(otherUnitPin);
#else
    const Channel channel = resolved(secondPin);
#endif
    uint32_t mv = 9999;
    assert(readChannel(channel, true, mv));
    assert(mv == 1234 && readCalls == 1 && convertCalls == 1);
    assert(wrapperCalls == 0);

    readError = ESP_ERR_TIMEOUT;
    nextRaw = 789;
    assert(!readChannel(channel, false, mv));
    assert(mv == 1234 && readCalls == 2 && convertCalls == 1);
    assert(wrapperCalls == 0);
    readError = ESP_OK;

    convertError = ESP_ERR_INVALID_STATE;
    assert(!readChannel(channel, false, mv));
    assert(mv == 1234 && readCalls == 3 && convertCalls == 2);
    assert(wrapperCalls == 0);
    convertError = ESP_OK;

    nextMillivolts = 0;
    nextRaw = 0;
    assert(readChannel(channel, false, mv));
    assert(mv == 0 && readCalls == 4 && convertCalls == 3);
    nextMillivolts = -1;
    assert(!readChannel(channel, false, mv));
    assert(mv == 0 && readCalls == 5 && convertCalls == 4);
    nextMillivolts = 5000;
    nextRaw = 4095;
    assert(readChannel(channel, false, mv));
    assert(mv == 5000 && readCalls == 6 && convertCalls == 5);
    assert(wrapperCalls == 0);
    assert(unitCalls == 1 && calibrationCalls == 1 && configCalls == 1);
}

#if CONFIG_IDF_TARGET_ESP32
void efusePreflight()
{
    const Channel first = resolved(firstPin);
    uint32_t mv = 9999;
    efuse = ADC_CALI_LINE_FITTING_EFUSE_VAL_DEFAULT_VREF;
    assert(!readChannel(first, true, mv));
    assert(mv == 9999 && efuseCalls == 1 && unitCalls == 0 && configCalls == 0 &&
           calibrationCalls == 0 && readCalls == 0);
    efuseError = ESP_ERR_NOT_SUPPORTED;
    assert(!readChannel(first, true, mv));
    assert(mv == 9999 && efuseCalls == 2 && unitCalls == 0 && configCalls == 0 &&
           calibrationCalls == 0 && readCalls == 0);

    efuseError = ESP_OK;
    efuse = ADC_CALI_LINE_FITTING_EFUSE_VAL_EFUSE_VREF;
    assert(readChannel(first, true, mv));
    assert(mv == 1234 && efuseCalls == 3 && unitCalls == 1 && configCalls == 1 &&
           calibrationCalls == 1 && readCalls == 1);
    assert(readChannel(first, false, mv));
    assert(efuseCalls == 3 && unitCalls == 1 && configCalls == 1 &&
           calibrationCalls == 1 && readCalls == 2);
}
#endif
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    if (std::strcmp(argv[1], "mapping") == 0)
        mapping();
    else if (std::strcmp(argv[1], "reuse") == 0)
        reuse();
    else if (std::strcmp(argv[1], "retry") == 0)
        retry();
    else if (std::strcmp(argv[1], "direct") == 0)
        directConversion();
#if CONFIG_IDF_TARGET_ESP32
    else if (std::strcmp(argv[1], "efuse") == 0)
        efusePreflight();
#endif
    else
        assert(false);
}
