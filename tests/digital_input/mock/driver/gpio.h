#pragma once
#include <stdint.h>
#include <Arduino.h>

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
constexpr esp_err_t ESP_FAIL = -1;
constexpr esp_err_t ESP_ERR_INVALID_STATE = 0x103;

using gpio_num_t = int;
enum gpio_int_type_t { GPIO_INTR_DISABLE, GPIO_INTR_POSEDGE };

#define GPIO_IS_VALID_GPIO(pin) (((1ULL << (pin)) & SOC_GPIO_VALID_GPIO_MASK) != 0)
esp_err_t gpio_install_isr_service(int flags);
esp_err_t gpio_intr_disable(gpio_num_t pin);
esp_err_t gpio_set_intr_type(gpio_num_t pin, gpio_int_type_t type);
esp_err_t gpio_isr_handler_add(gpio_num_t pin, void (*handler)(void *), void *arg);
esp_err_t gpio_isr_handler_remove(gpio_num_t pin);
int gpio_get_level(gpio_num_t pin);
