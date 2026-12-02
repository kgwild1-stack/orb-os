#pragma once
// The Arduino WebServer, with a shorter patience for connections that never ask anything.
// Part of this fork, not Zion's firmware: see OUR-NOTES.md.
//
// The stock server serves ONE connection at a time, and when a connection opens without a
// request it waits up to five seconds (HTTP_MAX_DATA_WAIT, a #define the library does not let
// a build override) before giving up on it. Nobody else is served meanwhile. iPhone Safari
// opens spare connections ahead of time and often leaves them idle, so each one froze the
// Orb's web server for five seconds: the phone app's "changing theme" spinner never finished,
// and a plain reload took thirty seconds (found 2026-12-01).
//
// A real request arrives within milliseconds of the connection opening on a home network, so
// a connection that has said nothing for IDLE_DROP_MS is dropped and the next one is served.
// Safari opens a fresh connection when it actually has something to send.
#ifdef ARDUINO
#include <WebServer.h>

class OrbWebServer : public WebServer {
public:
    using WebServer::WebServer;
    static constexpr unsigned long IDLE_DROP_MS = 600;

    // Hides (does not override) WebServer::handleClient, which is not virtual; main.cpp calls
    // it on an OrbWebServer, so this is the one that runs.
    void handleClient() {
        WebServer::handleClient();
        if (_currentStatus == HC_WAIT_READ && !_currentClient.available() &&
            millis() - _statusChange > IDLE_DROP_MS) {
            _currentClient.stop();
            _currentClient = NetworkClient();
            _currentStatus = HC_NONE;
        }
    }
};
#endif
