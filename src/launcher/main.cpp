// FabStyle launcher: first-run wizard (dump, language, setup progress) and game start with Zakuro.
// Dev runs pass --python, --zakuro and --data; a packaged build finds python/ and zakuro/ next to
// the exe.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>  // WIN32 build: SDL supplies WinMain and passes UTF-8 argv

#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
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
#include "launcher/zakuro_settings.hpp"
#include "launcher/process.hpp"
#include "launcher/theme.hpp"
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
    ConfirmLanguage,
    Cancel,
    Play,
    OpenSettings,
    OpenAbout,
    Quit,
    Back,
    InstallCompiler,
    CheckCompiler,
    SkipMovies
};

// macOS: "xcode-select -p" fails until Apple's compiler tools are installed. Linux: 3dsrecomp uses
// the system's cc, gcc or clang. On Windows the shipped compiler is always there.
bool compiler_tools_present() {
#ifdef __APPLE__
    return std::system("xcode-select -p >/dev/null 2>&1") == 0;
#elif !defined(_WIN32)
    return std::system("command -v cc >/dev/null 2>&1 || command -v gcc >/dev/null 2>&1 || "
                       "command -v clang >/dev/null 2>&1") == 0;
#else
    return true;
#endif
}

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
    GameVariant language = GameVariant::En;  // the one picked in the language list
    Fonts fonts;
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

void start_command(App& app, const Command& c) {
    if (c.kind == CommandKind::None) return;
    if (app.proc && app.proc->running()) { app.queued = c; return; }
    for (Command cmd = c; cmd.kind != CommandKind::None;) {
        const std::vector<std::string> argv = command_argv(cmd, app.paths);
        app.wiz->reset_progress();  // no stale title/bytes from the previous step
        app.proc = std::make_unique<ProcessRunner>();
        app.proc_is_game = (cmd.kind == CommandKind::Launch);
        app.proc_cancelled = false;
        // A failed write only leaves Zakuro's previous settings.
        if (app.proc_is_game) write_zakuro_settings(app.paths.data, app.wiz->config());
        bool started = false;
        if (app.proc_is_game) {
            std::vector<std::string> game_argv = argv;
#ifdef _WIN32
            // Not built here (skipped or failed): code the player recompiled in their own Zakuro.
            wchar_t old[32768];
            const DWORD n = GetEnvironmentVariableW(L"APPDATA", old, 32768);
            const bool has_recomp = std::find(argv.begin(), argv.end(), "--recompiled") != argv.end();
            if (!has_recomp && n > 0 && n < 32768) {
                const std::filesystem::path recomp = std::filesystem::path(old) / "3dsrecomp";
                std::error_code ec;
                if (std::filesystem::exists(recomp / "0004000000071D00.dll", ec)) {
                    game_argv.push_back("--recompiled");
                    game_argv.push_back(path_to_utf8(recomp));
                }
            }
#endif
            // Zakuro reads its settings.toml from the user folder: point it at our own folder for
            // this child only, so the player's own Zakuro settings stay untouched.
            started = app.proc->start(game_argv, {}, {zakuro_env(app.paths.data)});
        } else if (cmd.kind == CommandKind::Recompile) {
            app.game_log.open(app.paths.data / "logs" / "recompile.log",
                              "=== 3dsrecomp build: " + path_to_utf8(cmd.path) + " ===");
#ifdef _WIN32
            // 3dsrecomp finds its C compiler in PATH: put the shipped llvm-mingw first for this child.
            const wchar_t* old_path = _wgetenv(L"PATH");
            std::string path = path_to_utf8(app.paths.cc_bin);
            if (old_path && *old_path) path += ";" + path_to_utf8(std::filesystem::path(old_path));
            started = app.proc->start(argv, {}, {{"PATH", path}});
#else
            started = app.proc->start(argv);  // the system's compiler (macOS: Apple's Command Line Tools)
#endif
        } else {
            started = app.proc->start(argv);
        }
        if (started) {
            if (app.proc_is_game) {
                app.game_log.open(app.paths.data / "logs" / "game.log",
                                  "=== Zakuro launch: " + path_to_utf8(cmd.path) + " ===");
                if (app.win) SDL_MinimizeWindow(app.win);
            }
            return;
        }
        app.proc.reset();
        app.proc_is_game = false;
        cmd = (cmd.kind == CommandKind::Launch)
                  ? app.wiz->on_game_exited(127)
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
        if (app.wiz->active_command() == CommandKind::Recompile) {
            app.game_log.append(line);
            if (!parse_recompile_line(line, p)) continue;
            if (p.progress < 0.0) p.progress = app.wiz->progress().progress;  // plain message: keep the bar
            app.wiz->on_progress(p);
            continue;
        }
        if (parse_progress_line(line, p)) app.wiz->on_progress(p);
    }
    if (!exited) return;
    const bool was_game = app.proc_is_game;
    const bool cancelled = app.proc_cancelled;
    app.proc.reset();
    app.proc_is_game = false;
    app.proc_cancelled = false;
    if (app.game_log.is_open() && !was_game) {
        app.game_log.append("=== 3dsrecomp exited with code " + std::to_string(code) + " ===");
        app.game_log.close();
    }
    if (cancelled) { start_queued(app); return; }  // the wizard already moved on

    Command next{};
    if (was_game) {
        app.game_log.append("=== game exited with code " + std::to_string(code) + " ===");
        app.game_log.close();
        if (app.win) SDL_RestoreWindow(app.win);
        next = app.wiz->on_game_exited(code);
    } else {
        next = app.wiz->on_process_exited(code);
    }
    start_command(app, next);
    start_queued(app);
}

void handle_action(App& app, UiAction a) {
    switch (a) {
        case UiAction::PickDump: {
            static const SDL_DialogFileFilter f[] = {{"Game dumps", "3ds;cci"}};
            SDL_ShowOpenFileDialog(on_dialog_result, dialog_userdata(a), app.win, f, 1, nullptr, false);
        } break;
        case UiAction::ConfirmLanguage:
            start_command(app, app.wiz->on_language_choice(app.language));
            break;
        case UiAction::Cancel:
            if (app.proc && app.proc->running()) {
                app.proc_cancelled = true;
                app.proc->stop();  // closes the child's stdin; the job is killed after the grace period
            }
            if (app.wiz->active_command() == CommandKind::Recompile) app.wiz->on_skip_recompile();
            else app.wiz->on_cancel();
            break;
        case UiAction::Play: start_command(app, app.wiz->on_play()); break;
        case UiAction::OpenSettings: app.settings_open = true; app.settings_tab = SettingsTab::Video; break;
        case UiAction::OpenAbout: app.settings_open = true; app.settings_tab = SettingsTab::About; break;
        case UiAction::Quit: app.quit = true; break;
        case UiAction::Back: start_command(app, app.wiz->start()); break;
        case UiAction::InstallCompiler:
#ifdef __APPLE__
            // Opens Apple's own installer window; we don't wait for it.
            std::system("xcode-select --install >/dev/null 2>&1 &");
#endif
            break;
        case UiAction::CheckCompiler:
            app.wiz->set_compiler_available(compiler_tools_present());
            start_command(app, app.wiz->start());
            break;
        case UiAction::SkipMovies:
            app.wiz->on_skip_recompile();
            break;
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
        }
    }
}

// Screens (written by qwen4-35b-a3b; card end and centered title fixed by hand).
constexpr float kCardWidth = 560.0f;

void header(const Fonts& f, int step) {
    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    ImGui::PushFont(f.title, 30.0f);
    const float title_w = ImGui::CalcTextSize("FabStyle").x;
    ImGui::PopFont();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - title_w) * 0.5f);
    draw_title(f, "FabStyle");
    draw_steps(step);
    ImGui::Spacing();
}

void error_text(const std::string& e) {
    if (e.empty()) return;
    ImGui::PushStyleColor(ImGuiCol_Text, col_error());
    ImGui::TextWrapped("%s", e.c_str());
    ImGui::PopStyleColor();
}

void dim_wrapped(const char* t) {
    ImGui::PushStyleColor(ImGuiCol_Text, col_dim());
    ImGui::TextWrapped("%s", t);
    ImGui::PopStyleColor();
}

UiAction draw_need_dump(const Wizard& w, const Fonts& f) {
    header(f, 1);

    UiAction act = UiAction::None;
    if (begin_card("dump", kCardWidth)) {
        draw_title(f, "Welcome");
        ImGui::TextWrapped(
            "Choose your own decrypted FabStyle dump (Japan, CTR-P-AFVJ) as a .3ds or .cci file. "
            "It stays where it is: nothing is copied.");

        if (big_button("Choose dump...", -FLT_MIN)) act = UiAction::PickDump;

        error_text(w.error());
    }
    end_card();
    return act;
}

// One entry per GameVariant, in the enum's order.
struct LanguageText {
    const char* about;
    const char* confirm;
    const char* installed;
};
constexpr LanguageText kLanguages[] = {
    {"The game's text in English, made from your own dump. Included, no download.", "Continue in English",
     "English translation installed. Runs with the Zakuro emulator."},
    {"Die Texte des Spiels auf Deutsch, aus deiner eigenen Kopie erstellt. Enthalten, kein Download.",
     "Auf Deutsch weiter", "Deutsche Übersetzung installiert. Läuft mit dem Emulator Zakuro."},
    {"Los textos del juego en español, creados a partir de tu copia. Incluidos, sin descargas.",
     "Continuar en español", "Traducción al español instalada. Usa el emulador Zakuro."},
    {"Les textes du jeu en français, créés à partir de ta copie. Inclus, rien à télécharger.",
     "Continuer en français", "Traduction française installée. Utilise l'émulateur Zakuro."},
    {"I testi del gioco in italiano, creati dalla tua copia. Inclusi, niente da scaricare.", "Continua in italiano",
     "Traduzione italiana installata. Usa l'emulatore Zakuro."},
    {"Os textos do jogo em português, criados a partir da sua cópia. Incluídos, sem downloads.",
     "Continuar em português", "Tradução para o português instalada. Usa o emulador Zakuro."},
    {"The original game, as it is.", "Continue in Japanese", "Japanese original. Runs with the Zakuro emulator."},
};
static_assert(IM_ARRAYSIZE(kLanguages) == kVariantCount);

UiAction draw_choose_language(const Wizard& w, const Fonts& f, GameVariant& language) {
    header(f, 2);

    UiAction act = UiAction::None;
    if (begin_card("lang", kCardWidth)) {
        draw_title(f, "Language");

        if (!w.rom().empty()) dim_wrapped(("Dump: " + path_to_utf8(w.rom())).c_str());

        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##language", variant_entry(language).name)) {
            for (int i = 0; i < kVariantCount; ++i) {
                const bool selected = i == static_cast<int>(language);
                if (ImGui::Selectable(kVariantNames[i].name, selected)) language = static_cast<GameVariant>(i);
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }

        const LanguageText& text = kLanguages[static_cast<int>(language)];
        dim_wrapped(text.about);
        if (big_button(text.confirm, -FLT_MIN)) act = UiAction::ConfirmLanguage;

        error_text(w.error());
    }
    end_card();
    return act;
}

UiAction draw_progress(const Wizard& w, const Fonts& f) {
    header(f, 2);

    UiAction act = UiAction::None;
    if (begin_card("prog", kCardWidth)) {
        draw_title(f, progress_title(w.active_command()).c_str());

        const Progress p = w.progress();
        if (!p.message.empty()) ImGui::TextWrapped("%s", p.message.c_str());

        float frac = static_cast<float>(p.progress);
        if (frac < 0.0f) frac = 0.0f;
        if (frac > 1.0f) frac = 1.0f;

        char overlay[96];
        if (p.total > 0 && p.bytes >= 0) {
            std::snprintf(overlay, sizeof(overlay), "%.1f MB of %.1f MB (%d%%)",
                          static_cast<double>(p.bytes) / 1048576.0,
                          static_cast<double>(p.total) / 1048576.0,
                          static_cast<int>(frac * 100.0 + 0.5));
        } else {
            std::snprintf(overlay, sizeof(overlay), "%d%%",
                          static_cast<int>(frac * 100.0 + 0.5));
        }

        progress_bar(frac, overlay);

        if (!w.log_path().empty()) dim_wrapped(("Log: " + path_to_utf8(w.log_path())).c_str());

        const bool recompiling = w.active_command() == CommandKind::Recompile;
        if (recompiling) dim_wrapped("You can skip this: the game runs anyway, with slower movies. "
                                     "FabStyle asks again next time.");
        if (soft_button(recompiling ? "Skip" : "Cancel", -FLT_MIN)) act = UiAction::Cancel;
    }
    end_card();
    return act;
}

UiAction draw_home(const Wizard& w, const Fonts& f) {
    header(f, 3);

    UiAction act = UiAction::None;
    if (begin_card("home", kCardWidth)) {
        draw_title(f, "Ready to play");

        const GameVariant variant = const_cast<Wizard&>(w).config().game.variant;
        dim_wrapped(kLanguages[static_cast<int>(variant)].installed);

        if (big_button("Play", -FLT_MIN)) act = UiAction::Play;

        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float row_w = (ImGui::GetContentRegionAvail().x - 2.0f * spacing) / 3.0f;

        if (soft_button("Settings", row_w)) act = UiAction::OpenSettings;
        ImGui::SameLine();
        if (soft_button("About", row_w)) act = UiAction::OpenAbout;
        ImGui::SameLine();
        if (soft_button("Quit", row_w)) act = UiAction::Quit;
    }
    end_card();
    return act;
}

UiAction draw_running(const Fonts& f) {
    header(f, 3);

    if (begin_card("run", kCardWidth)) {
        draw_title(f, "Playing");
        dim_wrapped("FabStyle is running in Zakuro. Close the game window to come back here.");
    }
    end_card();
    return UiAction::None;
}

UiAction draw_error(const Wizard& w, const Fonts& f) {
    header(f, 3);

    UiAction act = UiAction::None;
    if (begin_card("err", kCardWidth)) {
        draw_title(f, "Something went wrong");

        error_text(w.error());
        if (!w.log_path().empty()) dim_wrapped(("Log: " + path_to_utf8(w.log_path())).c_str());

        if (big_button("Back", -FLT_MIN)) act = UiAction::Back;
        if (soft_button("Quit", -FLT_MIN)) act = UiAction::Quit;
    }
    end_card();
    return act;
}

UiAction draw_need_compiler(const Fonts& f) {
    header(f, 3);

    UiAction act = UiAction::None;
    if (begin_card("cc", kCardWidth)) {
#ifdef __APPLE__
        draw_title(f, "Smooth movies need Apple's compiler tools");
        dim_wrapped("FabStyle builds the smooth movies once, on your Mac. That needs Apple's "
                    "free compiler tools. Install them, then press Check again. Or skip: the "
                    "game runs anyway, with slower movies.");
        if (big_button("Install compiler tools", -FLT_MIN)) act = UiAction::InstallCompiler;
#else
        draw_title(f, "Smooth movies need a C compiler");
        dim_wrapped("FabStyle builds the smooth movies once, on your computer. That needs gcc or clang: "
                    "install one with your package manager (Debian and Ubuntu: sudo apt install gcc), then "
                    "press Check again. Or skip: the game runs anyway, with slower movies.");
#endif
        if (soft_button("Check again", -FLT_MIN)) act = UiAction::CheckCompiler;
        if (soft_button("Skip", -FLT_MIN)) act = UiAction::SkipMovies;
    }
    end_card();
    return act;
}

UiAction draw_screen(App& app) {
    if (!app.wiz) return UiAction::None;
    if (app.wiz->busy() && app.wiz->state() != LauncherState::Running)
        return draw_progress(*app.wiz, app.fonts);
    switch (app.wiz->state()) {
        case LauncherState::NeedDump:    return draw_need_dump(*app.wiz, app.fonts);
        case LauncherState::ChooseLanguage: return draw_choose_language(*app.wiz, app.fonts, app.language);
        case LauncherState::Preparing:   return draw_progress(*app.wiz, app.fonts);
        case LauncherState::Ready:       return draw_home(*app.wiz, app.fonts);
        case LauncherState::Running:     return draw_running(app.fonts);
        case LauncherState::Error:       return draw_error(*app.wiz, app.fonts);
        case LauncherState::NeedCompiler: return draw_need_compiler(app.fonts);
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
#ifdef __APPLE__
    // exe_dir is FabStyle.app/Contents/Resources (SDL_GetBasePath inside a bundle).
    app->paths.python = path_arg("--python", exe_dir / "python" / "bin" / "python3");
    app->paths.zakuro = path_arg("--zakuro", exe_dir / "zakuro" / "Zakuro.app" / "Contents" / "MacOS" / "zakuro");
    app->paths.recomp = path_arg("--recomp", exe_dir / "recomp" / "3dsrecomp");
#elif defined(_WIN32)
    app->paths.python = path_arg("--python", exe_dir / "python" / "python.exe");
    app->paths.zakuro = path_arg("--zakuro", exe_dir / "zakuro" / "zakuro.exe");
    app->paths.recomp = path_arg("--recomp", exe_dir / "recomp" / "3dsrecomp.exe");
#else
    app->paths.python = path_arg("--python", exe_dir / "python" / "bin" / "python3");
    app->paths.zakuro = path_arg("--zakuro", exe_dir / "zakuro" / "zakuro");
    app->paths.recomp = path_arg("--recomp", exe_dir / "recomp" / "3dsrecomp");
#endif
    app->paths.data = dirs.root;
    app->paths.cc_bin = path_arg("--cc-bin", exe_dir / "recomp" / "llvm-mingw" / "bin");
    app->config_file = dirs.config_file;
    app->notices_dir = exe_dir;
    app->language = cfg.game.variant;
    app->wiz = std::make_unique<fab::Wizard>(cfg, dirs);
    {
        std::error_code ec;
        // Bump when zakuro.exe or 3dsrecomp.exe change: players rebuild once.
        if (fs::is_regular_file(app->paths.recomp, ec)) app->wiz->set_recomp_version("zakuro-0.2.33+3dsrecomp-d143f2c");
        app->wiz->set_compiler_available(fab::compiler_tools_present());
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        fab::show_startup_error(std::string("SDL_Init failed: ") + SDL_GetError());
        return 1;
    }
    SDL_Window* win = SDL_CreateWindow("FabStyle", 760, 680, SDL_WINDOW_RESIZABLE);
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
    fab::apply_theme(ImGui::GetStyle());
    app->fonts = fab::load_fonts(ImGui::GetIO(), exe_dir / "fonts" / "MPLUSRounded1c-Medium.ttf");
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
                // The language may have changed: set up the variant now chosen, without asking again.
                const fab::LauncherState s = app->wiz->state();
                if ((s == fab::LauncherState::Ready || s == fab::LauncherState::ChooseLanguage) && !app->wiz->busy())
                    fab::start_command(*app, app->wiz->on_language_changed());
            }
        }

        fab::handle_action(*app, action);

        ImGui::Render();
        SDL_SetRenderDrawColor(ren, 0x1E, 0x14, 0x24, 0xFF);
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
