// ============================================================================
// ON Suite - desktop shell for the ON tools
// ============================================================================
// One glass-styled window (SDL2 + SDL2_ttf) that starts and supervises the
// suite's tools. Every child process is created without a console window, so
// the desktop never shows a CLI box: each tool's output is shown inside the
// window instead of in a terminal.
// ============================================================================

#define SDL_MAIN_HANDLED 1
#include <SDL.h>
#include <SDL_ttf.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <SDL_syswm.h>
#else
#include <csignal>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

// ---------------------------------------------------------------------------
// Palette - the suite accent (#2bb569) over a dark "glass" surface.
// ---------------------------------------------------------------------------
struct Color {
    Uint8 r, g, b, a;
};

constexpr Color rgb(int r, int g, int b, int a = 255) {
    return Color{static_cast<Uint8>(r), static_cast<Uint8>(g), static_cast<Uint8>(b),
                 static_cast<Uint8>(a)};
}

constexpr Color kAccent = rgb(43, 181, 105);
constexpr Color kAccentDim = rgb(43, 181, 105, 46);
constexpr Color kAccentGlow = rgb(43, 181, 105, 90);
constexpr Color kText = rgb(234, 245, 239);
constexpr Color kTextDim = rgb(154, 176, 166);
constexpr Color kTextFaint = rgb(112, 133, 124);
constexpr Color kGlass = rgb(255, 255, 255, 16);
constexpr Color kGlassStrong = rgb(255, 255, 255, 26);
constexpr Color kEdge = rgb(255, 255, 255, 34);
constexpr Color kBgTop = rgb(9, 18, 14);
constexpr Color kBgBottom = rgb(14, 30, 23);
constexpr Color kDanger = rgb(226, 106, 106);

constexpr int kWinW = 1180;
constexpr int kWinH = 720;
constexpr int kRadius = 18;

// ---------------------------------------------------------------------------
// Drawing helpers
// ---------------------------------------------------------------------------
void use_color(SDL_Renderer* r, Color c) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
}

void fill_round_rect(SDL_Renderer* r, const SDL_Rect& rc, int radius, Color c) {
    if (rc.w <= 0 || rc.h <= 0) return;
    const int rad = std::min({radius, rc.w / 2, rc.h / 2});
    use_color(r, c);
    if (rad <= 0) {
        SDL_RenderFillRect(r, &rc);
        return;
    }
    SDL_Rect middle{rc.x, rc.y + rad, rc.w, rc.h - 2 * rad};
    SDL_RenderFillRect(r, &middle);
    for (int i = 0; i < rad; ++i) {
        const double dy = rad - i - 0.5;
        const double inset = rad - std::sqrt(std::max(0.0, 1.0 * rad * rad - dy * dy));
        const int pad = static_cast<int>(inset);
        SDL_Rect top{rc.x + pad, rc.y + i, rc.w - 2 * pad, 1};
        SDL_Rect bottom{rc.x + pad, rc.y + rc.h - 1 - i, rc.w - 2 * pad, 1};
        SDL_RenderFillRect(r, &top);
        SDL_RenderFillRect(r, &bottom);
    }
}

void stroke_round_rect(SDL_Renderer* r, const SDL_Rect& rc, int radius, Color c) {
    if (rc.w <= 1 || rc.h <= 1) return;
    const int rad = std::min({radius, rc.w / 2, rc.h / 2});
    use_color(r, c);
    if (rad <= 0) {
        SDL_RenderDrawRect(r, &rc);
        return;
    }
    SDL_RenderDrawLine(r, rc.x + rad, rc.y, rc.x + rc.w - rad - 1, rc.y);
    SDL_RenderDrawLine(r, rc.x + rad, rc.y + rc.h - 1, rc.x + rc.w - rad - 1, rc.y + rc.h - 1);
    SDL_RenderDrawLine(r, rc.x, rc.y + rad, rc.x, rc.y + rc.h - rad - 1);
    SDL_RenderDrawLine(r, rc.x + rc.w - 1, rc.y + rad, rc.x + rc.w - 1, rc.y + rc.h - rad - 1);
    for (int i = 0; i < rad; ++i) {
        const double dy = rad - i - 0.5;
        const double inset =
            rad - std::sqrt(std::max(0.0, 1.0 * rad * rad - dy * dy));
        const int pad = static_cast<int>(inset);
        SDL_RenderDrawPoint(r, rc.x + pad, rc.y + i);
        SDL_RenderDrawPoint(r, rc.x + rc.w - 1 - pad, rc.y + i);
        SDL_RenderDrawPoint(r, rc.x + pad, rc.y + rc.h - 1 - i);
        SDL_RenderDrawPoint(r, rc.x + rc.w - 1 - pad, rc.y + rc.h - 1 - i);
    }
}

void fill_circle(SDL_Renderer* r, int cx, int cy, int radius, Color c) {
    use_color(r, c);
    for (int dy = -radius; dy <= radius; ++dy) {
        const int half = static_cast<int>(
            std::sqrt(std::max(0.0, 1.0 * radius * radius - 1.0 * dy * dy)));
        SDL_RenderDrawLine(r, cx - half, cy + dy, cx + half, cy + dy);
    }
}

struct Fonts {
    TTF_Font* h1 = nullptr;
    TTF_Font* h2 = nullptr;
    TTF_Font* body = nullptr;
    TTF_Font* small = nullptr;
};

void draw_text(SDL_Renderer* r, TTF_Font* font, const std::string& s, int x, int y, Color c) {
    if (font == nullptr || s.empty()) return;
    SDL_Color col{c.r, c.g, c.b, 255};
    SDL_Surface* surface = TTF_RenderUTF8_Blended(font, s.c_str(), col);
    if (surface == nullptr) return;
    SDL_Texture* texture = SDL_CreateTextureFromSurface(r, surface);
    if (texture != nullptr) {
        SDL_Rect dst{x, y, surface->w, surface->h};
        SDL_RenderCopy(r, texture, nullptr, &dst);
        SDL_DestroyTexture(texture);
    }
    SDL_FreeSurface(surface);
}

int text_width(TTF_Font* font, const std::string& s) {
    if (font == nullptr || s.empty()) return 0;
    int w = 0, h = 0;
    if (TTF_SizeUTF8(font, s.c_str(), &w, &h) != 0) return 0;
    return w;
}

std::string fit_text(TTF_Font* font, std::string s, int max_width) {
    if (text_width(font, s) <= max_width) return s;
    while (!s.empty() && text_width(font, s + "...") > max_width) s.pop_back();
    if (!s.empty() && static_cast<unsigned char>(s.back()) >= 0x80) s.pop_back();
    return s + "...";
}

// ---------------------------------------------------------------------------
// Log (shared by every tool)
// ---------------------------------------------------------------------------
std::mutex g_log_mutex;
std::vector<std::string> g_log;

std::string strip_control(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c == 0x1b) {  // skip ANSI colour escapes
            if (i + 1 < raw.size() && raw[i + 1] == '[') {
                i += 2;
                while (i < raw.size() && !(raw[i] >= '@' && raw[i] <= '~')) ++i;
            }
            continue;
        }
        if (c == '\r') continue;
        out.push_back(static_cast<char>(c));
    }
    return out;
}

// ---------------------------------------------------------------------------
// Sources reported by the receiver: "[SOURCES] ip:port|fps|mbps|active;..."
// ---------------------------------------------------------------------------
struct SourceEntry {
    std::string label;
    double fps = 0.0;
    double mbps = 0.0;
    bool active = false;
};

std::mutex g_sources_mutex;
std::vector<SourceEntry> g_sources;

std::vector<SourceEntry> sources_snapshot() {
    std::lock_guard<std::mutex> lock(g_sources_mutex);
    return g_sources;
}

void log_line(const std::string& raw) {
    const std::string line = strip_control(raw);
    if (line.empty()) return;

    if (line.rfind("[SOURCES]", 0) == 0) {
        std::vector<SourceEntry> parsed;
        const std::string rest = line.substr(9);
        size_t pos = 0;
        while (pos < rest.size()) {
            size_t end = rest.find(';', pos);
            if (end == std::string::npos) end = rest.size();
            std::string item = rest.substr(pos, end - pos);
            while (!item.empty() && item.front() == ' ') item.erase(item.begin());
            if (!item.empty() && item != "none") {
                SourceEntry entry;
                const size_t bar1 = item.find('|');
                if (bar1 != std::string::npos) {
                    entry.label = item.substr(0, bar1);
                    const size_t bar2 = item.find('|', bar1 + 1);
                    const size_t bar3 = bar2 == std::string::npos ? std::string::npos
                                                                  : item.find('|', bar2 + 1);
                    if (bar2 != std::string::npos) {
                        entry.fps = std::atof(item.substr(bar1 + 1, bar2 - bar1 - 1).c_str());
                    }
                    if (bar3 != std::string::npos) {
                        entry.mbps = std::atof(item.substr(bar2 + 1, bar3 - bar2 - 1).c_str());
                        entry.active = item.substr(bar3 + 1) == "1";
                    }
                } else {
                    entry.label = item;
                }
                if (!entry.label.empty()) parsed.push_back(entry);
            }
            pos = end + 1;
        }
        std::lock_guard<std::mutex> lock(g_sources_mutex);
        g_sources = parsed;
        return;  // control traffic stays out of the activity log
    }

    std::lock_guard<std::mutex> lock(g_log_mutex);
    g_log.push_back(line);
    if (g_log.size() > 400) g_log.erase(g_log.begin(), g_log.begin() + 100);
}

std::vector<std::string> log_snapshot() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    return g_log;
}

// ---------------------------------------------------------------------------
// Child processes (always created without a console window)
// ---------------------------------------------------------------------------
struct Process {
    std::string tool;  // display name
    std::thread reader;  // drains the child's output into the log
    std::atomic<bool> running{false};
#ifdef _WIN32
    HANDLE handle = nullptr;
    HANDLE in_handle = nullptr;  // stdin of the child: control commands
#else
    int pid = 0;
    int in_fd = -1;
#endif
};

void stop_process(Process& p) {
#ifdef _WIN32
    if (p.handle != nullptr) {
        DWORD code = 0;
        if (GetExitCodeProcess(p.handle, &code) && code == STILL_ACTIVE) {
            TerminateProcess(p.handle, 0);
        }
        CloseHandle(p.handle);
        p.handle = nullptr;
    }
    if (p.in_handle != nullptr) {
        CloseHandle(p.in_handle);
        p.in_handle = nullptr;
    }
#else
    if (p.pid > 0) {
        kill(p.pid, SIGTERM);
        int status = 0;
        waitpid(p.pid, &status, WNOHANG);
        p.pid = 0;
    }
    if (p.in_fd >= 0) {
        close(p.in_fd);
        p.in_fd = -1;
    }
#endif
    p.running = false;
    if (p.reader.joinable()) p.reader.join();
}

#ifdef _WIN32
std::string windows_quote(const std::string& s) {
    return "\"" + s + "\"";
}

bool start_process(Process& p, const std::string& exe, const std::vector<std::string>& args) {
    stop_process(p);
    if (exe.empty()) {
        log_line("[suite] " + p.tool + ": ejecutable no encontrado");
        return false;
    }

    std::string command = windows_quote(exe);
    for (const auto& a : args) command += " " + windows_quote(a);

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE read_end = nullptr;
    HANDLE write_end = nullptr;
    if (!CreatePipe(&read_end, &write_end, &sa, 0)) {
        log_line("[suite] CreatePipe fallo");
        return false;
    }
    SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);

    // A stdin pipe lets the suite drive the tool while it runs (the receiver
    // switches between senders with "select <ip:port>").
    HANDLE stdin_read = nullptr;
    HANDLE stdin_write = nullptr;
    if (!CreatePipe(&stdin_read, &stdin_write, &sa, 0)) {
        CloseHandle(read_end);
        CloseHandle(write_end);
        log_line("[suite] CreatePipe (stdin) fallo");
        return false;
    }
    SetHandleInformation(stdin_write, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = write_end;
    si.hStdError = write_end;
    si.hStdInput = stdin_read;

    PROCESS_INFORMATION pi{};
    std::vector<char> cmd(command.begin(), command.end());
    cmd.push_back('\0');
    const BOOL ok = CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(write_end);
    CloseHandle(stdin_read);
    if (!ok) {
        CloseHandle(read_end);
        CloseHandle(stdin_write);
        log_line("[suite] no se pudo iniciar " + exe);
        return false;
    }
    CloseHandle(pi.hThread);

    p.handle = pi.hProcess;
    p.in_handle = stdin_write;
    p.running = true;
    log_line("[suite] " + p.tool + " iniciado (pid " + std::to_string(pi.dwProcessId) + ")");

    p.reader = std::thread([&p, read_end]() {
        char chunk[4096];
        std::string pending;
        DWORD got = 0;
        while (ReadFile(read_end, chunk, sizeof(chunk), &got, nullptr) && got > 0) {
            pending.append(chunk, got);
            size_t pos = 0;
            while ((pos = pending.find('\n')) != std::string::npos) {
                log_line(pending.substr(0, pos));
                pending.erase(0, pos + 1);
            }
            if (pending.size() > 16384) {
                log_line(pending);
                pending.clear();
            }
        }
        if (!pending.empty()) log_line(pending);
        CloseHandle(read_end);
        p.running = false;
        log_line("[suite] " + p.tool + " termino");
    });
    return true;
}
#else
bool start_process(Process& p, const std::string& exe, const std::vector<std::string>& args) {
    stop_process(p);
    if (exe.empty()) {
        log_line("[suite] " + p.tool + ": ejecutable no encontrado");
        return false;
    }
    int fds[2] = {-1, -1};
    if (pipe(fds) != 0) return false;
    int in_fds[2] = {-1, -1};
    if (pipe(in_fds) != 0) {
        close(fds[0]);
        close(fds[1]);
        return false;
    }

    const pid_t pid = fork();
    if (pid == 0) {
        dup2(fds[1], STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        dup2(in_fds[0], STDIN_FILENO);
        close(fds[0]);
        close(fds[1]);
        close(in_fds[0]);
        close(in_fds[1]);
        std::vector<char*> argv;
        argv.push_back(const_cast<char*>(exe.c_str()));
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        execv(exe.c_str(), argv.data());
        _exit(127);
    }
    close(fds[1]);
    close(in_fds[0]);
    if (pid < 0) {
        close(fds[0]);
        close(in_fds[1]);
        log_line("[suite] fork fallo");
        return false;
    }
    p.pid = pid;
    p.in_fd = in_fds[1];
    p.running = true;
    log_line("[suite] " + p.tool + " iniciado (pid " + std::to_string(pid) + ")");

    p.reader = std::thread([&p, fds]() {
        char chunk[4096];
        std::string pending;
        ssize_t got = 0;
        while ((got = read(fds[0], chunk, sizeof(chunk))) > 0) {
            pending.append(chunk, static_cast<size_t>(got));
            size_t pos = 0;
            while ((pos = pending.find('\n')) != std::string::npos) {
                log_line(pending.substr(0, pos));
                pending.erase(0, pos + 1);
            }
            if (pending.size() > 16384) {
                log_line(pending);
                pending.clear();
            }
        }
        if (!pending.empty()) log_line(pending);
        close(fds[0]);
        p.running = false;
        log_line("[suite] " + p.tool + " termino");
    });
    return true;
}
#endif

// Sends one control line to a running tool (no-op when it is stopped).
void send_line(Process& p, const std::string& line) {
#ifdef _WIN32
    if (p.in_handle == nullptr) return;
    const std::string payload = line + "\n";
    DWORD written = 0;
    WriteFile(p.in_handle, payload.data(), static_cast<DWORD>(payload.size()), &written,
              nullptr);
#else
    if (p.in_fd < 0) return;
    const std::string payload = line + "\n";
    const ssize_t ignored = write(p.in_fd, payload.data(), payload.size());
    (void)ignored;
#endif
}

// ---------------------------------------------------------------------------
// Tool discovery: the packaged build keeps every .exe side by side, the CMake
// build tree keeps one directory per tool.
// ---------------------------------------------------------------------------
std::string executable_dir() {
#ifdef _WIN32
    char path[MAX_PATH] = {0};
    if (GetModuleFileNameA(nullptr, path, sizeof(path)) == 0) return ".";
    std::string full(path);
    const size_t cut = full.find_last_of("\\/");
    return cut == std::string::npos ? "." : full.substr(0, cut);
#else
    char path[4096] = {0};
    const ssize_t len = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (len <= 0) return ".";
    std::string full(path, static_cast<size_t>(len));
    const size_t cut = full.find_last_of('/');
    return cut == std::string::npos ? "." : full.substr(0, cut);
#endif
}

bool file_exists(const std::string& path) {
#ifdef _WIN32
    const DWORD attrs = GetFileAttributesA(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
#else
    return access(path.c_str(), X_OK) == 0;
#endif
}

std::string find_tool(const std::string& base) {
    static const std::string root = executable_dir();
#ifdef _WIN32
    const std::string name = base + ".exe";
    const char sep = '\\';
#else
    const std::string name = base;
    const char sep = '/';
#endif
    const std::vector<std::string> dirs = {
        root,
        root + sep + ".." + sep + "hevc_stream",
        root + sep + ".." + sep + "capture",
        root + sep + ".." + sep + "virtualcam",
        root + sep + ".." + sep + "viewer",
        "dist",
    };
    for (const auto& dir : dirs) {
        const std::string candidate = dir + sep + name;
        if (file_exists(candidate)) return candidate;
    }
    return {};
}

// ---------------------------------------------------------------------------
// UI state
// ---------------------------------------------------------------------------
enum class Action {
    None,
    NavSender,
    NavReceiver,
    NavCamera,
    SourcePattern,
    SourceScreen,
    ToggleSender,
    ToggleReceiver,
    ToggleCamera,
    Minimize,
    Close,
    EditField,    // arg = Field id
    CommitEdit,
    PickSource,   // arg = index in the source list
    AutoSource,
};

// Every option the command line tools accept, editable from the window.
enum Field {
    FieldNone = -1,
    FieldDest = 0,
    FieldPreset,
    FieldPort,
    FieldWidth,
    FieldHeight,
    FieldFps,
    FieldBitrate,
    FieldGop,
    FieldRxPort,
    FieldRxTimeout,
    FieldCamPort,
    FieldCamFps,
};

struct Settings {
    std::string dest = "255.255.255.255";
    std::string preset = "ultrafast";
    int port = 5000;
    int width = 1920;
    int height = 1080;
    int fps = 60;
    int bitrate = 8000000;
    int gop = 60;
    int rx_port = 5000;
    int rx_timeout = 100;
    int cam_port = 5000;
    int cam_fps = 60;
};

struct Hit {
    SDL_Rect rect;
    Action action;
    int arg = -1;
};

struct App {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    Fonts fonts;
    Process sender{"Emisor"};
    Process receiver{"Visor"};
    Process camera{"Camara virtual"};
    bool running = true;
    int page = 0;        // 0 = emisor, 1 = receptor, 2 = camara virtual
    int source = 0;      // 0 = patron de prueba, 1 = pantalla
    Settings cfg;
    int editing = FieldNone;
    std::string edit_buffer;
    std::vector<SourceEntry> sources;
    std::string active_source;
    bool dragging = false;
    int drag_offset_x = 0;
    int drag_offset_y = 0;
    int mouse_x = -1;
    int mouse_y = -1;
};

std::vector<Hit> g_hits;

bool inside(const SDL_Rect& rc, int x, int y) {
    return x >= rc.x && y >= rc.y && x < rc.x + rc.w && y < rc.y + rc.h;
}

Hit hit_test(int x, int y) {
    for (const auto& hit : g_hits) {
        if (inside(hit.rect, x, y)) return hit;
    }
    return Hit{SDL_Rect{0, 0, 0, 0}, Action::None, -1};
}

void add_hit(const SDL_Rect& rc, Action action, int arg = -1) {
    g_hits.push_back(Hit{rc, action, arg});
}

// Defined with the widgets; used by the actions above them.
std::string field_text(const Settings& c, int field);
bool apply_field(Settings& c, int field, const std::string& text);

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------
void toggle_sender(App& app) {
    if (app.sender.running) {
        stop_process(app.sender);
        return;
    }
    const Settings& c = app.cfg;
    if (app.source == 0) {
        const std::string exe = find_tool("on_hevc_sender");
        start_process(app.sender, exe,
                      {"--remote", c.dest, "--port", std::to_string(c.port),
                       "--width", std::to_string(c.width), "--height", std::to_string(c.height),
                       "--fps", std::to_string(c.fps),
                       "--bitrate", std::to_string(c.bitrate),
                       "--gop", std::to_string(c.gop), "--preset", c.preset});
    } else {
        const std::string exe = find_tool("on_capture");
        start_process(app.sender, exe,
                      {"--source", "screen", "--remote", c.dest,
                       "--port", std::to_string(c.port), "--fps", std::to_string(c.fps),
                       "--bitrate", std::to_string(c.bitrate)});
    }
}

void toggle_receiver(App& app) {
    if (app.receiver.running) {
        stop_process(app.receiver);
        return;
    }
    const std::string exe = find_tool("on_hevc_receiver");
    start_process(app.receiver, exe,
                  {"--port", std::to_string(app.cfg.rx_port),
                   "--frame-timeout", std::to_string(app.cfg.rx_timeout)});
    send_line(app.receiver, "auto");
}

void toggle_camera(App& app) {
    if (app.camera.running) {
        stop_process(app.camera);
        return;
    }
    const std::string exe = find_tool("on_virtualcam");
    start_process(app.camera, exe,
                  {"--port", std::to_string(app.cfg.cam_port),
                   "--fps", std::to_string(app.cfg.cam_fps)});
}

void perform(App& app, Action action, int arg = -1) {
    switch (action) {
        case Action::NavSender: app.page = 0; break;
        case Action::NavReceiver: app.page = 1; break;
        case Action::NavCamera: app.page = 2; break;
        case Action::SourcePattern: app.source = 0; break;
        case Action::SourceScreen: app.source = 1; break;
        case Action::ToggleSender: toggle_sender(app); break;
        case Action::ToggleReceiver: toggle_receiver(app); break;
        case Action::ToggleCamera: toggle_camera(app); break;
        case Action::Minimize: SDL_MinimizeWindow(app.window); break;
        case Action::EditField:
            if (app.editing != FieldNone && app.editing != arg) perform(app, Action::CommitEdit);
            app.editing = arg;
            app.edit_buffer = field_text(app.cfg, arg);
            SDL_StartTextInput();
            break;
        case Action::CommitEdit:
            if (app.editing != FieldNone) {
                if (!apply_field(app.cfg, app.editing, app.edit_buffer)) {
                    log_line("[suite] valor rechazado, se mantiene el anterior");
                }
            }
            app.editing = FieldNone;
            app.edit_buffer.clear();
            SDL_StopTextInput();
            break;
        case Action::PickSource:
            if (arg >= 0 && arg < static_cast<int>(app.sources.size())) {
                send_line(app.receiver, "select " + app.sources[static_cast<size_t>(arg)].label);
                app.active_source = app.sources[static_cast<size_t>(arg)].label;
            }
            break;
        case Action::AutoSource:
            send_line(app.receiver, "auto");
            app.active_source.clear();
            break;
        case Action::Close:
            stop_process(app.sender);
            stop_process(app.receiver);
            stop_process(app.camera);
            app.running = false;
            break;
        case Action::None: break;
    }
}

// ---------------------------------------------------------------------------
// Widgets
// ---------------------------------------------------------------------------
void draw_card(SDL_Renderer* r, const SDL_Rect& rc) {
    fill_round_rect(r, rc, kRadius, kGlass);
    stroke_round_rect(r, rc, kRadius, kEdge);
}

void draw_label(SDL_Renderer* r, const Fonts& f, const std::string& text, int x, int y) {
    draw_text(r, f.small, text, x, y, kTextFaint);
}

void draw_value(SDL_Renderer* r, const Fonts& f, const std::string& text, int x, int y) {
    draw_text(r, f.body, text, x, y, kText);
}

void draw_pill(SDL_Renderer* r, const Fonts& f, const std::string& text, int x, int y) {
    const int w = text_width(f.small, text) + 22;
    SDL_Rect rc{x, y, w, 24};
    fill_round_rect(r, rc, 12, kAccentDim);
    stroke_round_rect(r, rc, 12, rgb(43, 181, 105, 90));
    draw_text(r, f.small, text, x + 11, y + 4, kAccent);
}

void draw_primary_button(SDL_Renderer* r, const Fonts& f, const SDL_Rect& rc,
                         const std::string& label, Action action, bool danger) {
    const Color base = danger ? kDanger : kAccent;
    fill_round_rect(r, rc, 14, base);
    const int tw = text_width(f.h2, label);
    draw_text(r, f.h2, label, rc.x + (rc.w - tw) / 2, rc.y + (rc.h - 22) / 2,
              rgb(8, 20, 14));
    add_hit(rc, action);
}

void draw_ghost_button(SDL_Renderer* r, const Fonts& f, const SDL_Rect& rc,
                       const std::string& label, bool active, Action action, int arg = -1) {
    fill_round_rect(r, rc, 12, active ? kAccentDim : kGlass);
    stroke_round_rect(r, rc, 12, active ? rgb(43, 181, 105, 120) : kEdge);
    const std::string shown = fit_text(f.body, label, rc.w - 16);
    const int tw = text_width(f.body, shown);
    draw_text(r, f.body, shown, rc.x + (rc.w - tw) / 2, rc.y + (rc.h - 20) / 2,
              active ? kAccent : kTextDim);
    add_hit(rc, action, arg);
}

// Editable value: label above, current text below, accent border while typing.
void draw_field(SDL_Renderer* r, const Fonts& f, const SDL_Rect& rc, const std::string& label,
                const std::string& value, int field, int editing) {
    const bool active = editing == field;
    fill_round_rect(r, rc, 10, active ? kAccentDim : kGlass);
    stroke_round_rect(r, rc, 10, active ? kAccent : kEdge);
    draw_text(r, f.small, label, rc.x + 12, rc.y + 6, kTextFaint);
    const std::string shown = value.empty() ? "-" : value;
    draw_text(r, f.body, fit_text(f.body, shown, rc.w - 24), rc.x + 12, rc.y + 23, kText);
    add_hit(rc, Action::EditField, field);
}

// The command line options are the source of truth: fill from Settings only.
std::string field_text(const Settings& c, int field) {
    switch (field) {
        case FieldDest: return c.dest;
        case FieldPreset: return c.preset;
        case FieldPort: return std::to_string(c.port);
        case FieldWidth: return std::to_string(c.width);
        case FieldHeight: return std::to_string(c.height);
        case FieldFps: return std::to_string(c.fps);
        case FieldBitrate: return std::to_string(c.bitrate);
        case FieldGop: return std::to_string(c.gop);
        case FieldRxPort: return std::to_string(c.rx_port);
        case FieldRxTimeout: return std::to_string(c.rx_timeout);
        case FieldCamPort: return std::to_string(c.cam_port);
        case FieldCamFps: return std::to_string(c.cam_fps);
        default: return {};
    }
}

bool apply_field(Settings& c, int field, const std::string& text) {
    const int value = std::atoi(text.c_str());
    switch (field) {
        case FieldDest:
            if (text.empty()) return false;
            c.dest = text;
            return true;
        case FieldPreset:
            if (text.empty()) return false;
            c.preset = text;
            return true;
        case FieldPort:
            if (value < 1 || value > 65535) return false;
            c.port = value;
            return true;
        case FieldWidth:
            if (value < 160 || value > 7680) return false;
            c.width = value & ~1;
            return true;
        case FieldHeight:
            if (value < 120 || value > 4320) return false;
            c.height = value & ~1;
            return true;
        case FieldFps:
            if (value < 1 || value > 240) return false;
            c.fps = value;
            return true;
        case FieldBitrate:
            if (value < 100000 || value > 100000000) return false;
            c.bitrate = value;
            return true;
        case FieldGop:
            if (value < 1 || value > 600) return false;
            c.gop = value;
            return true;
        case FieldRxPort:
            if (value < 1 || value > 65535) return false;
            c.rx_port = value;
            return true;
        case FieldRxTimeout:
            if (value < 10 || value > 2000) return false;
            c.rx_timeout = value;
            return true;
        case FieldCamPort:
            if (value < 1 || value > 65535) return false;
            c.cam_port = value;
            return true;
        case FieldCamFps:
            if (value < 1 || value > 240) return false;
            c.cam_fps = value;
            return true;
        default:
            return false;
    }
}

void draw_nav_item(SDL_Renderer* r, const Fonts& f, const SDL_Rect& rc,
                   const std::string& label, bool active, Action action) {
    if (active) {
        fill_round_rect(r, rc, 12, kAccentDim);
        SDL_Rect bar{rc.x + 3, rc.y + 10, 3, rc.h - 20};
        fill_round_rect(r, bar, 2, kAccent);
    }
    draw_text(r, f.body, label, rc.x + 18, rc.y + (rc.h - 20) / 2,
              active ? kText : kTextDim);
    add_hit(rc, action);
}

void draw_status_dot(SDL_Renderer* r, int cx, int cy, bool live) {
    fill_circle(r, cx, cy, 5, live ? kAccent : kTextFaint);
    if (live) fill_circle(r, cx, cy, 9, kAccentGlow);
}

// ---------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------
void draw_header(SDL_Renderer* r, const Fonts& f, const std::string& title,
                 const std::string& subtitle) {
    draw_text(r, f.h1, title, 290, 84, kText);
    draw_text(r, f.body, subtitle, 290, 120, kTextDim);
}

void draw_log_card(SDL_Renderer* r, const Fonts& f, const SDL_Rect& rc) {
    draw_card(r, rc);
    draw_label(r, f, "ACTIVIDAD", rc.x + 22, rc.y + 16);
    const std::vector<std::string> lines = log_snapshot();
    const int line_height = 18;
    const int visible = (rc.h - 60) / line_height;
    int first = static_cast<int>(lines.size()) - visible;
    if (first < 0) first = 0;
    int y = rc.y + 44;
    for (int i = first; i < static_cast<int>(lines.size()); ++i) {
        const std::string& line = lines[static_cast<size_t>(i)];
        Color color = kTextDim;
        if (line.find("error") != std::string::npos ||
            line.find("failed") != std::string::npos ||
            line.find("fallo") != std::string::npos) {
            color = kDanger;
        } else if (line.rfind("[TX]", 0) == 0 || line.rfind("[RX]", 0) == 0 ||
                   line.rfind("[VCAM]", 0) == 0) {
            color = kAccent;
        } else if (line.rfind("[suite]", 0) == 0) {
            color = kText;
        }
        draw_text(r, f.small, fit_text(f.small, line, rc.w - 44), rc.x + 22, y, color);
        y += line_height;
    }
    if (lines.empty()) {
        draw_text(r, f.small, "sin actividad todavia", rc.x + 22, rc.y + 50, kTextFaint);
    }
}

void draw_sender_page(App& app, SDL_Renderer* r) {
    const Fonts& f = app.fonts;
    const Settings& c = app.cfg;
    draw_header(r, f, "Emisor", "HEVC sobre ON, difundido a la LAN");

    SDL_Rect target{290, 152, 872, 168};
    draw_card(r, target);
    draw_label(r, f, "DESTINO Y CODIFICACION", target.x + 22, target.y + 14);
    draw_field(r, f, SDL_Rect{target.x + 22, target.y + 38, 250, 50}, "IP / BROADCAST",
               field_text(c, FieldDest), FieldDest, app.editing);
    draw_field(r, f, SDL_Rect{target.x + 284, target.y + 38, 170, 50}, "PRESET x265",
               field_text(c, FieldPreset), FieldPreset, app.editing);
    draw_field(r, f, SDL_Rect{target.x + 466, target.y + 38, 130, 50}, "PUERTO",
               field_text(c, FieldPort), FieldPort, app.editing);
    draw_field(r, f, SDL_Rect{target.x + 22, target.y + 98, 130, 50}, "ANCHO",
               field_text(c, FieldWidth), FieldWidth, app.editing);
    draw_field(r, f, SDL_Rect{target.x + 164, target.y + 98, 130, 50}, "ALTO",
               field_text(c, FieldHeight), FieldHeight, app.editing);
    draw_field(r, f, SDL_Rect{target.x + 306, target.y + 98, 110, 50}, "FPS",
               field_text(c, FieldFps), FieldFps, app.editing);
    draw_field(r, f, SDL_Rect{target.x + 428, target.y + 98, 190, 50}, "BITRATE bps",
               field_text(c, FieldBitrate), FieldBitrate, app.editing);
    draw_field(r, f, SDL_Rect{target.x + 630, target.y + 98, 110, 50}, "GOP",
               field_text(c, FieldGop), FieldGop, app.editing);

    SDL_Rect source{290, 332, 872, 88};
    draw_card(r, source);
    draw_label(r, f, "FUENTE", source.x + 22, source.y + 14);
    draw_ghost_button(r, f, SDL_Rect{source.x + 22, source.y + 34, 180, 44},
                      "Patron de prueba", app.source == 0, Action::SourcePattern);
    draw_ghost_button(r, f, SDL_Rect{source.x + 214, source.y + 34, 150, 44},
                      "Pantalla", app.source == 1, Action::SourceScreen);
    draw_text(r, f.small, app.source == 0 ? "barras + movimiento real"
                                          : "escritorio completo (gdigrab / x11grab)",
              source.x + 380, source.y + 48, kTextFaint);

    SDL_Rect action{290, 436, 232, 52};
    draw_primary_button(r, f, action, app.sender.running ? "Detener" : "Iniciar envio",
                        Action::ToggleSender, app.sender.running);
    draw_status_dot(r, action.x + action.w + 24, action.y + 26, app.sender.running);
    draw_text(r, f.small, app.sender.running ? "emitiendo" : "detenido",
              action.x + action.w + 38, action.y + 17,
              app.sender.running ? kAccent : kTextFaint);

    draw_log_card(r, f, SDL_Rect{290, 504, 872, 184});
}

void draw_receiver_page(App& app, SDL_Renderer* r) {
    const Fonts& f = app.fonts;
    const Settings& c = app.cfg;
    draw_header(r, f, "Receptor", "Escucha la difusion ON y elige que emisor ver");

    SDL_Rect info{290, 152, 872, 116};
    draw_card(r, info);
    draw_label(r, f, "ESCUCHA", info.x + 22, info.y + 14);
    draw_field(r, f, SDL_Rect{info.x + 22, info.y + 38, 150, 50}, "PUERTO UDP",
               field_text(c, FieldRxPort), FieldRxPort, app.editing);
    draw_field(r, f, SDL_Rect{info.x + 184, info.y + 38, 160, 50}, "TIMEOUT ms",
               field_text(c, FieldRxTimeout), FieldRxTimeout, app.editing);
    draw_text(r, f.small, "0.0.0.0 - acepta cualquier emisor en broadcast",
              info.x + 366, info.y + 56, kTextFaint);

    // Live source list from the receiver's [SOURCES] lines; click to switch.
    SDL_Rect list{290, 282, 872, 140};
    draw_card(r, list);
    draw_label(r, f, "FUENTES DETECTADAS", list.x + 22, list.y + 14);
    if (app.sources.empty()) {
        draw_text(r, f.small,
                  app.receiver.running ? "esperando emisores en la LAN..."
                                       : "abri el visor para descubrir fuentes",
                  list.x + 22, list.y + 46, kTextFaint);
    } else {
        int x = list.x + 22;
        for (size_t i = 0; i < app.sources.size() && i < 4; ++i) {
            const SourceEntry& entry = app.sources[i];
            const std::string label = std::to_string(i + 1) + "  " + entry.label;
            draw_ghost_button(r, f, SDL_Rect{x, list.y + 40, 196, 44}, label,
                              entry.active, Action::PickSource, static_cast<int>(i));
            x += 206;
        }
    }
    draw_ghost_button(r, f, SDL_Rect{list.x + 22, list.y + 92, 130, 36}, "Automatico",
                      app.active_source.empty(), Action::AutoSource);
    if (!app.sources.empty()) {
        const SourceEntry& first = app.sources.front();
        char detail[160];
        std::snprintf(detail, sizeof(detail), "%zu fuente(s) - %.1f fps, %.2f Mbps en %s",
                      app.sources.size(), first.fps, first.mbps, first.label.c_str());
        draw_text(r, f.small, detail, list.x + 168, list.y + 102, kTextFaint);
    }

    SDL_Rect action{290, 438, 232, 52};
    draw_primary_button(r, f, action, app.receiver.running ? "Detener" : "Abrir visor",
                        Action::ToggleReceiver, app.receiver.running);
    draw_status_dot(r, action.x + action.w + 24, action.y + 26, app.receiver.running);
    draw_text(r, f.small, app.receiver.running ? "recibiendo" : "detenido",
              action.x + action.w + 38, action.y + 17,
              app.receiver.running ? kAccent : kTextFaint);

    draw_log_card(r, f, SDL_Rect{290, 506, 872, 182});
}

void draw_camera_page(App& app, SDL_Renderer* r) {
    const Fonts& f = app.fonts;
    draw_header(r, f, "Camara virtual", "Publica la difusion ON como camara del sistema");

    SDL_Rect info{290, 152, 872, 140};
    draw_card(r, info);
    draw_label(r, f, "SALIDA", info.x + 22, info.y + 14);
#if defined(_WIN32)
    draw_value(r, f, "ON Webcam (DirectShow)", info.x + 22, info.y + 36);
    draw_pill(r, f, "CAMARA DEL SISTEMA", info.x + 22, info.y + 66);
    draw_text(r, f.small,
              "Se registra sola desde ON Suite: no hay que instalar nada mas.",
              info.x + 22, info.y + 104, kTextFaint);
    draw_text(r, f.small, "Elegi \"ON Webcam\" en OBS, Zoom, Teams o el navegador.",
              info.x + 22, info.y + 120, kTextFaint);
#else
    draw_value(r, f, "/dev/video10 (v4l2loopback)", info.x + 22, info.y + 36);
    draw_pill(r, f, "V4L2 LOOPBACK", info.x + 22, info.y + 66);
    draw_text(r, f.small,
              "Crea el dispositivo con: sudo modprobe v4l2loopback devices=1",
              info.x + 22, info.y + 104, kTextFaint);
    draw_text(r, f.small, "video_nr=10 card_label=\"ON Webcam\"",
              info.x + 22, info.y + 120, kTextFaint);
#endif
    draw_field(r, f, SDL_Rect{info.x + 640, info.y + 44, 130, 50}, "PUERTO",
               field_text(app.cfg, FieldCamPort), FieldCamPort, app.editing);
    draw_field(r, f, SDL_Rect{info.x + 784, info.y + 44, 110, 50}, "FPS",
               field_text(app.cfg, FieldCamFps), FieldCamFps, app.editing);

    SDL_Rect action{290, 308, 232, 52};
    draw_primary_button(r, f, action,
                        app.camera.running ? "Detener" : "Iniciar camara",
                        Action::ToggleCamera, app.camera.running);
    draw_status_dot(r, action.x + action.w + 24, action.y + 26, app.camera.running);
    draw_text(r, f.small, app.camera.running ? "activa" : "detenida",
              action.x + action.w + 38, action.y + 17,
              app.camera.running ? kAccent : kTextFaint);

    draw_log_card(r, f, SDL_Rect{290, 412, 872, 276});
}

// ---------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------
void draw_background(SDL_Renderer* r) {
    for (int y = 0; y < kWinH; ++y) {
        const double t = static_cast<double>(y) / kWinH;
        Color c = rgb(static_cast<int>(kBgTop.r + (kBgBottom.r - kBgTop.r) * t),
                      static_cast<int>(kBgTop.g + (kBgBottom.g - kBgTop.g) * t),
                      static_cast<int>(kBgTop.b + (kBgBottom.b - kBgTop.b) * t));
        use_color(r, c);
        SDL_RenderDrawLine(r, 0, y, kWinW, y);
    }
    // Soft accent glow behind the sidebar.
    for (int i = 0; i < 170; ++i) {
        const int alpha = static_cast<int>(24 * (1.0 - i / 170.0));
        fill_circle(r, 40, 120, 260 - i, rgb(43, 181, 105, alpha < 0 ? 0 : alpha));
    }
}

void draw_sidebar(App& app, SDL_Renderer* r) {
    const Fonts& f = app.fonts;
    SDL_Rect panel{12, 12, 258, kWinH - 24};
    draw_card(r, panel);

    fill_circle(r, 46, 52, 17, kAccent);
    draw_text(r, f.h2, "ON", 32, 41, rgb(8, 20, 14));
    draw_text(r, f.h2, "ON Suite", 74, 34, kText);
    draw_text(r, f.small, "HEVC sobre transporte ON", 74, 56, kTextFaint);

    const char* labels[3] = {"Emisor", "Receptor", "Camara virtual"};
    const Action actions[3] = {Action::NavSender, Action::NavReceiver, Action::NavCamera};
    int y = 132;
    for (int i = 0; i < 3; ++i) {
        draw_nav_item(r, f, SDL_Rect{24, y, 234, 44}, labels[i], app.page == i, actions[i]);
        y += 50;
    }

    draw_status_dot(r, 40, kWinH - 66, app.sender.running || app.receiver.running ||
                                          app.camera.running);
    draw_text(r, f.small,
              app.sender.running || app.receiver.running || app.camera.running
                  ? "servicios activos"
                  : "en reposo",
              56, kWinH - 74, kTextFaint);
    draw_text(r, f.small, "acento #2bb569", 32, kWinH - 44, kTextFaint);
}

void draw_titlebar(App& app, SDL_Renderer* r) {
    SDL_Rect bar{12, 12, kWinW - 24, 56};
    add_hit(bar, Action::None);

    SDL_Rect minimize{kWinW - 92, 28, 26, 26};
    SDL_Rect close{kWinW - 56, 28, 26, 26};
    fill_circle(r, minimize.x + 13, minimize.y + 13, 8, kGlassStrong);
    fill_circle(r, close.x + 13, close.y + 13, 8, rgb(226, 106, 106, 90));
    add_hit(minimize, Action::Minimize);
    add_hit(close, Action::Close);
}

void render(App& app) {
    SDL_Renderer* r = app.renderer;
    g_hits.clear();
    SDL_SetRenderDrawColor(r, kBgTop.r, kBgTop.g, kBgTop.b, 255);
    SDL_RenderClear(r);

    // The receiver is the source of truth for the live list (and for which one
    // it is currently showing).
    app.sources = sources_snapshot();
    bool any_active = false;
    for (const auto& source : app.sources) {
        if (source.active) {
            app.active_source = source.label;
            any_active = true;
        }
    }
    if (!any_active) app.active_source.clear();

    draw_background(r);
    draw_sidebar(app, r);

    if (app.page == 0) draw_sender_page(app, r);
    else if (app.page == 1) draw_receiver_page(app, r);
    else draw_camera_page(app, r);

    draw_titlebar(app, r);
    SDL_RenderPresent(r);
}

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------
void handle_event(App& app, const SDL_Event& event) {
    switch (event.type) {
        case SDL_QUIT:
            perform(app, Action::Close);
            break;
        case SDL_MOUSEMOTION: {
            app.mouse_x = event.motion.x;
            app.mouse_y = event.motion.y;
            if (app.dragging && app.window != nullptr) {
                int gx = 0, gy = 0;
                SDL_GetGlobalMouseState(&gx, &gy);
                SDL_SetWindowPosition(app.window, gx - app.drag_offset_x,
                                      gy - app.drag_offset_y);
            }
            break;
        }
        case SDL_MOUSEBUTTONDOWN: {
            if (event.button.button != SDL_BUTTON_LEFT) break;
            if (app.editing != FieldNone) perform(app, Action::CommitEdit);
            const Hit hit = hit_test(event.button.x, event.button.y);
            if (hit.action != Action::None) {
                perform(app, hit.action, hit.arg);
            } else if (event.button.y < 62) {
                app.dragging = true;
                app.drag_offset_x = event.button.x;
                app.drag_offset_y = event.button.y;
            }
            break;
        }
        case SDL_MOUSEBUTTONUP:
            app.dragging = false;
            break;
        case SDL_TEXTINPUT:
            if (app.editing != FieldNone && app.edit_buffer.size() < 32) {
                app.edit_buffer += event.text.text;
            }
            break;
        case SDL_KEYDOWN:
            if (app.editing != FieldNone) {
                if (event.key.keysym.sym == SDLK_BACKSPACE) {
                    if (!app.edit_buffer.empty()) app.edit_buffer.pop_back();
                } else if (event.key.keysym.sym == SDLK_RETURN ||
                           event.key.keysym.sym == SDLK_KP_ENTER) {
                    perform(app, Action::CommitEdit);
                } else if (event.key.keysym.sym == SDLK_ESCAPE) {
                    // Cancel editing: the previous value stays untouched.
                    app.editing = FieldNone;
                    app.edit_buffer.clear();
                    SDL_StopTextInput();
                }
                break;
            }
            if (event.key.keysym.sym == SDLK_ESCAPE) {
                app.dragging = false;
            } else if (event.key.keysym.sym == SDLK_F11) {
                const Uint32 flags = SDL_GetWindowFlags(app.window);
                SDL_SetWindowFullscreen(app.window,
                                        (flags & SDL_WINDOW_FULLSCREEN_DESKTOP)
                                            ? 0
                                            : SDL_WINDOW_FULLSCREEN_DESKTOP);
            }
            break;
        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// Fonts
// ---------------------------------------------------------------------------
TTF_Font* open_first_font(const std::vector<std::string>& candidates, int size,
                          int style) {
    for (const auto& path : candidates) {
        TTF_Font* font = TTF_OpenFont(path.c_str(), size);
        if (font == nullptr) continue;
        TTF_SetFontStyle(font, style);
        return font;
    }
    return nullptr;
}

bool load_fonts(Fonts& fonts) {
    const std::vector<std::string> regular = {
#ifdef _WIN32
        "C:/Windows/Fonts/segoeui.ttf",
        "C:/Windows/Fonts/segoeuisl.ttf",
        "C:/Windows/Fonts/arial.ttf",
#elif defined(__APPLE__)
        "/Library/Fonts/Arial.ttf",
        "/System/Library/Fonts/Supplemental/Arial.ttf",
#else
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
#endif
    };
    const std::vector<std::string> semibold = {
#ifdef _WIN32
        "C:/Windows/Fonts/seguisb.ttf",
        "C:/Windows/Fonts/segoeuib.ttf",
        "C:/Windows/Fonts/arialbd.ttf",
#elif defined(__APPLE__)
        "/Library/Fonts/Arial Bold.ttf",
        "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
#else
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
#endif
    };

    fonts.h1 = open_first_font(semibold, 28, TTF_STYLE_NORMAL);
    fonts.h2 = open_first_font(semibold, 17, TTF_STYLE_NORMAL);
    fonts.body = open_first_font(regular, 15, TTF_STYLE_NORMAL);
    fonts.small = open_first_font(regular, 13, TTF_STYLE_NORMAL);
    if (fonts.h1 == nullptr) fonts.h1 = open_first_font(regular, 28, TTF_STYLE_BOLD);
    if (fonts.h2 == nullptr) fonts.h2 = open_first_font(regular, 17, TTF_STYLE_BOLD);
    return fonts.h1 != nullptr && fonts.body != nullptr && fonts.small != nullptr;
}

void apply_window_effects(SDL_Window* window) {
#ifdef _WIN32
    // Windows 11 rounds borderless windows only when asked to.
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(window, &info) && info.subsystem == SDL_SYSWM_WINDOWS) {
        const HWND hwnd = info.info.win.window;
        const DWORD dark = 1;
        const int corner = 2;  // DWMWCP_ROUND
        const DWORD preference = 33;  // DWMWA_WINDOW_CORNER_PREFERENCE
        const DWORD immersive_dark = 20;  // DWMWA_USE_IMMERSIVE_DARK_MODE
        typedef HRESULT(WINAPI * PFN_SET)(HWND, DWORD, LPCVOID, DWORD);
        HMODULE dwm = LoadLibraryA("dwmapi.dll");
        if (dwm != nullptr) {
            auto set_attr = reinterpret_cast<PFN_SET>(
                reinterpret_cast<void*>(GetProcAddress(dwm, "DwmSetWindowAttribute")));
            if (set_attr != nullptr) {
                set_attr(hwnd, immersive_dark, &dark, sizeof(dark));
                set_attr(hwnd, preference, &corner, sizeof(corner));
            }
        }
    }
#else
    (void)window;
#endif
}

int run_app() {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) return 1;
    if (TTF_Init() != 0) {
        SDL_Quit();
        return 1;
    }

    App app;
    if (!load_fonts(app.fonts)) {
        TTF_Quit();
        SDL_Quit();
        return 1;
    }

    app.window = SDL_CreateWindow("ON Suite", SDL_WINDOWPOS_CENTERED,
                                  SDL_WINDOWPOS_CENTERED, kWinW, kWinH,
                                  SDL_WINDOW_BORDERLESS | SDL_WINDOW_SHOWN);
    if (app.window == nullptr) {
        TTF_Quit();
        SDL_Quit();
        return 1;
    }
    app.renderer = SDL_CreateRenderer(app.window, -1, SDL_RENDERER_ACCELERATED |
                                                          SDL_RENDERER_PRESENTVSYNC);
    if (app.renderer == nullptr) {
        app.renderer = SDL_CreateRenderer(app.window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (app.renderer == nullptr) {
        SDL_DestroyWindow(app.window);
        TTF_Quit();
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
    apply_window_effects(app.window);

    log_line("[suite] ON Suite listo - todo se ejecuta sin ventanas de consola");

    while (app.running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) handle_event(app, event);
        if (!app.running) break;
        render(app);
        SDL_Delay(16);
    }

    stop_process(app.sender);
    stop_process(app.receiver);
    stop_process(app.camera);

    if (app.fonts.h1) TTF_CloseFont(app.fonts.h1);
    if (app.fonts.h2) TTF_CloseFont(app.fonts.h2);
    if (app.fonts.body) TTF_CloseFont(app.fonts.body);
    if (app.fonts.small) TTF_CloseFont(app.fonts.small);
    if (app.renderer) SDL_DestroyRenderer(app.renderer);
    if (app.window) SDL_DestroyWindow(app.window);
    TTF_Quit();
    SDL_Quit();
    return 0;
}

}  // namespace

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return run_app(); }
#else
int main(int, char**) { return run_app(); }
#endif
