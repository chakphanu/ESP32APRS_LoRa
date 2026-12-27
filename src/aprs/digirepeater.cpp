#include "digirepeater.h"
#include "internet_marker.h"
#include "main.h"

RTC_DATA_ATTR digiTLMType digiLog;
RTC_DATA_ATTR uint8_t digiCount = 0;

namespace {

// The decoded destination SSID is the number of hops left. Insert our
// station after the used path, or consume the next hop if it names us.
int traceDestination(AX25Msg &packet, const char *call, uint8_t ssid)
{
    const size_t length = strnlen(call, sizeof(AX25Call::call));
    if (packet.dst.ssid > 7 || !length || length == sizeof(AX25Call::call))
        return 0;

    const auto ours = [&](const AX25Call &hop) {
        return hop.ssid == ssid && !strcasecmp(hop.call, call);
    };
    unsigned next = 0;
    for (unsigned i = 0; i < packet.rpt_count; ++i)
        if (packet.rpt_flags & (1u << i))
            next = i + 1;
    for (unsigned i = 0; i < next; ++i)
        if (ours(packet.rpt_list[i]))
            return 0;

    const bool addressed = next < packet.rpt_count && ours(packet.rpt_list[next]);
    if (!addressed)
    {
        if (packet.rpt_count == AX25_MAX_RPT)
            return 0;
        for (unsigned i = packet.rpt_count; i > next; --i)
            packet.rpt_list[i] = packet.rpt_list[i - 1];
        memcpy(packet.rpt_list[next].call, call, length);
        packet.rpt_list[next].call[length] = '\0';
        packet.rpt_list[next].ssid = ssid;
        ++packet.rpt_count;
    }
    packet.rpt_flags |= 1u << next;
    --packet.dst.ssid;
    return addressed ? 1 : 2;
}

} // namespace

int digiProcess(AX25Msg &Packet)
{
    int idx, j;
    uint8_t ctmp;
    // if(!DIGI) return;
    // if(rx_data) return;
    // if(digi_timeout<aprs_delay) return;
    // digi_timeout = 65530;
    // aprs_delay = 65535;

    j = 0;
    if (Packet.len < 5 || Packet.rpt_count > AX25_MAX_RPT)
    {
        digiLog.ErPkts++;
        return 0; // NO DST
    }

    if (!strncmp(&Packet.src.call[0], "NOCALL", 6))
    {
        digiLog.DropRx++;
        return 0;
    }
    if (!strncmp(&Packet.src.call[0], "MYCALL", 6))
    {
        digiLog.DropRx++;
        return 0;
    }

    // Apply internet path exclusions before any trace can rewrite the path.
    for (idx = 0; idx < Packet.rpt_count; ++idx)
    {
        const char *hop = Packet.rpt_list[idx].call;
        if (fw::aprs::internetHop(hop))
        {
            digiLog.DropRx++;
            return 0;
        }
    }

    if (Packet.dst.ssid > 0)
    {
        const int result = traceDestination(Packet, config.digi_mycall, config.digi_ssid);
        if (!result)
            digiLog.DropRx++;
        return result;
    }

    for (idx = 0; idx < Packet.rpt_count; idx++)
    {
        if (Packet.rpt_flags & (1 << idx))
        {
            if (idx == (Packet.rpt_count - 1))
                digiCount++;
            continue; // bypass flag *
        }
        if (!strncmp(&Packet.rpt_list[idx].call[0], "WIDE", 4))
        {
            // Check WIDEn-N
            if (Packet.rpt_list[idx].ssid > 0)
            {
                if (Packet.rpt_flags & (1 << idx))
                    continue; // bypass flag *
                ctmp = Packet.rpt_list[idx].ssid & 0x1F;
                if (ctmp > 0)
                    ctmp--;
                if (ctmp > 15)
                    ctmp = 0;
                if (ctmp == 0)
                {
                    strcpy(&Packet.rpt_list[idx].call[0], &config.digi_mycall[0]);
                    Packet.rpt_list[idx].ssid = config.digi_ssid;
                    Packet.rpt_flags |= (1 << idx);
                    j = 2;
                    break;
                }
                else
                {
                    Packet.rpt_list[idx].ssid = ctmp;
                    Packet.rpt_flags &= ~(1 << idx);
                    j = 2;
                    break;
                }
            }
            else
            {
                j = 2;
                strcpy(&Packet.rpt_list[idx].call[0], &config.digi_mycall[0]);
                Packet.rpt_list[idx].ssid = config.digi_ssid;
                Packet.rpt_flags |= (1 << idx);
                break;
            }
        }
        else if (!strncmp(&Packet.rpt_list[idx].call[0], "TRACE", 5))
        {
            if (Packet.rpt_flags & (1 << idx))
                continue; // bypass flag *
            ctmp = Packet.rpt_list[idx].ssid & 0x1F;
            if (ctmp > 0)
                ctmp--;
            if (ctmp > 15)
                ctmp = 0;
            if (ctmp == 0)
            {
                strcpy(&Packet.rpt_list[idx].call[0], &config.digi_mycall[0]);
                Packet.rpt_list[idx].ssid = config.digi_ssid;
                Packet.rpt_flags |= (1 << idx);
                j = 2;
                break;
            }
            else
            {
                // No room for one more: drop it, which also ends a loop of digipeaters.
                if (Packet.rpt_count >= AX25_MAX_RPT)
                {
                    digiLog.DropRx++;
                    return 0;
                }
                for (j = idx; j < Packet.rpt_count; j++)
                {
                    if (Packet.rpt_flags & (1 << j))
                        break;
                }
                if (j == Packet.rpt_count)
                    j--; // The last hop, not the free place behind it.
                // Move current part to next part
                for (; j >= idx; j--)
                {
                    int n = j + 1;
                    strcpy(&Packet.rpt_list[n].call[0], &Packet.rpt_list[j].call[0]);
                    Packet.rpt_list[n].ssid = Packet.rpt_list[j].ssid;
                    if (Packet.rpt_flags & (1 << j))
                        Packet.rpt_flags |= (1 << n);
                    else
                        Packet.rpt_flags &= ~(1 << n);
                }
                // Reduce N part of TRACEn-N
                Packet.rpt_list[idx + 1].ssid = ctmp;

                // Add new part
                Packet.rpt_count += 1;
                strcpy(&Packet.rpt_list[idx].call[0], &config.digi_mycall[0]);
                Packet.rpt_list[idx].ssid = config.digi_ssid;
                Packet.rpt_flags |= (1 << idx);
                j = 2;
                break;
            }
        }
        else if (!strncmp(&Packet.rpt_list[idx].call[0], "RFONLY", 6))
        {
            j = 2;
            // strcpy(&Packet.rpt_list[idx].call[0], &config.aprs_mycall[0]);
            // Packet.rpt_list[idx].ssid = config.aprs_ssid;
            Packet.rpt_flags |= (1 << idx);
            break;
        }
        else if (!strncmp(&Packet.rpt_list[idx].call[0], "RELAY", 5))
        {
            j = 2;
            strcpy(&Packet.rpt_list[idx].call[0], &config.digi_mycall[0]);
            Packet.rpt_list[idx].ssid = config.digi_ssid;
            Packet.rpt_flags |= (1 << idx);
            break;
        }
        else if (!strncmp(&Packet.rpt_list[idx].call[0], "GATE", 4))
        {
            j = 2;
            strcpy(&Packet.rpt_list[idx].call[0], &config.digi_mycall[0]);
            Packet.rpt_list[idx].ssid = config.digi_ssid;
            Packet.rpt_flags |= (1 << idx);
            break;
        }
        else if (!strncmp(&Packet.rpt_list[idx].call[0], "ECHO", 4))
        {
            j = 2;
            strcpy(&Packet.rpt_list[idx].call[0], &config.digi_mycall[0]);
            Packet.rpt_list[idx].ssid = config.digi_ssid;
            Packet.rpt_flags |= (1 << idx);
            break;
        }
        else if (!strcmp(&Packet.rpt_list[idx].call[0], &config.digi_mycall[0])) // Is path same callsign
        {
            ctmp = Packet.rpt_list[idx].ssid & 0x1F;
            if (ctmp == config.digi_ssid) // IS path same SSID
            {
                if (Packet.rpt_flags & (1 << idx))
                {
                    digiLog.DropRx++;
                    break; // bypass flag *
                }
                Packet.rpt_flags |= (1 << idx);
                j = 1;
                break;
            }
            else
            {
                j = 0;
                break;
            }
        }
        else
        {
            j = 0;
            break;
        }
    }
    return j;
}