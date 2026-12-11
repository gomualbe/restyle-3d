// FabStyle launcher: first-run wizard (dump import, patch choice, build progress) and game start.
// Dev runs pass --python, --toolchain, --sdk and --data; a packaged build finds python/, toolchain/
// and sdk/ next to the exe.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>  // WIN32 build: SDL supplies WinMain and passes UTF-8 argv

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "imgui.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"

#include "game/input.hpp"
#include "launcher/commands.hpp"
#include "launcher/game_log.hpp"
#include "launcher/process.hpp"
#include "platform/utf8path.hpp"
#include "launcher/wizard.hpp"
#include "platform/config.hpp"
#include "platform/paths.hpp"
#include "ui/settings_ui.hpp"

namespace fab {
namespace {

enum class UiAction {
    None,
    PickDump,
    PickPatchFile,
    PickPatchFolder,
    ChooseDownload,
    ChooseFrom,
    ChooseJapanese,
    Cancel,
    Play,
    OpenSettings,
    OpenAbout,
    Quit,
    Back
};

struct DialogResult {
    UiAction action;
    std::string path;
};

std::mutex g_dialog_mu;
std::vector<DialogResult> g_dialog_results;

void on_dialog_result(void* userdata, const char* const* filelist, int filter) {
    (void)filter;
    if (filelist == nullptr || filelist[0] == nullptr) return;
    const UiAction action = static_cast<UiAction>(reinterpret_cast<std::uintptr_t>(userdata));
    std::lock_guard<std::mutex> lock(g_dialog_mu);
    g_dialog_results.push_back(DialogResult{action, filelist[0]});
}

void* dialog_userdata(UiAction a) { return reinterpret_cast<void*>(static_cast<std::uintptr_t>(a)); }

struct App {
    LauncherPaths paths;
    std::filesystem::path config_file;
    std::filesystem::path notices_dir;
    InputMapper mapper;
    SettingsContext settings;
    bool settings_open = false;
    SettingsTab settings_tab = SettingsTab::Video;
    bool quit = false;
    SDL_Window* win = nullptr;
    std::unique_ptr<Wizard> wiz;      // owns the one Config (wiz->config())
    std::unique_ptr<ProcessRunner> proc;
    bool proc_is_game = false;
    bool proc_cancelled = false;      // cancel requested; its exit must not reach the wizard
    Command queued;                   // started once the previous child is gone
    GameLog game_log;                 // <data>/logs/game.log while the game runs
};

std::optional<std::string> arg_value(int argc, char** argv, const char* name) {
    for (int i = 1; i < argc; ++i) {
        if (argv[i] && std::strcmp(argv[i], name) == 0) {
            if (i + 1 < argc) return std::string(argv[i + 1]);
            return std::nullopt;
        }
    }
    return std::nullopt;
}

// The exe is a GUI app: startup errors must be visible, not only on stderr.
void show_startup_error(const std::string& message) {
    std::fprintf(stderr, "error: %s\n", message.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "FabStyle", message.c_str(), nullptr);
}

// Yes/No before the 338 MB download starts: the user consents first (spec: "chiede consenso").
bool confirm_download(SDL_Window* win) {
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Yes"},
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "No"},
    };
    const SDL_MessageBoxData data = {
        SDL_MESSAGEBOX_INFORMATION, win, "FabStyle",
        "Download the 338 MB English patch from the author's GitHub release (github.com)?",
        2, buttons, nullptr};
    int button = -1;
    if (!SDL_ShowMessageBox(&data, &button)) return false;
    return button == 1;
}

void start_command(App& app, const Command& c) {
    if (c.kind == CommandKind::None) return;
    if (app.proc && app.proc->running()) { app.queued = c; return; }
    for (Command cmd = c; cmd.kind != CommandKind::None;) {
        const std::vector<std::string> argv = command_argv(cmd, app.paths);
        app.wiz->reset_progress();  // no stale title/bytes from the previous step
        app.proc = std::make_unique<ProcessRunner>();
        app.proc_is_game = (cmd.kind == CommandKind::Launch);
        app.proc_cancelled = false;
        if (app.proc->start(argv)) {
            if (app.proc_is_game) {
                app.game_log.open(app.paths.data / "logs" / "game.log",
                                  "=== FabStyle game launch: " + path_to_utf8(cmd.path) + " ===");
                if (app.win) SDL_MinimizeWindow(app.win);
            }
            return;
        }
        app.proc.reset();
        app.proc_is_game = false;
        cmd = (cmd.kind == CommandKind::Launch)
                  ? app.wiz->on_game_exited(127, app.wiz->config())
                  : app.wiz->on_process_exited(127);
    }
}

void start_queued(App& app) {
    if (app.proc || app.queued.kind == CommandKind::None) return;
    const Command q = app.queued;
    app.queued = Command{};
    start_command(app, q);
}

void pump_process(App& app) {
    if (!app.proc) { start_queued(app); return; }
    int code = 0;
    const bool exited = app.proc->try_wait(code);
    for (const std::string& line : app.proc->read_lines()) {
        if (app.proc_cancelled) break;  // output of a cancelled child is discarded
        if (app.proc_is_game) {
            app.game_log.append(line);
            continue;
        }
        Progress p;
        if (parse_progress_line(line, p)) app.wiz->on_progress(p);
    }
    if (!exited) return;
    const bool was_game = app.proc_is_game;
    const bool cancelled = app.proc_cancelled;
    app.proc.reset();
    app.proc_is_game = false;
    app.proc_cancelled = false;
    if (cancelled) { start_queued(app); return; }  // the wizard already moved on

    Command next{};
    if (was_game) {
        app.game_log.append("=== game exited with code " + std::to_string(code) + " ===");
        app.game_log.close();
        if (app.win) SDL_RestoreWindow(app.win);
        Config fresh;
        if (load_config(app.config_file, fresh)) {
            app.wiz->set_config(fresh);
            app.mapper.set_bindings(app.wiz->config().input);  // keep bindings in step with the file
        }
        next = app.wiz->on_game_exited(code, app.wiz->config());
    } else {
        next = app.wiz->on_process_exited(code);
    }
    start_command(app, next);
    start_queued(app);
}

void handle_action(App& app, UiAction a) {
    switch (a) {
        case UiAction::PickDump: {
            static const SDL_DialogFileFilter f[] = {{"Game dumps", "3ds;cci;cia"}};
            SDL_ShowOpenFileDialog(on_dialog_result, dialog_userdata(a), app.win, f, 1, nullptr, false);
        } break;
        case UiAction::ChooseFrom:
        case UiAction::PickPatchFile: {
            static const SDL_DialogFileFilter f[] = {{"Patch zip", "zip"}};
            SDL_ShowOpenFileDialog(on_dialog_result, dialog_userdata(UiAction::PickPatchFile),
                                   app.win, f, 1, nullptr, false);
        } break;
        case UiAction::PickPatchFolder:
            SDL_ShowOpenFolderDialog(on_dialog_result, dialog_userdata(a), app.win, nullptr, false);
            break;
        case UiAction::ChooseDownload:
            if (confirm_download(app.win))
                start_command(app, app.wiz->on_patch_choice(PatchChoice{PatchKind::Download, {}}));
            break;
        case UiAction::ChooseJapanese:
            start_command(app, app.wiz->on_patch_choice(PatchChoice{PatchKind::Japanese, {}}));
            break;
        case UiAction::Cancel:
            if (app.proc && app.proc->running()) {
                app.proc_cancelled = true;
                app.proc->stop();  // closes the child's stdin; the job is killed after the grace period
            }
            app.wiz->on_cancel();
            break;
        case UiAction::Play: start_command(app, app.wiz->on_play()); break;
        case UiAction::OpenSettings: app.settings_open = true; app.settings_tab = SettingsTab::Video; break;
        case UiAction::OpenAbout: app.settings_open = true; app.settings_tab = SettingsTab::About; break;
        case UiAction::Quit: app.quit = true; break;
        case UiAction::Back: start_command(app, app.wiz->start()); break;
        case UiAction::None: break;
    }
}

void dispatch_dialog_results(App& app) {
    std::vector<DialogResult> results;
    {
        std::lock_guard<std::mutex> lock(g_dialog_mu);
        results = std::move(g_dialog_results);
        g_dialog_results.clear();
    }
    for (const DialogResult& r : results) {
        if (r.action == UiAction::PickDump) {
            start_command(app, app.wiz->on_dump_chosen(path_from_utf8(r.path)));
        } else if (r.action == UiAction::PickPatchFile || r.action == UiAction::PickPatchFolder) {
            start_command(app, app.wiz->on_patch_choice(PatchChoice{PatchKind::From, path_from_utf8(r.path)}));
        }
    }
}

UiAction draw_need_dump(const Wizard& w) {
    UiAction act = UiAction::None;
    if (w.busy()) {
        ImGui::TextUnformatted(w.progress().message.c_str());
        ImGui::ProgressBar(static_cast<float>(w.progress().progress));
        return UiAction::None;
    }
    ImGui::TextWrapped(
        "Choose your game dump (.3ds, .cci or .cia). Import copies the game assets into your data folder.");
    if (ImGui::Button("Choose dump...")) act = UiAction::PickDump;
    const std::string& err = w.error();
    if (!err.empty()) ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", err.c_str());
    return act;
}

UiAction draw_choose_patch(const Wizard& w) {
    UiAction act = UiAction::None;
    if (w.busy()) {
        ImGui::TextUnformatted("Working...");
        return UiAction::None;
    }
    ImGui::TextWrapped("The game needs an English patch to show English text. Choose how to get it:");

    // Option 1: download the official English patch. Source and size are shown before the button.
    ImGui::TextWrapped("Source: English translation by No-Check9467, GitHub release "
                       "\xE2\x80\x94 https://github.com/No-Check9467/FabStyle-English");
    ImGui::TextWrapped("Size: 338 MB.");
    if (ImGui::Button("Download English patch")) act = UiAction::ChooseDownload;

    // Option 2: a patch the user already has.
    ImGui::Spacing();
    if (ImGui::Button("Use a local zip...")) act = UiAction::ChooseFrom;
    ImGui::SameLine();
    if (ImGui::Button("Use an extracted folder...")) act = UiAction::PickPatchFolder;
    ImGui::TextWrapped("Pick a patch .zip you already have, or an extracted folder.");

    // Option 3: skip patching entirely.
    ImGui::Spacing();
    if (ImGui::Button("Play in Japanese")) act = UiAction::ChooseJapanese;
    ImGui::TextWrapped("No patch needed.");

    if (!w.error().empty()) {
        ImGui::Separator();
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", w.error().c_str());
    }
    return act;
}

UiAction draw_progress(const Wizard& w) {
    const Progress& p = w.progress();
    UiAction act = UiAction::None;

    const std::string title = progress_title(w.active_command());
    ImGui::TextUnformatted(title.c_str());
    if (!p.message.empty()) ImGui::TextWrapped("%s", p.message.c_str());

    float frac = static_cast<float>(p.progress);
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    ImGui::ProgressBar(frac, ImVec2(-1.0f, 0.0f), nullptr);

    if (p.total > 0 && p.bytes >= 0) {
        ImGui::Text("%.1f MB of %.1f MB", static_cast<double>(p.bytes) / 1048576.0,
                    static_cast<double>(p.total) / 1048576.0);
    }

    const std::string log = path_to_utf8(w.log_path());
    ImGui::TextDisabled("Log: %s", log.c_str());

    if (ImGui::Button("Cancel")) act = UiAction::Cancel;
    return act;
}

UiAction draw_home() {
    UiAction act = UiAction::None;
    ImGui::TextUnformatted("FabStyle");
    ImGui::Spacing();
    if (ImGui::Button("Play", ImVec2(200.0f, 0.0f))) act = UiAction::Play;
    ImGui::Spacing();
    if (ImGui::Button("Settings", ImVec2(200.0f, 0.0f))) act = UiAction::OpenSettings;
    ImGui::Spacing();
    if (ImGui::Button("About", ImVec2(200.0f, 0.0f))) act = UiAction::OpenAbout;
    ImGui::Spacing();
    if (ImGui::Button("Quit", ImVec2(200.0f, 0.0f))) act = UiAction::Quit;
    return act;
}

UiAction draw_error(const Wizard& w) {
    UiAction act = UiAction::None;
    ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", w.error().c_str());
    ImGui::Spacing();
    const std::string log = path_to_utf8(w.log_path());
    ImGui::TextDisabled("Log: %s", log.c_str());
    if (ImGui::Button("Retry")) act = UiAction::Back;
    ImGui::SameLine();
    if (ImGui::Button("Quit")) act = UiAction::Quit;
    return act;
}

UiAction draw_screen(App& app) {
    if (!app.wiz) return UiAction::None;
    if (app.wiz->busy() && app.wiz->state() != LauncherState::Running) return draw_progress(*app.wiz);
    switch (app.wiz->state()) {
        case LauncherState::NeedDump:    return draw_need_dump(*app.wiz);
        case LauncherState::ChoosePatch: return draw_choose_patch(*app.wiz);
        case LauncherState::Building:    return draw_progress(*app.wiz);
        case LauncherState::Ready:       return draw_home();
        case LauncherState::Running:     return UiAction::None;
        case LauncherState::Error:       return draw_error(*app.wiz);
    }
    return UiAction::None;
}

}  // namespace
}  // namespace fab

int main(int argc, char** argv) {
    namespace fs = std::filesystem;

    // SDL passes UTF-8 argv here (SDL_main), so u8path-style conversion is correct for flags.
    const char* base = SDL_GetBasePath();
    const fs::path exe_dir = base ? fab::path_from_utf8(base) : fs::current_path();
    auto path_arg = [&](const char* flag, const fs::path& fallback) {
        const auto v = fab::arg_value(argc, argv, flag);
        return v ? fab::path_from_utf8(*v) : fallback;
    };

    const auto data_arg = fab::arg_value(argc, argv, "--data");
    const fab::DataDirs dirs = data_arg ? fab::data_dirs_for_root(fab::path_from_utf8(*data_arg))
                                        : fab::resolve_data_dirs(exe_dir);
    fab::Config cfg;
    if (!fab::load_config(dirs.config_file, cfg)) {
        fab::show_startup_error("cannot read " + fab::path_to_utf8(dirs.config_file));
        return 1;
    }

    auto app = std::make_unique<fab::App>();
    app->paths.python = path_arg("--python", exe_dir / "python" / "python.exe");
    app->paths.toolchain = path_arg("--toolchain", exe_dir / "toolchain");
    app->paths.sdk = path_arg("--sdk", exe_dir / "sdk");
    app->paths.data = dirs.root;
    app->config_file = dirs.config_file;
    app->notices_dir = exe_dir;
    app->wiz = std::make_unique<fab::Wizard>(cfg, dirs);

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        fab::show_startup_error(std::string("SDL_Init failed: ") + SDL_GetError());
        return 1;
    }
    SDL_Window* win = SDL_CreateWindow("FabStyle", 640, 480, SDL_WINDOW_RESIZABLE);
    SDL_Renderer* ren = win ? SDL_CreateRenderer(win, nullptr) : nullptr;
    if (!ren) {
        fab::show_startup_error(std::string("window/renderer: ") + SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(ren, 1);
    app->win = win;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplSDL3_InitForSDLRenderer(win, ren);
    ImGui_ImplSDLRenderer3_Init(ren);

    // Settings edits the wizard's Config in place, so a save can never write a stale copy.
    app->mapper.set_bindings(app->wiz->config().input);
    app->settings.cfg = &app->wiz->config();
    app->settings.input = &app->mapper;
    app->settings.in_game = false;
    app->settings.caps.rendering = true;
    app->settings.config_file = app->config_file;
    app->settings.notices_dir = app->notices_dir;

    fab::start_command(*app, app->wiz->start());

    while (!app->quit) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT) app->quit = true;
            fab::feed_mapper_event(app->mapper, e);
        }

        fab::pump_process(*app);
        fab::dispatch_dialog_results(*app);

        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("FabStyle Launcher", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings);
        const fab::UiAction action = fab::draw_screen(*app);
        ImGui::End();

        if (app->settings_open) {
            app->settings.tab = app->settings_tab;
            const fab::SettingsResult r = fab::draw_settings(app->settings);
            app->settings_tab = app->settings.tab;
            if (r == fab::SettingsResult::Closed || r == fab::SettingsResult::RestartRequired) {
                app->settings_open = false;
                // The language may have changed: re-check the patch and cache for the variant now set.
                if (app->wiz->state() == fab::LauncherState::Ready && !app->wiz->busy())
                    fab::start_command(*app, app->wiz->start());
            }
        }

        fab::handle_action(*app, action);

        ImGui::Render();
        SDL_SetRenderDrawColor(ren, 0x20, 0x20, 0x20, 0xFF);
        SDL_RenderClear(ren);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), ren);
        SDL_RenderPresent(ren);
    }

    // Quit: the runner's destructor terminates the job (build, download, or game) before we exit.
    app->queued = fab::Command{};
    app->proc.reset();
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
