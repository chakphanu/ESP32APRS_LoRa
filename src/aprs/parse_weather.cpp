#include "parse_internal.h"

namespace fw::aprs {

/// Hundredths of an inch to millimeters.
static constexpr double HINCH_TO_MM = 0.254;

static constexpr double fahrenheitToCelsius(double value)
{
	return (value - 32.0) / 1.8;
}

static unsigned int decodeWaveField(fap_wave_report_t *report, const char *text,
									 unsigned int len, bool fieldRun);

bool waveFieldStart(const char *text, unsigned int len)
{
	return len >= 2 && *text && strchr("TWZCB", *text) && decimalDigit(text[1]);
}

bool waveFieldAfterBase91(const char *text, unsigned int len)
{
	const unsigned int block = base91BlockLength(text, len);
	if (!block)
		return false;
	unsigned int start = block;
	while (start < len && text[start] == ' ')
		++start;
	return start < len && decodeWaveField(nullptr, text + start, len - start, start == block);
}

// Return the length of a recognized wave field. A null report only validates the field.
static unsigned int decodeWaveField(fap_wave_report_t *report, const char *text,
									 unsigned int len, bool fieldRun)
{
	unsigned int flag, maxDigits, attachedDigits;
	double fap_wave_report_t::*value;
	switch (*text)
	{
	case 'T':
		flag = O_TEMP;
		maxDigits = attachedDigits = 4;
		value = &fap_wave_report_t::Temp;
		break;
	case 'W':
		flag = O_HS;
		maxDigits = 4;
		attachedDigits = 3;
		value = &fap_wave_report_t::Hs;
		break;
	case 'Z':
		flag = O_TZ;
		maxDigits = 3;
		attachedDigits = 2;
		value = &fap_wave_report_t::Tz;
		break;
	case 'C':
		flag = O_TC;
		maxDigits = 3;
		attachedDigits = 2;
		value = &fap_wave_report_t::Tc;
		break;
	case 'B':
		flag = O_BAT;
		maxDigits = attachedDigits = 3;
		value = &fap_wave_report_t::Bat;
		break;
	default:
		return 0;
	}
	if (report && (report->flags & flag))
		return 0;

	// Keep the decimal widths supported by the original field buffers.
	unsigned int length = 1;
	while (length < len && decimalDigit(text[length]))
	{
		if (length > maxDigits)
			return 0;
		++length;
	}
	if (length == 1)
		return 0;

	// Short fields must end at a word boundary or another numeric field.
	// A full-width field in the wave sequence can have an attached comment.
	if (length < len && isalnum(static_cast<unsigned char>(text[length])))
	{
		const bool nextField = waveFieldStart(text + length, len - length);
		if (!nextField && !(fieldRun && length - 1 >= attachedDigits))
			return 0;
	}
	if (report)
	{
		const int decoded = decimalField(text + 1, length - 1);
		report->*value = (flag & (O_TEMP | O_BAT)) ? decoded / 100.0 : decoded;
		report->flags |= flag;
	}
	return length;
}

int parse_aprs_wave(pbuf_t *pb, char const *input, unsigned int const input_len)
{
	if (!pb || !input || !input_len)
		return 0;
	pb->wave_report = {};
	char *rest = const_cast<char *>(input);
	const unsigned int rest_len = commentTextLength(input, input_len);
	unsigned int read = 0, written = 0;
	bool fieldRun = true;
	while (read < rest_len)
	{
		// Decode the first telemetry block in the original span. Removing a
		// wave field can join unrelated pipes into a synthetic block.
		const unsigned int block = rest[read] == '|' ? base91BlockLength(rest + read, rest_len - read) : 0;
		if (block)
		{
			if (!(pb->flags & F_B91TLM))
				decodeCommentTelemetry(pb, rest + read, block);
			else
			{
				if (written != read)
					memmove(rest + written, rest + read, block);
				written += block;
			}
			read += block;
			fieldRun = true;
			continue;
		}
		if (fieldRun || !isalnum(static_cast<unsigned char>(rest[written - 1])))
		{
			const unsigned int field = decodeWaveField(&pb->wave_report, rest + read, rest_len - read, fieldRun);
			if (field)
			{
				read += field;
				fieldRun = true;
				continue;
			}
		}
		rest[written++] = rest[read++];
		fieldRun = false;
	}
	if (written < rest_len)
		rest[written] = '\0';
	if (rest_len >= 3 || pb->wave_report.flags)
		pb->packettype |= T_WAVE;
	setComment(pb, rest, written);
	return 1;
}

// Missing measurements have a valid field width but no numeric value.
static constexpr int missingWeatherValue = -100000;

static bool readWeatherValue(const char *text, unsigned int len, unsigned int width,
                             bool allowNegative, int &value)
{
	if (len < width)
		return false;
	if (width == 3 && unknownThreeDigitField(text))
	{
		value = missingWeatherValue;
		return true;
	}
	if (text[0] == '.' || text[0] == ' ')
	{
		for (unsigned int i = 1; i < width; ++i)
			if (text[i] != text[0])
				return false;
		value = missingWeatherValue;
		return true;
	}
	const bool negative = allowNegative && text[0] == '-';
	const int number = decimalField(text + negative, width - negative);
	if (number < 0)
		return false;
	value = negative ? -number : number;
	return true;
}

// A weather report begins with the wind: the data extension of a position, or
// the c field that some stations send in its place.
bool weatherStart(const char *text, unsigned int len)
{
	int value;
	if (len >= 7 && text[3] == '/')
		return readWeatherValue(text, 3, 3, false, value) && readWeatherValue(text + 4, 3, 3, false, value);
	return len >= 4 && text[0] == 'c' && readWeatherValue(text + 1, 3, 3, false, value);
}

// Most wire fields have their own report flag. Reserve the remaining bits
// for alternate encodings and retained fields so every tag is tracked separately.
enum : uint64_t
{
	SeenPreciseTemp = 1ull << 22,
	SeenPreciseHumidity = 1ull << 23,
	SeenHighLuminosity = 1ull << 24,
	SeenHighCO2 = 1ull << 25,
	SeenLegacyPM25 = 1ull << 26,
	SeenLegacyPM100 = 1ull << 27,
	SeenSound = 1ull << 28,
	SeenBatteryVoltage = 1ull << 29,
	SeenBatteryCurrent = 1ull << 30,
	SeenSolarVoltage = 1ull << 31,
	SeenSnowInches = 1ull << 32,
};

struct WeatherFieldFormat
{
	uint64_t seenBit;
	unsigned int width;
};

// The width excludes the field tag. W and o have both local and legacy forms.
static WeatherFieldFormat weatherFieldFormat(const char *text, unsigned int len, uint64_t seen)
{
	switch (text[0])
	{
	case 'c': return {W_WD, 3};
	// The first s is the wind speed unless an extension has it. The next is snow.
	case 's': return {seen & W_WS ? SeenSnowInches : uint64_t(W_WS), 3};
	case 'g': return {W_WG, 3};
	case 't': return {W_TEMP, 3};
	case 'T': return {SeenPreciseTemp,
		len >= 6 && text[1] == '-' && decimalDigit(text[5]) ? 5u : 4u};
	case 'r': return {W_R1H, 3};
	case 'p': return {W_R24H, 3};
	case 'P': return {W_RMN, 3};
	case 'h': return {W_HUM, 2};
	case 'H': return {SeenPreciseHumidity, 3};
	case 'b': return {W_BAR, 5};
	case 'L': return {W_PAR, 3};
	case 'l': return {SeenHighLuminosity, 3};
	case 'S': return {W_SNOW, 3};
	case 'm': return {W_SOIL_TEMP, 3};
	case 'M': return {W_SOIL_HUM, 3};
	case 'w': return {W_WATER_TEMP, 3};
	case 'W': case 'o':
	{
		const bool fourDigits = len >= 5 && (decimalDigit(text[4]) ||
			((text[1] == '.' || text[1] == ' ') && text[4] == text[1]));
		const uint64_t bit = text[0] == 'W' ? W_WATER_TDS :
			(fourDigits ? uint64_t(W_TVOC) : uint64_t(SeenLegacyPM25));
		return {bit, fourDigits ? 4u : 3u};
	}
	case 'v': return {W_WATER_LVL, 3};
	case 'd': return {W_PM25, 3};
	case 'D': return {W_PM100, 3};
	case 'O': return {SeenLegacyPM100, 3};
	case 'x': return {W_CO2, 4};
	case 'X': return {SeenHighCO2, 4};
	case 'F': return {W_CH2O, 4};
	case 'u': return {W_UV, 2};
	case 'n': return {SeenSound, 3};
	case 'B': return {SeenBatteryVoltage, 4};
	case 'I': return {SeenBatteryCurrent, len >= 2 && text[1] == '-' ? 5u : 4u};
	case 'V': return {SeenSolarVoltage, 4};
	default: return {};
	}
}

int parse_aprs_wx(pbuf_t *pb, char const *input, unsigned int const input_len, WeatherForm form)
{
	if (!pb)
		return 0;
	pb->wx_report = {};
	setComment(pb, NULL, 0);
	if (!input || !input_len)
		return 0;

	pb->packettype |= T_WX;
	auto &wx = pb->wx_report;
	char *rest = const_cast<char *>(input);
	const unsigned int rest_len = strnlen(input, input_len);
	unsigned int read = 0, written = 0;
	// A compressed position carries the wind in csT.
	const bool compressedPosition = form == WeatherForm::CompressedPosition;
	uint64_t seenFields = compressedPosition ? W_WD | W_WS : 0;
	bool preciseTemperature = false, preciseHumidity = false;
	bool highLuminosity = false, highCO2 = false, preciseSnow = false;

	// Located weather starts with a fixed-width direction/speed pair.
	int direction, speed;
	if (!compressedPosition && rest_len >= 7 && input[3] == '/' &&
		readWeatherValue(input, 3, 3, false, direction) &&
		readWeatherValue(input + 4, 3, 3, false, speed))
	{
		if (direction != missingWeatherValue)
		{
			wx.wind_dir = direction;
			wx.flags |= W_WD;
		}
		if (speed != missingWeatherValue)
		{
			wx.wind_speed = speed * MPH_TO_KMH;
			wx.flags |= W_WS;
		}
		seenFields = W_WD | W_WS;
		read = 7;
	}
	else if (rest_len >= 8 && decimalField(input, 8) >= 0 &&
			pb->info_start && *pb->info_start == '_')
	{
		// Keep the positionless MDHM timestamp in the comment as before.
		read = written = 8;
	}

	while (read < rest_len)
	{
		const char *field = rest + read;
		const char tag = *field;
		// The raw rain counter of a station has no unit and no given width. Its
		// digits stay in the comment.
		if (tag == '#')
		{
			unsigned int length = 1;
			while (read + length < rest_len && decimalDigit(field[length]))
				++length;
			if (length == 1)
				break;
			memmove(rest + written, field, length);
			written += length;
			read += length;
			continue;
		}
		const WeatherFieldFormat format = weatherFieldFormat(field, rest_len - read, seenFields);
		const unsigned int width = format.width;
		const bool signedValue = tag == 't' || tag == 'T' || tag == 'm' || tag == 'w' || tag == 'I';
		int value;
		if (!width || (seenFields & format.seenBit) ||
			!readWeatherValue(field + 1, rest_len - read - 1, width, signedValue, value))
			break;
		// An otherwise valid repeated field starts the comment. Missing values
		// occupy the same wire field without setting a measurement flag.
		seenFields |= format.seenBit;

		// These local extensions have no WX report member. Keep their bytes
		// but allow the high-precision measurements following them to decode.
		if (tag == 'n' || tag == 'B' || tag == 'I' || tag == 'V')
		{
			if (written != read)
				memmove(rest + written, field, width + 1);
			written += width + 1;
		}
		else if (value != missingWeatherValue)
		{
			switch (tag)
			{
			case 'c':
				wx.wind_dir = value;
				wx.flags |= W_WD;
				break;
			case 's':
				if (format.seenBit == W_WS)
				{
					wx.wind_speed = value * MPH_TO_KMH;
					wx.flags |= W_WS;
				}
				else if (!preciseSnow)
				{
					wx.snow = value * 25.4 + 0.5;
					wx.flags |= W_SNOW;
				}
				break;
			case 'g':
				wx.wind_gust = value * MPH_TO_KMH;
				wx.flags |= W_WG;
				break;
			case 't':
				if (!preciseTemperature)
				{
					wx.temp = fahrenheitToCelsius(value);
					wx.flags |= W_TEMP;
				}
				break;
			case 'T':
				wx.temp = fahrenheitToCelsius(value / 50.0);
				wx.flags |= W_TEMP;
				preciseTemperature = true;
				break;
			case 'r':
				wx.rain_1h = value * HINCH_TO_MM;
				wx.flags |= W_R1H;
				break;
			case 'p':
				wx.rain_24h = value * HINCH_TO_MM;
				wx.flags |= W_R24H;
				break;
			case 'P':
				wx.rain_midnight = value * HINCH_TO_MM;
				wx.flags |= W_RMN;
				break;
			case 'h':
				if (!preciseHumidity)
				{
					wx.humidity = value ? value : 100;
					wx.flags |= W_HUM;
				}
				break;
			case 'H':
				wx.humidity = value / 10.0;
				wx.humidity_tenths = true;
				wx.flags |= W_HUM;
				preciseHumidity = true;
				break;
			case 'b':
				wx.pressure = value / 10.0;
				wx.flags |= W_BAR;
				break;
			case 'L': case 'l':
				if (!highLuminosity || tag == 'l')
				{
					highLuminosity = tag == 'l';
					wx.luminosity = value + (highLuminosity ? 1000 : 0);
					wx.flags |= W_PAR;
				}
				break;
			case 'S': // A local field in millimeters.
				preciseSnow = true;
				wx.snow = value;
				wx.flags |= W_SNOW;
				break;
			case 'm':
				wx.soil_temp = fahrenheitToCelsius(value);
				wx.flags |= W_SOIL_TEMP;
				break;
			case 'M':
				wx.soil_moisture = value / 10.0F;
				wx.flags |= W_SOIL_HUM;
				break;
			case 'w':
				wx.water_temp = fahrenheitToCelsius(value);
				wx.flags |= W_WATER_TEMP;
				break;
			case 'W':
				wx.water_tds = value;
				wx.flags |= W_WATER_TDS;
				break;
			case 'v':
				wx.water_level = value;
				wx.flags |= W_WATER_LVL;
				break;
			case 'o':
				if (width == 4)
				{
					wx.tvoc = value;
					wx.flags |= W_TVOC;
					break;
				}
				// Legacy three-digit o is PM2.5.
				[[fallthrough]];
			case 'd':
				wx.pm25 = value;
				wx.flags |= W_PM25;
				break;
			case 'D': case 'O':
				wx.pm100 = value;
				wx.flags |= W_PM100;
				break;
			case 'x': case 'X':
				if (!highCO2 || tag == 'X')
				{
					highCO2 = tag == 'X';
					wx.co2 = value * (highCO2 ? 10 : 1);
					wx.flags |= W_CO2;
				}
				break;
			case 'F':
				wx.ch2o = value;
				wx.flags |= W_CH2O;
				break;
			case 'u':
				wx.uv = value;
				wx.flags |= W_UV;
				break;
			}
		}
		read += width + 1;
	}

	// Decode the original comment suffix before joining it to any preserved
	// fields. After a position it can hold an altitude as any other comment.
	const unsigned int suffix_len = form != WeatherForm::NoPosition
		? parse_aprs_comment(pb, rest + read, rest_len - read, CommentMode::NoExtension)
		: parse_aprs_comment_telemetry(pb, rest + read, rest_len - read);
	if (written != read && suffix_len)
		memmove(rest + written, rest + read, suffix_len);
	written += suffix_len;
	if (written < input_len)
		rest[written] = '\0';
	setComment(pb, rest, written);
	return 1;
}

} // namespace fw::aprs
