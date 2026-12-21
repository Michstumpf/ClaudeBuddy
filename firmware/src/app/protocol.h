// The hub <-> Buddy WebSocket protocol (README "Protocolo do dispositivo").
// Pure C++ + ArduinoJson, unit-tested in the native env.
#pragma once
#include <cstdint>
#include <string>

#include "state.h"

namespace app {

enum class MessageType { Unknown, State, Speech, Joke, Notice, DecisionResult, DictateResult, CommandResult, Pong };

struct Incoming {
  MessageType type = MessageType::Unknown;
  State state;                  // for State
  std::string text, url, id;    // for Speech / Joke / results
  bool ok = false;              // for results (command_result: handled)
};

// Parses one JSON message from the hub. Unknown fields are ignored, missing
// ones keep their defaults, so the hub can grow the protocol safely.
Incoming parse(const std::string& json);

std::string decision(const std::string& id, bool allow);  // always via "touch"
std::string touch();
std::string settings(const Settings& s);
std::string joke_now();
std::string ping();
std::string battery(int percent, bool charging);
// Sent on every connection: how the board booted (display driver, reset reason),
// so the hub's log shows it without anyone reading the Sistema page.
std::string hello(const char* panel, int dummy_bits, int reset_reason, uint32_t uptime_s);
std::string pomodoro(bool start);
std::string pomodoro_skip();  // ends the current phase now
std::string dictate(const std::string& session_id, const std::string& text);
std::string night(bool on);
std::string command(const std::string& text);  // run a transcribed phrase as a voice command  // the device itself asks for night mode (face down)

}  // namespace app
