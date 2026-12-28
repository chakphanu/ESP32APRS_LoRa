// What the tunnel lets in: a packet whose SOURCE is in AllowedIPs of the peer that sent it.
// And the link under the tunnel: that of the station, else that of the modem, until it is taken away.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "lwip/ip.h"
#include "lwip/timeouts.h"
#include "lwip/udp.h"
#include "esp_netif.h"
#include "wireguard.h"
#include "wireguard-platform.h"
#include "wireguardif.h"

// Not in the header: the callback that the library gives to its UDP socket.
void wireguardif_network_rx(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port);

static unsigned delivered, sent, timers;

static uint32_t now = 1000;
uint32_t wireguard_sys_now(void) { return now; }
void wireguard_random_bytes(void *out, size_t n) { memset(out, 7, n); }
void wireguard_tai64n_now(uint8_t *out) { memset(out, 0, 12); }
bool wireguard_is_under_load(void) { return false; }

struct pbuf *pbuf_alloc(int layer, u16_t length, int type)
{
    (void)layer, (void)type;
    struct pbuf *p = malloc(sizeof(*p) + length);
    p->payload = p + 1;
    p->len = p->tot_len = length;
    return p;
}
u8_t pbuf_free(struct pbuf *p) { free(p); return 1; }
err_t pbuf_take(struct pbuf *p, const void *data, u16_t length) { memcpy(p->payload, data, length); return ERR_OK; }
u16_t pbuf_copy_partial(const struct pbuf *p, void *to, u16_t length, u16_t offset)
{
    memcpy(to, (const char *)p->payload + offset, length);
    return length;
}
err_t ip_input(struct pbuf *p, struct netif *netif) { (void)netif; ++delivered; pbuf_free(p); return ERR_OK; }
// The links as lwIP and esp_netif know them: the station first, then the modem. As in the IDF,
// esp_netif looks a name up by the number of the netif and answers ESP_OK in any case:
// - a station that was never started has the number 0, which is that of the loopback;
// - one that was turned off beside the access point has a number that lwIP no longer knows,
//   and no name is written.
struct esp_netif_obj { const char *key; bool registered; struct netif netif; bool listed; };
static struct esp_netif_obj links[3] = {{"WIFI_STA_DEF", false, {.name = {'s', 't'}}, false},
                                        {"PPP_DEF", false, {.name = {'p', 'p'}}, false},
                                        {"", false, {.name = {'l', 'o'}}, true}};
static const struct netif *bound;

struct netif *netif_find(const char *name)
{
    for (unsigned i = 0; i < 3; ++i)
        if (links[i].listed && !strncmp(name, links[i].netif.name, 2) && name[2] == '0' + links[i].netif.num)
            return &links[i].netif;
    return NULL;
}
void netif_set_link_up(struct netif *netif) { (void)netif; }
void netif_set_link_down(struct netif *netif) { (void)netif; }
static struct udp_pcb tunnelSocket;
struct udp_pcb *udp_new(void) { return &tunnelSocket; }
err_t udp_bind(struct udp_pcb *pcb, const ip_addr_t *addr, u16_t port) { (void)pcb, (void)addr, (void)port; return ERR_OK; }
void udp_bind_netif(struct udp_pcb *pcb, const struct netif *netif) { pcb->netif_idx = netif->num + 1; bound = netif; }
void udp_disconnect(struct udp_pcb *pcb) { (void)pcb; }
void udp_recv(struct udp_pcb *pcb, udp_recv_fn receive, void *arg) { (void)pcb, (void)receive, (void)arg; }
void udp_remove(struct udp_pcb *pcb) { (void)pcb; }
err_t udp_sendto_if(struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *to, u16_t port, struct netif *netif)
{
    (void)pcb, (void)p, (void)to, (void)port;
    bool listed = false;
    for (unsigned i = 0; i < 3; ++i)
        listed |= links[i].listed && netif == &links[i].netif;
    assert(listed); // lwIP calls netif->output, and the memory of a removed one is free.
    ++sent;
    return ERR_OK;
}
// As in lwIP: the socket knows its netif by the number, and a removed one is no longer found.
err_t udp_sendto(struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *to, u16_t port)
{
    for (unsigned i = 0; i < 3; ++i)
        if (links[i].listed && links[i].netif.num + 1 == pcb->netif_idx)
            return udp_sendto_if(pcb, p, to, port, &links[i].netif);
    return ERR_RTE;
}
static void (*timer)(void *);
static void *timerOf;
void sys_timeout(u32_t ms, void (*handler)(void *), void *arg)
{
    (void)ms;
    timer = handler;
    timerOf = arg;
    ++timers;
}
void sys_untimeout(void (*handler)(void *), void *arg) { (void)handler, (void)arg; }
esp_netif_t *esp_netif_get_handle_from_ifkey(const char *key)
{
    for (unsigned i = 0; i < 2; ++i)
        if (links[i].registered && !strcmp(key, links[i].key))
            return &links[i];
    return NULL;
}
esp_err_t esp_netif_get_netif_impl_name(esp_netif_t *netif, char *name)
{
    if (!netif)
        return ESP_FAIL;
    for (unsigned i = 0; i < 3; ++i)
        if (links[i].listed && links[i].netif.num == netif->netif.num)
        {
            memcpy(name, links[i].netif.name, 2);
            name[2] = '0' + links[i].netif.num;
            name[3] = 0;
        }
    return ESP_OK;
}
const char *esp_err_to_name(esp_err_t error) { (void)error; return ""; }

static ip4_addr_t ip(unsigned a, unsigned b, unsigned c, unsigned d)
{
    ip4_addr_t address;
    const uint8_t bytes[4] = {a, b, c, d};
    memcpy(&address.addr, bytes, 4);
    return address;
}

// One data packet of the peer arrives, with this inner source and destination.
static bool passes(ip4_addr_t allowed, ip4_addr_t mask, ip4_addr_t source, ip4_addr_t destination)
{
    static struct wireguard_device device;
    static struct netif netif;
    memset(&device, 0, sizeof(device));
    netif.state = &device;
    device.netif = &netif;
    struct wireguard_peer *peer = &device.peers[0];
    peer->valid = peer->active = true;
    peer->allowed_source_ips[0].valid = true;
    peer->allowed_source_ips[0].ip = allowed;
    peer->allowed_source_ips[0].mask = mask;
    struct wireguard_keypair *keypair = &peer->curr_keypair;
    keypair->valid = keypair->initiator = keypair->receiving_valid = keypair->sending_valid = true;
    keypair->keypair_millis = wireguard_sys_now();
    keypair->local_index = 0x1234;
    memset(keypair->sending_key, 3, sizeof(keypair->sending_key));
    memset(keypair->receiving_key, 3, sizeof(keypair->receiving_key));

    uint8_t inner[32] = {0};
    struct ip_hdr header = {0};
    header.v_hl = 0x45;
    header.len = PP_NTOHS(sizeof(inner));
    header.src = source;
    header.dest = destination;
    memcpy(inner, &header, sizeof(header));

    struct pbuf *packet = pbuf_alloc(PBUF_TRANSPORT, 16 + sizeof(inner) + WIREGUARD_AUTHTAG_LEN, PBUF_RAM);
    struct message_transport_data *message = packet->payload;
    memset(message, 0, packet->len);
    message->type = MESSAGE_TRANSPORT_DATA;
    message->receiver = keypair->local_index;
    wireguard_encrypt_packet(message->enc_packet, inner, sizeof(inner), keypair);

    const unsigned before = delivered;
    const ip_addr_t from = ip(192, 0, 2, 1);
    wireguardif_network_rx(&device, NULL, packet, &from, 51820);
    return delivered == before + 1;
}

enum link { gone, idle, kept, noAddress, up }; // idle: never started, kept: started once

static void set(unsigned i, enum link state)
{
    links[i].registered = state != gone;
    links[i].listed = state == noAddress || state == up;
    links[i].netif.num = state == idle ? 0 : 1 + i;
    const ip4_addr_t address = ip(192, 0, 2, 10 + i), none = ip(0, 0, 0, 0);
    links[i].netif.ip_addr = state == up ? address : none;
}

// The link that the tunnel takes, or NULL if it finds none and stays where it was.
static const struct netif *moves(enum link station, enum link modem)
{
    static struct wireguard_device device;
    static struct netif netif;
    static struct udp_pcb socket;
    memset(&device, 0, sizeof(device));
    netif.state = &device;
    device.udp_pcb = &socket;
    set(0, station);
    set(1, modem);
    links[2].netif.ip_addr = ip(127, 0, 0, 1);
    bound = NULL;
    const err_t result = wireguardif_changedevice(&netif);
    assert((result == ERR_OK) == (bound != NULL));
    return bound;
}

static void testUplink(void)
{
    const struct netif *const station = &links[0].netif, *const modem = &links[1].netif;
    assert(moves(up, up) == station);
    assert(moves(up, gone) == station);
    assert(moves(noAddress, up) == modem); // the access point of the station is away
    assert(moves(gone, up) == modem);      // no station since the start
    assert(moves(idle, up) == modem);      // the station is off since the start
    assert(moves(idle, gone) == NULL);
    assert(moves(kept, up) == modem);      // the station was turned off beside the access point
    assert(moves(kept, gone) == NULL);
    assert(moves(noAddress, noAddress) == NULL);
    assert(moves(gone, gone) == NULL);
}

// The timer of the tunnel runs once, when the last request for keys is old enough for another.
static unsigned sentByTimer(void)
{
    now += 6000;
    sent = timers = 0;
    timer(timerOf);
    assert(timers == 1); // It only sets itself again.
    return sent;
}

// The modem starts over: its netif is freed while the tunnel asks the server for keys.
static void testLinkTakenAway(void)
{
    static struct netif tunnel;
    struct wireguardif_init_data start = {0};
    start.private_key = "AQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQE=";
    start.listen_port = 51820;
    tunnel.state = &start;
    set(0, gone);
    set(1, up);
    timers = 0;
    assert(wireguardif_init(&tunnel) == ERR_OK && timers == 1 && bound == &links[1].netif);

    struct wireguardif_peer server;
    wireguardif_peer_init(&server);
    server.public_key = "CQAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=";
    server.endpoint_ip = ip(192, 0, 2, 1);
    server.endport_port = 51820;
    u8_t index = WIREGUARDIF_INVALID_INDEX;
    assert(wireguardif_add_peer(&tunnel, &server, &index) == ERR_OK && wireguardif_connect(&tunnel, index) == ERR_OK);

    assert(sentByTimer() == 1);
    set(1, gone);
    assert(sentByTimer() == 0);
    // The new one has another number: nothing goes out before the tunnel is bound to it.
    set(1, up);
    links[1].netif.num = 7;
    assert(sentByTimer() == 0);
    timers = 0;
    assert(wireguardif_changedevice(&tunnel) == ERR_OK && !timers); // The first timer goes on.
    assert(sentByTimer() == 1);
    wireguardif_shutdown(&tunnel);
    wireguardif_fini(&tunnel);
}

// A session with the server, so that data of lwIP would go out, or none, so that the timer asks for keys.
static void session(struct wireguard_peer *peer, bool keys)
{
    struct wireguard_keypair *keypair = &peer->curr_keypair;
    keypair->valid = keypair->initiator = keypair->receiving_valid = keypair->sending_valid = keys;
    keypair->keypair_millis = wireguard_sys_now();
}

// What leaves the tunnel now: data of lwIP, a request for keys and a keepalive of the timer.
static unsigned everyOutput(struct netif *tunnel, struct wireguard_peer *peer, err_t expected)
{
    const ip4_addr_t inner = ip(10, 77, 0, 1);
    struct pbuf *data = pbuf_alloc(PBUF_TRANSPORT, 32, PBUF_RAM);
    memset(data->payload, 0, data->len);
    session(peer, false);
    unsigned count = sentByTimer();
    session(peer, true);
    sent = 0;
    assert(tunnel->output(tunnel, data, &inner) == expected);
    count += sent;
    session(peer, true);
    peer->last_tx = 0;
    now += 6000;
    sent = 0;
    timer(timerOf);
    count += sent;
    pbuf_free(data);
    return count;
}

// Before the modem is ended the tunnel lets go of its netif: nothing leaves until it is bound again.
static void testRelease(void)
{
    static struct netif tunnel;
    struct wireguardif_init_data start = {0};
    start.private_key = "AQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQE=";
    start.listen_port = 51820;
    tunnel.state = &start;
    set(0, gone);
    set(1, up);
    assert(wireguardif_init(&tunnel) == ERR_OK && bound == &links[1].netif);
    struct wireguard_device *const device = tunnel.state;

    struct wireguardif_peer server;
    wireguardif_peer_init(&server);
    server.public_key = "CQAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="; // everything is behind it
    server.endpoint_ip = ip(192, 0, 2, 1);
    server.endport_port = 51820;
    server.keep_alive = 5;
    u8_t index = WIREGUARDIF_INVALID_INDEX;
    assert(wireguardif_add_peer(&tunnel, &server, &index) == ERR_OK && wireguardif_connect(&tunnel, index) == ERR_OK);
    struct wireguard_peer *const peer = &device->peers[index];
    assert(everyOutput(&tunnel, peer, ERR_OK) == 3);

    // Another netif, or none: nothing changes.
    const u8_t modem = links[1].netif.num + 1;
    assert(!wireguardif_release(&tunnel, links[0].netif.num + 1));
    assert(!wireguardif_release(&tunnel, 0));
    assert(everyOutput(&tunnel, peer, ERR_OK) == 3);

    assert(wireguardif_release(&tunnel, modem));
    assert(wireguardif_release(&tunnel, modem)); // Asked again: it is released.
    assert(tunnelSocket.netif_idx == modem);     // Not bound to none: lwIP would route by default.
    assert(everyOutput(&tunnel, peer, ERR_IF) == 0);
    // Not through a netif that is gone, nor through another one with its number.
    set(1, gone);
    assert(everyOutput(&tunnel, peer, ERR_IF) == 0);
    set(1, up);
    assert(everyOutput(&tunnel, peer, ERR_IF) == 0);
    // Without a link to move to it stays released.
    set(1, gone);
    assert(wireguardif_changedevice(&tunnel) == ERR_IF);
    set(1, up);
    assert(everyOutput(&tunnel, peer, ERR_IF) == 0);

    assert(wireguardif_changedevice(&tunnel) == ERR_OK);
    assert(everyOutput(&tunnel, peer, ERR_OK) == 3);
    wireguardif_shutdown(&tunnel);
    assert(!wireguardif_release(&tunnel, modem)); // no socket any more
    wireguardif_fini(&tunnel);
    assert(!wireguardif_release(&tunnel, modem));
}

int main(void)
{
    testUplink();
    testLinkTakenAway();
    testRelease();
    const ip4_addr_t hub = ip(10, 77, 0, 1), own = ip(10, 77, 0, 2), other = ip(10, 9, 9, 9);
    const ip4_addr_t host = ip(255, 255, 255, 255), any = ip(0, 0, 0, 0);

    // AllowedIPs = hub/32, as a .conf file of a hub has it.
    assert(passes(hub, host, hub, own));
    // A source outside AllowedIPs is not let in, whatever it is addressed to.
    assert(!passes(hub, host, other, own));
    assert(!passes(hub, host, other, hub));
    // AllowedIPs = 0.0.0.0/0 lets everything in.
    assert(passes(any, any, other, own));
    puts("wireguard rx: ok");
    return 0;
}
