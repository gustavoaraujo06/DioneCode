#pragma once

// Application configuration: the OpenRouter request parameters plus app-level UI
// preferences. Persisted as JSON in %APPDATA%\DioneCode\settings.json. The API
// key is NOT stored here — it lives encrypted via secret_store.

#include "net/openrouter.h"

namespace dione::core {

struct AppConfig
{
    net::RequestConfig request;
    float accent[4] = { 0.776f, 0.302f, 0.933f, 1.0f }; // default dione magenta #C64DEE
};

// Write the config to SettingsPath(). Returns false on I/O error.
bool Save(const AppConfig& cfg);

// Load the config from SettingsPath(), or return defaults if missing/invalid.
AppConfig Load();

} // namespace dione::core
