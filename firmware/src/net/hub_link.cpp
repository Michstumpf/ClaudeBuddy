#include "hub_link.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WebSocketsClient.h>
#include <WiFi.h>
#include <WiFiManager.h>

// Build-time defaults (secrets.ini, kept out of git; see secrets.ini.example).
#ifndef BUDDY_WIFI_SSID
#define BUDDY_WIFI_SSID ""
#endif
#ifndef BUDDY_WIFI_PASSWORD
#define BUDDY_WIFI_PASSWORD ""
#endif
#ifndef BUDDY_HUB_HOST
#define BUDDY_HUB_HOST ""
#endif
#ifndef BUDDY_HUB_PORT
#define BUDDY_HUB_PORT 8765
#endif
#ifndef BUDDY_HUB_TOKEN
#define BUDDY_HUB_TOKEN ""
#endif

namespace net {
namespace {

WebSocketsClient ws;
HubConfig cfg_;
HubConfig active_;            // cfg_ with the hub address in use
size_t network_ = 0;          // index in cfg_.networks being tried
uint32_t hub_tried_at_ = 0;   // when the WebSocket was last pointed at an address
uint32_t hub_search_at_ = 0;  // when this network's WiFi came up without the hub
bool ota_started_ = false;
constexpr uint32_t kWifiTryMs = 15000;   // per network, before trying the next
constexpr uint32_t kHubRetryMs = 20000;  // offline this long: look for the hub again
constexpr uint32_t kHubMissMs = 60000;   // WiFi up but no hub this long: try the next saved network
MessageHandler on_message_ = nullptr;
StatusHandler on_status_ = nullptr;
enum class Phase { Off, Wifi, Hub, Connected } phase_ = Phase::Off;
uint32_t connected_at_ = 0;  // millis() when the WebSocket opened
uint32_t wifi_started_ = 0;

void status(const char* text, bool connected) {
  if (on_status_) on_status_(text, connected);
}

void on_ws_event(WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED:
      phase_ = Phase::Connected;
      connected_at_ = millis();
      Serial.println("hub: connected");
      if (network_ != 0) {  // the network that reached the hub is tried first next time
        add_network(cfg_, cfg_.networks[network_].ssid, cfg_.networks[network_].password);
        network_ = 0;
        save_config(cfg_);
      }
      status("conectado", true);
      break;
    case WStype_DISCONNECTED:
      // How long the link lasted, and the WiFi signal, to tell drops apart.
      if (phase_ == Phase::Connected)
        Serial.printf("hub: disconnected after %lus (WiFi %d dBm)\n", (unsigned long)((millis() - connected_at_) / 1000),
                      (int)WiFi.RSSI());
      phase_ = Phase::Hub;
      status("procurando o hub…", false);
      break;
    case WStype_TEXT:
      if (on_message_) on_message_(std::string(reinterpret_cast<char*>(payload), length));
      break;
    default:
      break;
  }
}

}  // namespace

HubConfig load_config() {
  HubConfig c;
  Preferences nvs;
  nvs.begin("buddy", true);
  // Networks as JSON [{"s":ssid,"p":password}]; older firmware saved one in ssid/pass.
  JsonDocument doc;
  if (!deserializeJson(doc, nvs.getString("nets", "[]").c_str()))
    for (JsonObject n : doc.as<JsonArray>()) c.networks.push_back({n["s"] | "", n["p"] | ""});
  if (c.networks.empty()) {
    const String ssid = nvs.getString("ssid", BUDDY_WIFI_SSID);
    if (ssid.length()) c.networks.push_back({ssid.c_str(), nvs.getString("pass", BUDDY_WIFI_PASSWORD).c_str()});
  }
  c.host = nvs.getString("host", BUDDY_HUB_HOST).c_str();
  c.port = nvs.getUShort("port", BUDDY_HUB_PORT);
  c.token = nvs.getString("token", BUDDY_HUB_TOKEN).c_str();
  nvs.end();
  return c;
}

void save_config(const HubConfig& c) {
  JsonDocument doc;
  JsonArray nets = doc.to<JsonArray>();
  for (const auto& n : c.networks) {
    JsonObject o = nets.add<JsonObject>();
    o["s"] = n.ssid;
    o["p"] = n.password;
  }
  std::string json;
  serializeJson(doc, json);
  Preferences nvs;
  nvs.begin("buddy", false);
  nvs.putString("nets", json.c_str());
  nvs.remove("ssid");
  nvs.remove("pass");
  nvs.putString("host", c.host.c_str());
  nvs.putUShort("port", c.port);
  nvs.putString("token", c.token.c_str());
  nvs.end();
}

void add_network(HubConfig& c, const std::string& ssid, const std::string& password) {
  if (ssid.empty()) return;
  WifiNetwork n{ssid, password};
  for (auto it = c.networks.begin(); it != c.networks.end(); ++it)
    if (it->ssid == ssid) {
      if (password.empty()) n.password = it->password;
      c.networks.erase(it);
      break;
    }
  c.networks.insert(c.networks.begin(), n);
  if (c.networks.size() > kMaxNetworks) c.networks.resize(kMaxNetworks);
}

const HubConfig& hub_config() { return active_; }

namespace {

void join(size_t i) {
  network_ = i % cfg_.networks.size();
  const auto& n = cfg_.networks[network_];
  WiFi.disconnect();
  WiFi.begin(n.ssid.c_str(), n.password.c_str());
  wifi_started_ = millis();
  Serial.printf("hub: joining WiFi \"%s\"\n", n.ssid.c_str());
}

// The hub's announced address on this network, else the saved one. Blocks up
// to ~3 s (an mDNS query), so only when the hub is not connected anyway.
void point_at_hub() {
  std::string host = cfg_.host;
  uint16_t port = cfg_.port;
  // The hub announces one address per network it is on (home WiFi, the desk's
  // cable...), and only the one on the Buddy's own subnet is reachable: pick it,
  // else the first. MDNS.address() would only give the first.
  mdns_result_t* results = nullptr;
  int found = 0;
  const uint32_t mask = (uint32_t)WiFi.subnetMask(), mine = (uint32_t)WiFi.localIP() & mask;
  IPAddress first, local;
  uint16_t first_port = 0, local_port = 0;
  if (mdns_query_ptr("_claude-buddy", "_tcp", 1500, 4, &results) == ESP_OK) {
    for (mdns_result_t* r = results; r; r = r->next, found++) {
      auto consider = [&](const IPAddress& ip) {
        if (ip == IPAddress()) return;
        if (first == IPAddress()) { first = ip; first_port = r->port; }
        if (local == IPAddress() && ((uint32_t)ip & mask) == mine) { local = ip; local_port = r->port; }
      };
      for (mdns_ip_addr_t* a = r->addr; a; a = a->next)
        if (a->addr.type == MDNS_IP_PROTOCOL_V4) consider(IPAddress(a->addr.u_addr.ip4.addr));
      // The hub also lists its addresses in the TXT record ("addrs"): the A
      // records do not always come back with the service.
      for (size_t t = 0; t < r->txt_count; t++) {
        if (strcmp(r->txt[t].key, "addrs") != 0 || !r->txt[t].value) continue;
        String list(r->txt[t].value);
        if (r->txt_value_len) list = list.substring(0, r->txt_value_len[t]);
        int start = 0;
        while (start < (int)list.length()) {
          int comma = list.indexOf(',', start);
          if (comma < 0) comma = list.length();
          IPAddress ip;
          if (ip.fromString(list.substring(start, comma))) consider(ip);
          start = comma + 1;
        }
      }
    }
    mdns_query_results_free(results);
  }
  const IPAddress pick = local != IPAddress() ? local : first;
  if (pick != IPAddress()) {
    host = pick.toString().c_str();
    port = local != IPAddress() ? local_port : first_port;
  } else {
    found = 0;  // announced without any address: use the saved one
  }
  if (host.empty()) {
    Serial.println("hub: not announced on this network and no address saved");
    hub_tried_at_ = millis();
    return;
  }
  if (host != active_.host || port != active_.port || !hub_tried_at_) {
    Serial.printf("hub: trying %s:%u (%s)\n", host.c_str(), port, found > 0 ? "announced" : "saved");
    active_.host = host;
    active_.port = port;
    ws.disconnect();
    const std::string path = "/ws?token=" + cfg_.token;
    ws.begin(active_.host.c_str(), active_.port, path.c_str());
  }
  hub_tried_at_ = millis();
}

}  // namespace

void hub_begin(const HubConfig& cfg, MessageHandler on_message, StatusHandler on_status) {
  cfg_ = active_ = cfg;
  on_message_ = on_message;
  on_status_ = on_status;
  if (cfg_.networks.empty()) {
    Serial.println("hub: no WiFi configured (serial link only)");
    status("sem WiFi configurado", false);
    return;
  }
  WiFi.mode(WIFI_STA);
  // Modem sleep delays replies by up to a beacon interval or more (worse on a
  // mesh), which can make the heartbeat give up on a hub that is fine.
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(false);  // hub_loop picks the network
  ws.onEvent(on_ws_event);
  ws.setReconnectInterval(5000);  // each try blocks the loop up to WEBSOCKETS_TCP_TIMEOUT
  ws.enableHeartbeat(15000, 5000, 3);  // notices a hub that vanished without closing (~45 s)
  join(0);
  phase_ = Phase::Wifi;
  status("conectando ao WiFi…", false);
}

void hub_loop() {
  switch (phase_) {
    case Phase::Off:
      return;
    case Phase::Wifi:
      if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("hub: WiFi \"%s\" up (%s)\n", cfg_.networks[network_].ssid.c_str(),
                      WiFi.localIP().toString().c_str());
        if (!ota_started_) {
          // Firmware updates over WiFi (pio run -e m5_cores3_ota -t upload), the
          // hub token as password. Also starts mDNS, used to find the hub.
          ArduinoOTA.setHostname("claude-buddy");
          if (!cfg_.token.empty()) ArduinoOTA.setPassword(cfg_.token.c_str());
          ArduinoOTA.onStart([] { status("atualizando o firmware…", false); });
          ArduinoOTA.begin();
          ota_started_ = true;
        }
        phase_ = Phase::Hub;
        status("procurando o hub…", false);
        hub_tried_at_ = 0;
        hub_search_at_ = millis();
        point_at_hub();
      } else if (millis() - wifi_started_ > kWifiTryMs) {
        join(network_ + 1);  // keep trying, round the saved networks; the screen says why it is offline
      }
      return;
    case Phase::Hub:
    case Phase::Connected:
      ArduinoOTA.handle();
      if (WiFi.status() != WL_CONNECTED) {
        phase_ = Phase::Wifi;
        join(network_);
        status("WiFi caiu, reconectando…", false);
        return;
      }
      ws.loop();
      if (phase_ != Phase::Hub) return;
      // The WiFi works but the hub is not on it (the notebook is on the other
      // network): after a minute, go round the saved networks.
      if (cfg_.networks.size() > 1 && millis() - hub_search_at_ > kHubMissMs) {
        Serial.printf("hub: not found on \"%s\", trying the next network\n", cfg_.networks[network_].ssid.c_str());
        ws.disconnect();
        active_.host.clear();  // point_at_hub starts afresh on the next network
        phase_ = Phase::Wifi;
        join(network_ + 1);
        status("procurando o hub em outra rede…", false);
        return;
      }
      // The hub may have moved (the notebook joined another network): look again.
      if (millis() - hub_tried_at_ > kHubRetryMs) point_at_hub();
      return;
  }
}

bool configured() {
  return !load_config().networks.empty();
}

void run_setup_portal(void (*on_screen)(const char*, const char*)) {
  HubConfig c = load_config();
  char port[8];
  snprintf(port, sizeof(port), "%u", c.port);
  WiFiManagerParameter host("host", "Endereço do hub (opcional: o hub se anuncia na rede)", c.host.c_str(), 63);
  WiFiManagerParameter port_param("port", "Porta do hub", port, 6);
  WiFiManagerParameter token("token", "Token do hub (~/.config/claude-buddy/token)", c.token.c_str(), 63);
  WiFiManager wm;
  wm.addParameter(&host);
  wm.addParameter(&port_param);
  wm.addParameter(&token);
  wm.setTitle("Claude Buddy");
  wm.setConfigPortalTimeout(600);
  if (on_screen) on_screen("Conecte o celular na rede", "Buddy-setup e abra 192.168.4.1");
  Serial.println("setup: portal open on WiFi \"Buddy-setup\"");
  if (wm.startConfigPortal("Buddy-setup")) {
    add_network(c, WiFi.SSID().c_str(), WiFi.psk().c_str());
    c.host = host.getValue();
    c.port = static_cast<uint16_t>(atoi(port_param.getValue()) ?: 8765);
    c.token = token.getValue();
    save_config(c);
    if (on_screen) on_screen("Configurado!", "reiniciando…");
    Serial.println("setup: saved, restarting");
  }
  delay(800);
  ESP.restart();
}

bool hub_send(const std::string& json) {
  if (phase_ != Phase::Connected) return false;
  return ws.sendTXT(json.c_str(), json.size());
}

}  // namespace net
