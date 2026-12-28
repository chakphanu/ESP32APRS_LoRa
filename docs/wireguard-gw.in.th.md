# WireGuard for gw.in.th

[ภาษาไทย](wireguard-gw.in.th_TH.md)

This guide connects the device to a WireGuard hub such as gw.in.th, so that the hub reaches the web pages of the
device. It uses the standard `.conf` file of wg-quick. The hub itself is set up by its operator.

## Before you start

- Get one `.conf` file for this device from the operator of the hub. Do not use the same file on two devices.
- The file holds a private key. Keep it private, and do not send it to others or put it in a public place.
- Change the web user and password on the page **System** first. The hub makes the web pages reachable from outside.
- The device needs the Internet and the time of day (NTP or GNSS).
- There is one tunnel. If you use the free service now, its public addresses stop working with another server.
- Open the pages in your own network, not through a VPN: the page is lost when the VPN is replaced, and the private key
  goes to the device over plain HTTP.

## Set up

1. Save a copy of the settings on the page **File**. It is the way back. It holds the keys, so keep it private.
2. Open the page **VPN** and choose **.conf file** under **Setup**.
3. Choose the file. Its values go into the fields under **VPN settings**, where you can check and change them. As always, the
   private key and the preshared key are masked. A file without a preshared key removes the one that was stored.
   **Public Client Key** shows the public key of the private key in use. The server must have this one.
4. Press **Save and restart** and confirm. Wait until the page says that the device is back.
5. Look at **State** and **Last Handshake**. `Online` with a handshake a few minutes old or less means that the server
   answers.
6. Open the address that the operator of the hub gave you for this device.

## The file

All values here are placeholders.

```ini
[Interface]
PrivateKey = <private key of this device, 44 characters>
Address = 10.0.0.2/32

[Peer]
PublicKey = <public key of the server, 44 characters>
PresharedKey = <preshared key, 44 characters>
AllowedIPs = 10.0.0.1/32
Endpoint = vpn.example.com:51820
PersistentKeepalive = 25
```

| Line | Rule | Setting |
|---|---|---|
| `PrivateKey` | required | Private Client Key |
| `Address` | required, one IPv4 address; IPv6 entries are left out | Local Address, Netmask |
| `MTU` | optional, 576 to 1420 bytes; a larger one is used as 1420 | MTU |
| `PublicKey` | required | Public Server Key |
| `PresharedKey` | optional | Preshared Key |
| `AllowedIPs` | required, one IPv4 network; IPv6 entries are left out | Allowed IPs, Gateway |
| `Endpoint` | required, a name or IPv4 address and a port; the name has at most 31 characters | Server Address, Server Port |
| `PersistentKeepalive` | optional, 0 to 65535 s | Keepalive |

- A `.conf` file has no netmask and gateway, but the device needs both. An `Address` with `/32` (or none) gets the
  netmask `/24`. The gateway is the address of `AllowedIPs` if that is a single one (`/32`), else the first address of
  the network. A single address in `AllowedIPs` outside the network of `Address` is refused.
- There is one `[Peer]`. A second one is refused.
- `DNS`, `ListenPort`, `Table`, `PreUp`, `PostUp`, `PreDown`, `PostDown`, `SaveConfig` and `FwMark` are not used.
  Commands never run. The device listens on the server port plus 1.
- Any other line is refused with its number.

## When it does not connect

| State | Meaning | What to do |
|---|---|---|
| Off | The VPN is not enabled | Switch on Enable and restart |
| Waiting | No network or no time of day yet | Check WiFi or the modem, and NTP |
| Connecting | The server has not answered yet | Wait a minute |
| Offline | The server does not answer | Check the server name, the port and the keys, and that a firewall passes UDP. Keep Keepalive above 0 behind a router |
| Online, but an upload stops | Full packets are lost on the way, as on some mobile networks | Set MTU to 1280 and restart |
| No address | The name of the server was not found | Check the name and the Internet |
| Bad key | A key is not valid | Load the file again |

- **Reconnect** sets the tunnel up again without a restart.
- A warning about overlapping networks means that the tunnel and your LAN use the same addresses. Ask the operator for
  another address, or change your LAN.
- The page **Logging**, or a syslog server, shows lines that start with `VPN:`.

## Go back

Choose **Free service** or **Manual** on the page VPN, or load the settings file that you saved and restart. With the
free service, **New Register** clears Preshared Key, Keepalive and Allowed IPs. To turn the VPN off, switch off
**Enable**, press **Apply Change** and restart.
