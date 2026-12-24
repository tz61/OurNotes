#pragma once

#include <string>

namespace on {

// What every connection to a server needs, whoever makes it: the sync, the online lookups, the
// translation. (They have no code of their own in common that knows the HTTP library.)

// A connection that was cut (by the other side, or by a phone's system while the app was away)
// is an error to be told. Without this, the next write to it, if only TLS's goodbye, raises
// SIGPIPE, which ends the whole program without a word or a crash report. Called before
// connecting; a handler the program has set stays.
void outliveBrokenConnections();

// The certificate authorities servers are checked against: a file of them, or empty, which is
// the system's. (On a phone OpenSSL finds none, and does not read SSL_CERT_FILE: the mobile app
// brings a list and names it in OURNOTES_CA_FILE.)
std::string certificateAuthorities();

} // namespace on
