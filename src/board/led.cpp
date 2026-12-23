#include <Arduino.h>
#include "board/led.h"
#include "board/boot_pin.h"
#include "board/profile.h"

#if FW_HAS_PIXELS
#include <Adafruit_NeoPixel.h>
namespace {
Adafruit_NeoPixel strip = Adafruit_NeoPixel(fw::board::profile.pixels.count, fw::board::profile.pixels.pin,
                                            NEO_GRB + NEO_KHZ800);
}

void IRAM_ATTR LED_Status(uint8_t r, uint8_t g, uint8_t b)
{
    strip.setPixelColor(0, strip.Color(r, g, b));
    strip.show();
}

void startStatusLight()
{
    if constexpr (fw::board::profile.pixels.announces)
    {
        strip.begin();
        LED_Status(200, 200, 200);
    }
}

void statusLightStarted()
{
    if constexpr (fw::board::profile.pixels.announces)
        LED_Status(0, 0, 0);
}
#else
void LED_Status(uint8_t r, uint8_t g, uint8_t b)
{
    constexpr fw::board::Leds leds = fw::board::profile.leds;
    if (leds.tx >= 0)
        digitalWrite(leds.tx, r > 0 ? HIGH : LOW);
    if (leds.rx >= 0)
        digitalWrite(leds.rx, g > 0 ? HIGH : LOW);
}

void startStatusLight() {}
void statusLightStarted() {}
#endif

uint8_t led_pin = BOOT_PIN;

#if FW_IS_BUOY
// Declare an array named letters that holds addresses of string literals
// (i.e. an array of pointers to strings composed of dots and dashes)
// Done to preserve memory because strings are not equal in size. A 2D array
// would be a waste of space.
const char *letters[] = {
    // The letters A-Z in Morse code
    ".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..",
    ".---", "-.-", ".-..", "--", "-.", "---", ".--.", "--.-", ".-.",
    "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--.."};

const char *numbers[] = {
    // The numbers 0-9 in Morse code
    "-----", ".----", "..---", "...--", "....-", ".....", "-....",
    "--...", "---..", "----."};

unsigned int dot_duration = 100;
bool done = false;

/**
 *  Flashes the dot or dash in the Morse code
 *  @param dot_or_dash character that is a dot or a dash
 */
void flash_dot_or_dash(char dot_or_dash)
{

    // Make the LED shine
    digitalWrite(led_pin, LOW);

    if (dot_or_dash == '.')
    { // If it is a dot
        // delay(dot_duration);
        vTaskDelay(dot_duration / portTICK_PERIOD_MS);
    }
    else
    { // Has to be a dash...equal to three dots
        // delay(dot_duration * 3);
        vTaskDelay(dot_duration * 3 / portTICK_PERIOD_MS);
    }

    // Turn the LED off
    digitalWrite(led_pin, HIGH);

    // Give space between parts of the same letter...equal to one dot
    // delay(dot_duration);
    vTaskDelay(dot_duration / portTICK_PERIOD_MS);
}

/**
 *  Flashes the Morse code for the input letter or number
 *  @param morse_code pointer to the morse code
 */
void flash_morse_code(const char *morse_code)
{

    unsigned int i = 0;

    // Read the dots and dashes and flash accordingly
    while (morse_code[i] != '\0')
    {
        flash_dot_or_dash(morse_code[i]);
        i++;
        if (i > 7)
            break;
    }

    // Space between two letters is equal to three dots
    // delay(dot_duration * 3);
    vTaskDelay(dot_duration * 3 / portTICK_PERIOD_MS);
}

void flash_morse_text(char *text, size_t len)
{
    char ch;
    for (int i = 0; i < len; i++)
    {
        ch = text[i];
        // Check for uppercase letters
        if (ch >= 'A' && ch <= 'Z')
        {
            // Serial.println(ch);
            flash_morse_code(letters[ch - 'A']);
        }
        // Check for lowercase letters
        else if (ch >= 'a' && ch <= 'z')
        {
            // Serial.println(ch);
            flash_morse_code(letters[ch - 'a']);
        }
        // Check for numbers
        else if (ch >= '0' && ch <= '9')
        {
            // Serial.println(ch);
            flash_morse_code(numbers[ch - '0']);
        }
        // Check for space between words
        else if (ch == ' ')
        {
            // Put space between two words in a message...equal to seven dots
            // delay(dot_duration * 7);
            vTaskDelay(dot_duration * 7 / portTICK_PERIOD_MS);
        }
        // esp_task_wdt_reset();
    }
}
#endif
