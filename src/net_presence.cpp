// The Orb announces itself on its home network. See net_presence.h.
#ifdef ARDUINO
#include "net_presence.h"
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <lwip/etharp.h>
#include <lwip/netif.h>
#include <lwip/tcpip.h>

namespace {

constexpr uint32_t FAST_MS    = 1000;    // while the network is still learning where we are
constexpr uint32_t FAST_FOR   = 30000;
constexpr uint32_t STEADY_MS  = 30000;   // afterwards, a reminder
constexpr int      PEERS      = 4;       // phones remembered
constexpr uint16_t HELLO_PORT = 9;       // "discard": a phone ignores it, the mesh still carries it

bool      s_wasUp = false;
uint32_t  s_upAt = 0, s_lastAt = 0, s_ip = 0;
uint32_t  s_sent = 0;

uint32_t  s_peer[PEERS] = {0};
bool      s_peersLoaded = false;
WiFiUDP   s_udp;

void load_peers() {
    if (s_peersLoaded) return;
    s_peersLoaded = true;
    Preferences p;
    if (p.begin("orbnet", true)) { p.getBytes("peers", s_peer, sizeof(s_peer)); p.end(); }
}

// lwIP is not ours to call from this task: the frame is sent from its own thread, on the
// interface holding our address (the WiFi station; the setup access point has another).
void announce_in_tcpip(void *) {
    struct netif *n;
    NETIF_FOREACH(n) {
        if (netif_is_up(n) && ip4_addr_get_u32(netif_ip4_addr(n)) == s_ip) { etharp_gratuitous(n); return; }
    }
}

// On our own home network (a /24), and not ourselves.
bool local(uint32_t ip) { return ip && (ip & 0x00FFFFFF) == (s_ip & 0x00FFFFFF) && ip != s_ip; }

void hello_peers() {
    static const uint8_t ping = 0;
    for (int i = 0; i < PEERS; ++i) {
        if (!local(s_peer[i])) continue;
        if (s_udp.beginPacket(IPAddress(s_peer[i]), HELLO_PORT)) { s_udp.write(&ping, 1); s_udp.endPacket(); }
    }
}

}  // namespace

namespace net_presence {

void noteClient(uint32_t ip) {
    load_peers();
    if (!ip || s_peer[0] == ip) return;
    int at = PEERS - 1;
    for (int i = 0; i < PEERS; ++i) if (s_peer[i] == ip) { at = i; break; }
    for (int i = at; i > 0; --i) s_peer[i] = s_peer[i - 1];
    s_peer[0] = ip;
    Preferences p;   // written only when the list changes: a new phone, or a different order
    if (p.begin("orbnet", false)) { p.putBytes("peers", s_peer, sizeof(s_peer)); p.end(); }
}

void tick() {
    const bool up = WiFi.status() == WL_CONNECTED;
    const uint32_t now = millis();
    if (!up) { s_wasUp = false; return; }
    const uint32_t ip = (uint32_t)WiFi.localIP();
    if (!s_wasUp || ip != s_ip) {           // joined, rejoined, or a new address: start over
        s_wasUp = true;
        s_ip = ip;
        s_upAt = now;
        s_lastAt = now - STEADY_MS;         // announce at once
        s_sent = 0;
        load_peers();
    }
    const uint32_t every = (now - s_upAt < FAST_FOR) ? FAST_MS : STEADY_MS;
    if (now - s_lastAt < every) return;
    s_lastAt = now;
    tcpip_callback(announce_in_tcpip, nullptr);
    hello_peers();
    if (++s_sent == 1) {
        int known = 0;
        for (int i = 0; i < PEERS; ++i) if (local(s_peer[i])) ++known;
        Serial.printf("[net] announcing %s on the home network and to %d phone(s) (access point %s, channel %d, %d dBm)\n",
                      WiFi.localIP().toString().c_str(), known, WiFi.BSSIDstr().c_str(), WiFi.channel(), (int)WiFi.RSSI());
    }
}

}  // namespace net_presence
#endif
