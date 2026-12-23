#include "storage/sd.h"

#include <Arduino.h>
#include "main.h"
#include "config/second_radio.h"
#include "config_persistence.h"
#include "board/profile.h"
#include <SPI.h>
#include <SD.h>

static constexpr fw::board::SdCard card = fw::board::profile.sd;
static_assert(card.cs >= 0, "The profile of this board has no pins for an SD card.");

bool sdCardMounted = false;
static bool lastState = true; // Initial state of the card switch.

// LOW with a card in it. Without a switch there may always be one: it is tried once at the start.
static bool cardSwitch() { return card.detect < 0 ? LOW : digitalRead(card.detect); }

void initSdCard()
{
    // SD Card on shared SPI bus with RF (MOSI/MISO/SCLK from config), CS and card switch from the profile
    if (card.detect >= 0)
        pinMode(card.detect, INPUT_PULLUP);
    pinMode(card.cs, OUTPUT);
    digitalWrite(card.cs, HIGH);
    lastState = cardSwitch();
    if(lastState == LOW)
    {
        log_d("SD Card Switch Detect LOW");
        SPI.begin(config.rf.sclk_gpio, config.rf.miso_gpio, config.rf.mosi_gpio);
        if (!SD.begin(card.cs, SPI, 4000000))
        {
            log_d("SD Card Mount Failed (CS:%d SW:%d)", card.cs, card.detect);
            sdCardMounted = false;
        }
        else
        {
            uint8_t sdType = SD.cardType();
            if (sdType == CARD_NONE)
            {
                log_d("No SD Card attached");
                sdCardMounted = false;
            }
            else
            {
                sdCardMounted = true;
                log_d("SD Card mounted, Type: %d, Size: %llu MB", sdType, SD.cardSize() / (1024 * 1024));
            }
        }
    }
    else
    {
        log_d("SD Card Switch Detect HIGH");
    }
}

// The card is on the bus of the radios.
static bool radioSelected()
{
    if (const RadioConfig *const second = secondRadio(config); second && digitalRead(second->nss_gpio) == LOW)
        return true;
    return digitalRead(config.rf.nss_gpio) == LOW;
}

// The card detect switch is active low.
// Mount and unmount the card on transitions.
static void checkSDCard()
{
    bool current = cardSwitch();
    if (current == lastState)
        return;

    if (current == LOW && lastState == HIGH) // Card inserted.
    {
        log_d("SD Card Switch Detect LOW");
        if (!sdCardMounted)
        {
            log_d("SD Card insert detected, mounting...");
            while (radioSelected())
            {
                log_d("Waiting for SPI NSS pin to be HIGH...");
                delay(100);
            }
            SPI.begin(config.rf.sclk_gpio, config.rf.miso_gpio, config.rf.mosi_gpio);
            if (SD.begin(card.cs, SPI, 4000000) && (SD.cardType() != CARD_NONE))
            {
                sdCardMounted = true;
                log_d("SD Card inserted, mounted. Size: %llu MB", SD.cardSize() / (1024 * 1024));
            }
            else
            {
                SD.end();
                log_d("SD Card insert detected but mount failed");
            }
        }
    }
    else if (current == HIGH && lastState == LOW)  // Card removed.
    {
        log_d("SD Card Switch Detect HIGH");
        if (sdCardMounted)
        {
            log_d("SD Card remove detected, unmounting...");
            while (radioSelected())
            {
                log_d("Waiting for SPI NSS pin to be HIGH...");
                delay(100);
            }
            SD.end();
            sdCardMounted = false;
            log_d("SD Card removed, unmounted");
        }
    }
    lastState = current;
}

// The card may take its time, so the settings are served before and after it.
void serviceSdCard()
{
    fw::settings::service();
    checkSDCard();
    fw::settings::service();
}
