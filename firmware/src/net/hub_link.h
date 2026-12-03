// The real link: WiFi + the hub's WebSocket (/ws?token=...), same messages as
// the serial test link. Reconnects on its own; never blocks the UI.
#pragma once
#include <string>
#include <vector>

namespace net {

struct WifiNetwork {
  std::string ssid, password;
};

struct HubConfig {
  // Tried in turn until one joins; the last joined comes first. The notebook
  // moves between networks, so the Buddy keeps several.
  std::vector<WifiNetwork> networks;
  // Fallback hub address. The hub announces itself over mDNS
  // (_claude-buddy._tcp, hub/buddy_hub/announce.py), which wins when found.
  std::string host, token;
  uint16_t port = 8765;
};
constexpr size_t kMaxNetworks = 5;

// Saved in NVS (flash); falls back to the build's defaults (secrets.ini).
HubConfig load_config();
void save_config(const HubConfig& cfg);
// Adds the network (or updates its password) as the first one to try.
// An empty password keeps the saved one of a known network.
void add_network(HubConfig& cfg, const std::string& ssid, const std::string& password);
// The hub being used now: the announced address once found, else the saved one.
const HubConfig& hub_config();

using MessageHandler = void (*)(const std::string& json);
// Called with a short status for the screen ("conectando ao WiFi…") and
// whether the hub is connected.
using StatusHandler = void (*)(const char* status, bool connected);

void hub_begin(const HubConfig& cfg, MessageHandler on_message, StatusHandler on_status);
void hub_loop();
bool hub_send(const std::string& json);  // false when not connected

// Setup over the phone: opens the WiFi network "Buddy-setup" with a page to
// pick the WiFi and enter the hub address and token, saves them and restarts.
// Blocks until done; on_screen is told what to show meanwhile.
void run_setup_portal(void (*on_screen)(const char* line1, const char* line2));
bool configured();  // a WiFi network and a token set (otherwise the portal opens at boot)

}  // namespace net
