// ============================================================================
// ON Settings Manager (on_settings)
// ============================================================================
// Persistent key/value settings store (text file). Commands:
//   on_settings list
//   on_settings get <key>
//   on_settings set <key> <value>
//   on_settings remove <key>
// ============================================================================

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

static std::string settings_path() {
    return "on_settings.txt";
}

static std::map<std::string, std::string> load_settings() {
    std::map<std::string, std::string> m;
    std::ifstream f(settings_path());
    std::string line;
    while (std::getline(f, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        m[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return m;
}

static void save_settings(const std::map<std::string, std::string>& m) {
    std::ofstream f(settings_path(), std::ios::trunc);
    for (auto& kv : m) f << kv.first << "=" << kv.second << "\n";
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("ON Settings Manager\nUsage: %s <list|get|set|remove> ...\n", argv[0]);
        return 1;
    }
    std::string cmd = argv[1];
    auto m = load_settings();
    if (cmd == "list") {
        for (auto& kv : m) std::printf("%s=%s\n", kv.first.c_str(), kv.second.c_str());
        return 0;
    } else if (cmd == "get") {
        if (argc < 3) { std::fprintf(stderr, "missing key\n"); return 1; }
        auto it = m.find(argv[2]);
        if (it == m.end()) { std::fprintf(stderr, "not found\n"); return 1; }
        std::printf("%s\n", it->second.c_str());
        return 0;
    } else if (cmd == "set") {
        if (argc < 4) { std::fprintf(stderr, "missing key/value\n"); return 1; }
        m[argv[2]] = argv[3];
        save_settings(m);
        std::printf("set %s\n", argv[2]);
        return 0;
    } else if (cmd == "remove") {
        if (argc < 3) { std::fprintf(stderr, "missing key\n"); return 1; }
        m.erase(argv[2]);
        save_settings(m);
        std::printf("removed %s\n", argv[2]);
        return 0;
    } else {
        std::fprintf(stderr, "unknown command: %s\n", cmd.c_str());
        return 1;
    }
}
