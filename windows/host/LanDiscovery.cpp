#include "LanDiscovery.h"
#include "DirectNetwork.h"
#include "HttpClient.h"
#include "SettingsStore.h"
#include "SmallContainers.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cwctype>
#include <cstdlib>
#include <mutex>
#include <thread>

namespace tv {
namespace {
bool parseSubnet(std::string_view text, uint32_t& network, uint32_t& first, uint32_t& count) {
    const auto slash = text.find('/');
    if (slash == text.npos || slash == 0 || slash + 1 == text.size()) return false;
    std::string address(text.substr(0, slash));
    std::string prefixText(text.substr(slash + 1));
    char* tail = nullptr;
    long prefix = std::strtol(prefixText.c_str(), &tail, 10);
    IN_ADDR parsed{};
    if (!tail || *tail || prefix < 22 || prefix > 32 || InetPtonA(AF_INET, address.c_str(), &parsed) != 1) return false;
    const uint32_t ip = ntohl(parsed.S_un.S_addr);
    const uint32_t mask = prefix == 32 ? 0xffffffffu : 0xffffffffu << (32 - prefix);
    network = ip & mask;
    const uint64_t hosts = uint64_t{1} << (32 - prefix);
    if (hosts > 2) { first = network + 1; count = static_cast<uint32_t>(hosts - 2); }
    else { first = network; count = 1; }
    return true;
}

std::string ipString(uint32_t value) {
    IN_ADDR address{};
    address.S_un.S_addr = htonl(value);
    char out[INET_ADDRSTRLEN]{};
    return InetNtopA(AF_INET, &address, out, sizeof(out)) ? out : std::string{};
}

std::vector<std::string> localLanSubnets() {
    ULONG size = 16384;
    std::vector<uint8_t> buf(size);
    ULONG ret = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                     GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                                     reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &size);
    if (ret == ERROR_BUFFER_OVERFLOW) {
        buf.resize(size);
        ret = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                   GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                                   reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &size);
    }
    std::vector<std::string> out;
    if (ret != NO_ERROR) return out;
    for (auto* adapter = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()); adapter; adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp ||
            (adapter->IfType != IF_TYPE_ETHERNET_CSMACD && adapter->IfType != IF_TYPE_IEEE80211)) continue;
        std::wstring adapterName = adapter->FriendlyName ? adapter->FriendlyName : L"";
        std::transform(adapterName.begin(), adapterName.end(), adapterName.begin(),
                       [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
        if (adapterName.find(L"netbird") != std::wstring::npos || adapterName.find(L"tailscale") != std::wstring::npos ||
            adapterName.find(L"wireguard") != std::wstring::npos || adapterName.find(L"wintun") != std::wstring::npos ||
            adapterName.find(L"vpn") != std::wstring::npos || adapterName.find(L"virtual") != std::wstring::npos) continue;
        for (auto* ua = adapter->FirstUnicastAddress; ua; ua = ua->Next) {
            if (!ua->Address.lpSockaddr || ua->Address.lpSockaddr->sa_family != AF_INET ||
                ua->OnLinkPrefixLength < 22 || ua->OnLinkPrefixLength > 32) continue;
            const auto* sin = reinterpret_cast<const sockaddr_in*>(ua->Address.lpSockaddr);
            char ip[INET_ADDRSTRLEN]{};
            if (!InetNtopA(AF_INET, &sin->sin_addr, ip, sizeof(ip))) continue;
            std::string subnet = std::string(ip) + "/" + std::to_string(ua->OnLinkPrefixLength);
            uint32_t network = 0, first = 0, count = 0;
            if (!parseSubnet(subnet, network, first, count)) continue;
            if (std::find(out.begin(), out.end(), subnet) == out.end()) out.push_back(std::move(subnet));
        }
    }
    return out;
}

std::optional<TailnetPeer> probeHost(const std::string& ip, uint16_t port = 7444) {
    http::RequestOptions opts;
    opts.method = L"GET";
    opts.path = L"/api/discovery";
    opts.maxBytes = 4096;
    auto response = http::requestDirect(std::wstring(ip.begin(), ip.end()).c_str(), port, opts,
                                        250, 250, 250, 500, L"NetMote-LAN");
    if (!response.transportOk || response.status != 200 || response.truncated) return std::nullopt;
    auto doc = JsonDoc::parse(response.body);
    auto root = doc.root();
    if (!root.isObject() || root.str("service") != "lanremote") return std::nullopt;
    TailnetPeer peer;
    peer.id = "lan:" + ip;
    peer.name = root.str("name", ip);
    peer.hostName = peer.name;
    peer.dns = ip;
    peer.url = "http://" + ip + ":" + std::to_string(root.i32("directPort", port));
    peer.deviceType = root.str("deviceType", "laptop");
    peer.online = true;
    peer.active = true;
    peer.available = true;
    peer.viewing = root.boolean("viewing", false);
    peer.networkPath = "lan";
    peer.ips.push_back(ip);
    return peer;
}

std::vector<TailnetPeer> scanSubnets(const std::vector<std::string>& subnets) {
    std::vector<uint32_t> addresses;
    std::vector<uint32_t> seenNetworks;
    for (const auto& text : subnets) {
        uint32_t network = 0, first = 0, count = 0;
        if (!parseSubnet(text, network, first, count) ||
            std::find(seenNetworks.begin(), seenNetworks.end(), network) != seenNetworks.end()) continue;
        seenNetworks.push_back(network);
        if (addresses.size() + count > 1024) count = static_cast<uint32_t>(1024 - addresses.size());
        for (uint32_t i = 0; i < count; ++i) addresses.push_back(first + i);
        if (addresses.size() >= 1024) break;
    }
    std::vector<TailnetPeer> found;
    std::mutex foundMutex;
    std::atomic_size_t next{0};
    const size_t workersCount = std::min<size_t>(32, addresses.size());
    std::vector<std::thread> workers;
    workers.reserve(workersCount);
    for (size_t i = 0; i < workersCount; ++i) workers.emplace_back([&] {
        for (;;) {
            const size_t index = next.fetch_add(1);
            if (index >= addresses.size()) break;
            const std::string ip = ipString(addresses[index]);
            if (auto peer = probeHost(ip)) {
                std::lock_guard lock(foundMutex);
                found.push_back(std::move(*peer));
            }
        }
    });
    for (auto& worker : workers) if (worker.joinable()) worker.join();
    return found;
}
}

LanSettings loadLanSettings() {
    LanSettings out;
    auto doc = settings::read();
    doc.root()["lanDiscovery"]["subnets"].forEachArray([&](JsonVal item) {
        if (!item.isString() || out.subnets.size() >= 8) return;
        const auto value = item.str();
        uint32_t network = 0, first = 0, count = 0;
        if (parseSubnet(value, network, first, count)) out.subnets.push_back(value);
    });
    return out;
}

bool saveLanSettings(const LanSettings& value, std::string* err) {
    if (value.subnets.size() > 8) { if (err) *err = "Enter at most 8 LAN subnets."; return false; }
    size_t addressCount = 0;
    for (const auto& subnet : value.subnets) {
        uint32_t network = 0, first = 0, count = 0;
        if (!parseSubnet(subnet, network, first, count) || addressCount + count > 1024) {
            if (err) *err = "Use IPv4 subnets from /22 through /32, with at most 1024 addresses total.";
            return false;
        }
        addressCount += count;
    }
    return settings::update([&](MutJsonVal root) {
        auto lan = root.addObj("lanDiscovery");
        auto subnets = lan.addArr("subnets");
        for (const auto& subnet : value.subnets) subnets.push(subnet);
    }, err);
}

std::vector<TailnetPeer> discoverLanHosts(const LanSettings& config, bool refresh) {
    static std::mutex cacheMutex;
    static std::mutex refreshMutex;
    static std::vector<TailnetPeer> cached;
    static LanSettings cachedConfig;
    static std::chrono::steady_clock::time_point updated{};
    const auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard lock(cacheMutex);
        if (!refresh && config.subnets == cachedConfig.subnets && now - updated < std::chrono::seconds(15)) return cached;
    }
    std::lock_guard refreshLock(refreshMutex);
    {
        std::lock_guard lock(cacheMutex);
        if (!refresh && config.subnets == cachedConfig.subnets &&
            std::chrono::steady_clock::now() - updated < std::chrono::seconds(15)) return cached;
    }
    auto subnets = localLanSubnets();
    for (const auto& subnet : config.subnets)
        if (std::find(subnets.begin(), subnets.end(), subnet) == subnets.end()) subnets.push_back(subnet);
    auto found = scanSubnets(subnets);
    insertionSort(found.begin(), found.end(), [](const TailnetPeer& a, const TailnetPeer& b) {
        auto lower = [](std::string s) { for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
        return lower(a.name) < lower(b.name);
    });
    {
        std::lock_guard lock(cacheMutex);
        cached = found;
        cachedConfig = config;
        updated = std::chrono::steady_clock::now();
    }
    return found;
}
}
