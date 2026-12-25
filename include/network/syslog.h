#pragma once

// The log over the network. Built only with the feature, so every call stands under
// fw::feature::syslog.
namespace fw::network {

void syslogService(bool linkUp); // In every pass of taskNetwork, and only there.

} // namespace fw::network
