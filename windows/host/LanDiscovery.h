#pragma once
#include "Tailnet.h"
#include <string>
#include <vector>

namespace tv {
struct LanSettings {
    std::vector<std::string> subnets;
};

LanSettings loadLanSettings();
bool saveLanSettings(const LanSettings& settings, std::string* err = nullptr);
std::vector<TailnetPeer> discoverLanHosts(const LanSettings& settings, bool refresh = false);
}
