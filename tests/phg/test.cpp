// Every byte in every place of a PHG and an RNG extension.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include "aprs/phg.h"
#include "parse_aprs.h"

using fw::aprs::decodePhg;

static std::unique_ptr<pbuf_t> parse(const std::string &comment)
{
    const std::string raw = "N0CALL>APRS:!4903.50N/07201.75W#" + comment;
    auto frame = std::make_unique<pbuf_t>();
    frame->buf_len = sizeof(frame->data);
    frame->packet_len = raw.size();
    memcpy(frame->data, raw.data(), raw.size());
    frame->data[raw.size()] = '\0';
    frame->srccall_end = frame->data + 6;
    frame->dstcall_end = frame->dstcall_end_or_ssid = frame->data + 11;
    frame->dstname = frame->data + 7;
    frame->dstname_len = 4;
    frame->info_start = frame->data + 12;
    assert(ParseAPRS::parse_aprs(frame.get()) == 1);
    assert(frame->flags & F_HASPOS);
    return frame;
}

int main()
{
    // The example of APRS101 chapter 7, and its table of codes.
    const auto example = decodePhg("5132");
    assert(example.powerWatts == 25 && example.heightFeet == 20 && example.heightMeters() == 6);
    assert(example.gainDb == 3 && example.directivityDegrees == 90);
    const int power[] = {0, 1, 4, 9, 16, 25, 36, 49, 64, 81};
    const int height[] = {10, 20, 40, 80, 160, 320, 640, 1280, 2560, 5120, 10240, 20480};
    const int direction[] = {0, 45, 90, 135, 180, 225, 270, 315, 360};

    for (int place = 0; place < 4; ++place)
        for (int byte = 0; byte < 256; ++byte)
        {
            char digits[] = "5132";
            digits[place] = char(byte);
            const auto phg = decodePhg(digits);
            const int code = byte - '0';
            const bool digit = code >= 0 && code <= 9;
            // The other three values never depend on the changed one.
            assert(phg.powerWatts == (place != 0 ? 25 : digit ? power[code] : -1));
            assert(phg.gainDb == (place != 2 ? 3 : digit ? code : -1));
            assert(phg.directivityDegrees == (place != 3 ? 90 : code >= 0 && code <= 8 ? direction[code] : -1));
            if (place != 1)
                assert(phg.heightFeet == 20);
            else if (code < 0 || code > 27)
                assert(phg.heightFeet == -1 && phg.heightMeters() == -1);
            else
            {
                assert(phg.heightFeet > 0 && phg.heightMeters() > 0);
                int64_t feet = 10;
                for (int i = 0; i < code; ++i)
                    feet *= 2;
                assert(phg.heightFeet == feet && (code >= 12 || feet == height[code]));
            }

            // Whatever arrives, the packet stays and its position is known.
            const auto frame = parse(std::string("PHG") + digits);
            if (frame->flags & F_PHG)
            {
                assert(!memcmp(frame->phg, digits, 4));
                decodePhg(frame->phg);
            }
            char range[] = "0050";
            range[place] = char(byte);
            const auto distance = parse(std::string("RNG") + range);
            assert(bool(distance->flags & F_RNG) == digit);
            const int miles = digit ? atoi(range) : 0;
            assert(distance->radio_range == static_cast<unsigned short>(miles * 1.609344));
        }
    puts("PHG and RNG decoding passed");
}
