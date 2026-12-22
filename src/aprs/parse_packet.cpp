#include "parse_internal.h"
#include "aprs/telemetry_owner.h"

namespace fw::aprs {

/*
 *	Parse an APRS object
 *
 *	APRS PROTOCOL REFERENCE 1.0.1 Chapter 11, page 58 (68 in PDF)
 *
 */

static int parse_aprs_object(pbuf_t *pb, const char *body, const char *body_end)
{
	int i;
	int namelen = -1;

	pb->packettype |= T_OBJECT;

	/* check that the object name ends with either * or _ */
	if (*(body + 9) != '*' && *(body + 9) != '_')
	{
		return refuse(pb, "object live or killed mark");
	}

	if (body[9] == '_')
		pb->flags |= F_KILLED;

	/* check that the timestamp ends with one of the valid timestamp type IDs */
	char tz_end = body[16];
	if (tz_end != 'z' && tz_end != 'h' && tz_end != '/')
	{
		return refuse(pb, "object timestamp type");
	}

	/* check object's name - scan for non-printable characters and the last
	 * non-space character
	 */
	for (i = 0; i < 9; i++)
	{
		if (body[i] < 0x20 || body[i] > 0x7e)
		{
			return refuse(pb, "object name has unprintable characters");
		}
		if (body[i] != ' ')
			namelen = i;
	}

	if (namelen < 0)
	{
		return refuse(pb, "object name is empty");
	}

	pb->srcname = body;
	pb->srcname_len = namelen + 1;

	/* Forward the location parsing onwards */
	if (isCompressedSymbolTable(body[17]))
		return parse_aprs_compressed(pb, body + 17, body_end);

	if (body[17] >= '0' && body[17] <= '9')
		return parse_aprs_uncompressed(pb, body + 17, body_end);

	return refuse(pb, "object position");
}

/*
 *	Parse an APRS item
 *
 *	APRS PROTOCOL REFERENCE 1.0.1 Chapter 11, page 59 (69 in PDF)
 *
 */

static int parse_aprs_item(pbuf_t *pb, const char *body, const char *body_end)
{
	int i;

	pb->packettype |= T_ITEM;

	/* check item's name - scan for non-printable characters and the
	 * ending character ! or _
	 */
	for (i = 0; i < 9 && body[i] != '!' && body[i] != '_'; i++)
	{
		if (body[i] < 0x20 || body[i] > 0x7e)
		{
			return refuse(pb, "item name has unprintable characters");
		}
	}

	if (body[i] != '!' && body[i] != '_')
	{
		return refuse(pb, "item live or killed mark");
	}

	if (i < 3 || i > 9)
	{
		return refuse(pb, "item name length");
	}

	if (body[i] == '_')
		pb->flags |= F_KILLED;

	pb->srcname = body;
	pb->srcname_len = i;

	// fprintf(stderr, "\titem name: '%.*s'\n", pb->srcname_len, pb->srcname);

	/* Forward the location parsing onwards */
	i++;
	if (isCompressedSymbolTable(body[i]))
		return parse_aprs_compressed(pb, body + i, body_end);

	if (body[i] >= '0' && body[i] <= '9')
		return parse_aprs_uncompressed(pb, body + i, body_end);

	// parse_aprs_comment(pb, body + 29, (unsigned int)(body_end - body - 29));
	return refuse(pb, "item position");
}

// APRS IDs contain 1-5 alphanumeric characters. A reply-ack suffix
// carries a two-character message ID, '}', and optionally two ACK characters.
static int messageIdLength(const char *id, const char *end)
{
	const int length = end - id;
	if (length < 1 || length > 5)
		return 0;
	int idLength = length;
	for (int n = 0; n < length; ++n)
	{
		const char c = id[n];
		if ((c >= '0' && c <= '9') ||
			(c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))
			continue;
		if (c != '}' || n != 2 || (length != 3 && length != 5))
			return 0;
		idLength = 2;
	}
	return idLength;
}

static int parse_aprs_message(pbuf_t *pb)
{
	aprs_message_t *am = &pb->msg;
	memset(am, 0, sizeof(*am));

	if (!(pb->packettype & T_MESSAGE))
		return -1;

	const char *end = pb->data + pb->packet_len;
	if (end - pb->info_start < 11 || pb->info_start[10] != ':')
		return -2;

	am->body = pb->info_start + 11;
	if (end > am->body && end[-1] == '\0')
		--end;
	if (end > am->body && end[-1] == '\n')
		--end;
	if (end > am->body && end[-1] == '\r')
		--end;
	am->body_len = end - am->body;

	// ACK and REJ carry only an ID. A valid acknowledgement cannot
	// contain a message ID delimiter, so check it before scanning the suffix.
	if (am->body_len >= 4 && am->body_len <= 8)
	{
		const char *body = am->body;
		const bool ack = body[0] == 'a' && body[1] == 'c' && body[2] == 'k';
		const bool rej = body[0] == 'r' && body[1] == 'e' && body[2] == 'j';
		if (ack || rej)
		{
			const char *id = body + 3;
			const int length = messageIdLength(id, end);
			if (length)
			{
				am->is_ack = ack;
				am->is_rej = rej;
				am->msgid = id;
				am->msgid_len = length;
				am->body_len = 0;
				return 0;
			}
		}
	}

	// The longest legal ID suffix has five characters after the delimiter.
	const int searchLength = am->body_len < 6 ? am->body_len : 6;
	const char *suffix = end - searchLength;
	for (const char *p = end; p > suffix;)
	{
		if (*--p != '{')
			continue;
		const int length = messageIdLength(p + 1, end);
		if (length)
		{
			am->msgid = p + 1;
			am->msgid_len = length;
			am->body_len = p - am->body;
		}
		break;
	}
	return 0;
}

// The '!' of a position may be any of the first 40 characters, because an X1J
// digipeater starts with a fixed text (APRS101 page 18). The text can contain
// the character too, so take the first one that a position follows. Every
// letter is an overlay in a compressed position. Accept only the two tables
// there, or a word after an exclamation mark would become a position.
static int parseEmbeddedPosition(pbuf_t *pb, const char *info, const char *end)
{
	for (const char *mark = info; mark < end && mark - info < 40; ++mark)
	{
		const char *position = mark + 1;
		const auto length = end - position;
		if (*mark != '!' || length < 13)
			continue;
		int parsed = 0;
		if (*position == '/' || *position == '\\')
			parsed = parse_aprs_compressed(pb, position, end);
		else if (decimalDigit(*position) && length >= 19)
			parsed = parse_aprs_uncompressed(pb, position, end);
		if (parsed)
		{
			pb->packettype |= T_POSITION;
			pb->refusal = NULL;
			return parsed;
		}
	}
	return 0;
}

/*
 *	Try to parse an APRS packet.
 *	Returns 1 if position was parsed successfully,
 *	0 if parsing failed.
 *
 *	Does also front-end part of the output filter's
 *	packet type classification job.
 *
 * TODO: Recognize TELEM packets in !/=@ packets too!
 *
 *	Return 0 for parse failures, 1 for OK.
 */

int parsePacket(pbuf_t *pb)
{
	char packettype, poschar;
	int paclen;
	int rc;
	const char *body;
	const char *body_end;
	const char *info_start = pb->info_start;

	int look_inside_3rd_party = 1; // Look there once..

	memset(static_cast<AprsResult *>(pb), 0, sizeof(AprsResult));
	pb->packettype = T_ALL;

	if (!pb->info_start)
		return 0;

	if (pb->data[0] == 'C' && /* Perhaps CWOP ? */
		pb->data[1] == 'W')
	{
		const char *s = pb->data + 2;
		const char *pe = pb->data + pb->packet_len;
		for (; *s && s < pe; ++s)
		{
			int c = *s;
			if (c < '0' || c > '9')
				break;
		}
		if (*s == '>')
			pb->packettype |= T_CWOP;
	}

	/* the following parsing logic has been translated from Ham::APRS::FAP
	 * Perl module to C
	 */

	// ignore the CRLF in the end of the body
	body_end = pb->data + pb->packet_len;

	do
	{
		// body is right after the packet type character
		body = info_start + 1;

		// length of the info field:
		paclen = body_end - info_start;

		if (paclen < 1)
			return 0; // consumed all, or empty packet

		// Check the first character of the packet and
		// determine the packet type
		packettype = *info_start;
		//  Exit this loop unless it is 3rd-party frame
		if (packettype != '}')
			break;

		const auto inner = fw::aprs::tnc2Payload(body, body_end - body, false);
		if (!inner.info)
			return 0;
		pb->packettype |= T_THIRDPARTY;
		if (!look_inside_3rd_party)
			return 1;

		--look_inside_3rd_party;
		pb->packettype = 0;

		// Payload parsing (including Mic-E) needs the enclosed header.
		// The caller still owns the unchanged outer TNC2 for routing.
		const char *dst = inner.sourceEnd + 1;
		const char *colon = inner.info - 1;
		const char *comma = static_cast<const char *>(memchr(dst, ',', colon - dst));
		pb->dstcall_end = comma ? comma : colon;
		const char *dash = static_cast<const char *>(memchr(dst, '-', pb->dstcall_end - dst));
		pb->dstcall_end_or_ssid = dash ? dash : pb->dstcall_end;
		pb->srccall_end = inner.sourceEnd;
		pb->info_start = info_start = inner.info;
		pb->dstname = dst;
		pb->dstname_len = pb->dstcall_end - dst;
		continue; // and loop..

	} while (1);

	switch (packettype)
	{
		/* the following are obsolete mic-e types: 0x1c 0x1d
		 * case 0x1c:
		 * case 0x1d:
		 */
	case 0x27: /* ' */
	case 0x60: /* ` */
		/* could be mic-e, minimum body length 9 chars */
		if (paclen >= 9)
		{
			pb->packettype |= T_POSITION;
			rc = parse_aprs_mice(pb, (const unsigned char *)body, (const unsigned char *)body_end);
			if (body_end - body > 8)
				parseMiceStatus(pb, body + 8, body_end);
			return rc;
		}
		return 0; // bad

	case '!':
		if (*body == '!')
		{ /* Ultimeter 2000 - "tnc2addr:!!" */
			pb->symbol[0] = '/';
			pb->symbol[1] = '_';
			pb->symbol[2] = 0;
			pb->packettype |= T_WX;
			parse_aprs_wx(pb, body, (unsigned int)(body_end - body), WeatherForm::NoPosition);
			return 1; // Known Ultimeter format
		}
		[[fallthrough]];
	case '=':
	case '/':
	case '@':
		/* check that we won't run over right away */
		if (body_end - body < 10)
			return 0; // bad
		/* Normal or compressed location packet, with or without
		 * timestamp, with or without messaging capability
		 *
		 * ! and / have messaging, / and @ have a prepended timestamp
		 */
		pb->packettype |= T_POSITION;
		if (packettype == '/' || packettype == '@')
		{
			/* With a prepended timestamp, jump over it. */
			body += 7;
		}
		poschar = *body;
		if (isCompressedSymbolTable(poschar))
		{ /* [\/\\A-Za-j] */
			/* compressed position packet */
			rc = 0;
			if (body_end - body >= 13)
			{
				rc = parse_aprs_compressed(pb, body, body_end);
			}
			return rc;
		}
		else if (poschar >= 0x30 && poschar <= 0x39)
		{ /* [0-9] */
			/* normal uncompressed position */
			rc = 0;
			if (body_end - body >= 19)
			{
				rc = parse_aprs_uncompressed(pb, body, body_end);
			}
			return rc;
		}
		return 0;

	case '$':
		pb->symbol[0] = '\\';
		pb->symbol[1] = 's';
		pb->symbol[2] = 0;
		if (body_end - body > 10)
		{
			// Is it OK to declare it as position packet ?
			rc = parse_aprs_nmea(pb, body, body_end);
			if (!memcmp(body, "GP", 2))
			{
				// What follows the checksum of the sentence.
				const char *checksum = (const char *)memchr(body, '*', body_end - body);
				if (checksum && body_end - checksum > 3)
					parse_aprs_comment(pb, checksum + 3, body_end - checksum - 3, CommentMode::NoExtension);
				return rc;
			}
			parse_aprs_comment(pb, body + 10, (unsigned int)(body_end - body - 10),
							   (pb->packettype & T_POSITION) ? CommentMode::NoExtension : CommentMode::Text);
			return rc;
		}
		return 0;

	case ':':
	{
		const char *message_end = body_end;
		if (message_end > body && message_end[-1] == '\0')
			--message_end;
		if (message_end - body < 10 || body[9] != ':')
			return 0;
		pb->symbol[0] = '/';
		pb->symbol[1] = ']';
		pb->symbol[2] = 0;
		pb->packettype |= T_MESSAGE;
		// quick and loose way to identify NWS and SKYWARN messages
		// they do apparently originate from "WXSRV", but that is not
		// guaranteed thing...
		if (memcmp(body, "NWS-", 4) == 0) // as seen on specification
			pb->packettype |= T_NWS;
		if (memcmp(body, "NWS_", 4) == 0) // as seen on data
			pb->packettype |= T_NWS;
		if (memcmp(body, "SKY", 3) == 0) // as seen on specification
			pb->packettype |= T_NWS;

		// Is it perhaps TELEMETRY related "message" ?
		if (message_end - body >= 15 && body[9] == ':' &&
			(memcmp(body + 9, ":PARM.", 6) == 0 ||
			 memcmp(body + 9, ":UNIT.", 6) == 0 ||
			 memcmp(body + 9, ":EQNS.", 6) == 0 ||
			 memcmp(body + 9, ":BITS.", 6) == 0))
		{
			pb->packettype &= ~T_MESSAGE;
			pb->packettype |= T_TELEMETRY;
			// Fall through to recipient location lookup
			pb->symbol[0] = '/';
			pb->symbol[1] = 't';
			pb->symbol[2] = 0;
			parse_aprs_telem(pb, body + 10, message_end);
		}

		// Or perhaps a DIRECTED QUERY ?
		if (message_end - body > 10 && body[10] == '?')
		{
			pb->packettype &= ~T_MESSAGE;
			pb->packettype |= T_QUERY;
			// Fall through to recipient location lookup
		}

		// Now find out if the message RECIPIENT address is known
		// to have some location data ?  Because then we can treat
		// them the same way in filters as we do those with real
		// positions..
		{
			const char *p;
			int i;
			pb->dstname = body;
			p = body;
			for (i = 0; i < CALLSIGNLEN_MAX; ++i)
			{
				// the recipient address is space padded
				// to 9 chars, while our historydb is not.
				if (*p == 0 || *p == ' ' || *p == ':')
					break;
				p++;
			}
			pb->dstname_len = p - body;
		}
		parse_aprs_message(pb);
		// Messages, definitions and directed queries are literal text,
		// including the recipient. Their pointers refer to the same bytes.
		setComment(pb, body, message_end - body);
		return 1;
	}

	case ';':
		if (body_end - body > 29)
		{
			rc = parse_aprs_object(pb, body, body_end);
			return rc;
		}
		return 0; // too short

	case '>':
		pb->symbol[0] = '/';
		pb->symbol[1] = 'B';
		pb->symbol[2] = 0;
		pb->packettype |= T_STATUS;
		parse_aprs_comment(pb, body, (unsigned int)(body_end - body), CommentMode::Text);
		return 1; // ok

	case '<':
		pb->packettype |= T_STATCAPA;
		return 1; // ok

	case '?':
		pb->symbol[0] = '\\';
		pb->symbol[1] = '?';
		pb->symbol[2] = 0;
		pb->packettype |= T_QUERY;
		setComment(pb, body, commentTextLength(body, body_end - body));
		return 1; // ok at igate/digi

	case ')':
		// Three name characters, a delimiter and 13 compressed position bytes.
		if (body_end - body >= 17)
		{
			rc = parse_aprs_item(pb, body, body_end);
			return rc;
		}
		return 0; // too short

	case 'T':
		if (body == body_end || *body != '#')
			break;
		pb->symbol[0] = '/';
		pb->symbol[1] = '?';
		pb->symbol[2] = 0;
		if (body_end - body > 18)
		{
			pb->packettype |= T_TELEMETRY;
			rc = parse_aprs_telem(pb, body, body_end);
			if (!(pb->flags & F_TLM))
				parse_aprs_comment(pb, body, (unsigned int)(body_end - body), CommentMode::Text);
			return rc;
		}
		return 0; // too short

	case '#': /* Peet Bros U-II Weather Station */
	case '*': /* Peet Bros U-I  Weather Station */
	case '_': /* Weather report without position */
		/* symbol table and code */
		pb->symbol[0] = '/';
		pb->symbol[1] = '_';
		pb->symbol[2] = 0;
		// pb->packettype |= T_WX;
		parse_aprs_wx(pb, body, (unsigned int)(body_end - body), WeatherForm::NoPosition);
		return 1; // good

	case '{':
		pb->packettype |= T_USERDEF;
		return 1; // okay at digi?

	default:
		break;
	}

	if (const int parsed = parseEmbeddedPosition(pb, info_start, body_end))
		return parsed;
	if (packettype == 'T' && body_end - body > 18)
	{
		// Text without a data type may be read as a status (page 89). Other
		// first letters have never been shown.
		pb->symbol[0] = '/';
		pb->symbol[1] = 'B';
		pb->packettype |= T_STATUS;
		parse_aprs_comment(pb, info_start, body_end - info_start, CommentMode::Text);
		return 1;
	}
	return 0;
}

} // namespace fw::aprs
