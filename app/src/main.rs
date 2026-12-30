//! FabStyle: the launcher and the game in one window, on Zakuro's emulation.
#![cfg_attr(all(windows, not(debug_assertions)), windows_subsystem = "windows")]

mod data;
mod ini;
mod launcher;
mod menu;
mod prepare;
mod process;
mod setup;
mod text;

use std::path::{Path, PathBuf};

use ini::Ini;
use setup::Tools;
use zakuro::settings::{Filter, Screens, Settings};
use zakuro::ShellOptions;

/// The value after a flag, for runs from the source folder.
fn flag(name: &str) -> Option<PathBuf> {
    let mut args = std::env::args_os().skip(1);
    args.find(|arg| arg.to_str() == Some(name))?;
    args.next().map(PathBuf::from)
}

/// The older launchers kept these in config.ini and wrote them over Zakuro's at each start: brought over once.
fn bring_settings(config: &Ini, settings: &mut Settings) {
    match config.get("video", "layout") {
        Some("vertical") => settings.layout = Screens::Stacked,
        Some("side") => settings.layout = Screens::SideBySide,
        Some("large_small") => settings.layout = Screens::LargeTop,
        Some("top_only") => settings.layout = Screens::TopOnly,
        // a new player: what fills the window, which is wider than it's tall
        _ => settings.layout = Screens::SideBySide,
    }
    match config.get("video", "filter") {
        Some("nearest") => settings.filter = Filter::Pixels,
        Some("linear") => settings.filter = Filter::Smooth,
        _ => {}
    }
    if let Some(volume) = config.number("audio", "master") {
        settings.volume = (volume as f32 / 100.0).clamp(0.0, 1.0);
        settings.mute = volume <= 0.0;
    }
}

/// Another launcher chose the dump and set the game up: the language is the one it's set up in.
fn hand_over(data: &Path, rom: &Path, config: &mut Ini) {
    config.set("game", "rom", &rom.to_string_lossy());
    if let Some(language) = std::fs::read_to_string(data.join(data::PREPARED)).ok().as_deref().and_then(|done| done.split_whitespace().next()) {
        config.set("game", "variant", language);
    }
}

/// The setup RecompLauncher runs, with no window. Without a language the game stays in Japanese.
fn prepare_for_launcher(data: PathBuf, tools: Tools, config: &mut Ini) -> i32 {
    use std::io::Write;
    let args: Vec<_> = std::env::args_os().collect();
    // the player can tick more than one language: the last one counts
    let language = args.iter().rposition(|arg| arg == "--language").and_then(|at| args.get(at + 1)?.to_str()).unwrap_or("jp");
    let movies = args.iter().any(|arg| arg == "--movies");
    let mut say = |line: &str| {
        let mut out = std::io::stdout().lock();
        let _ = writeln!(out, "{line}").and_then(|()| out.flush());
    };
    let code = prepare::run(data.clone(), tools, config, &flag("--rom").unwrap_or_default(), language, movies, &mut say);
    if code == 0 {
        if let Err(error) = prepare::first_settings(&data::settings_file(&data), config) {
            eprintln!("FabStyle: the settings are not written, {error}");
        }
    }
    code
}

fn main() {
    // the checks run the game with no window, that's all Zakuro's own command line
    if std::env::args().any(|arg| arg == "--headless") {
        return zakuro::run(None);
    }
    let program = std::env::current_exe().ok().and_then(|exe| Some(exe.parent()?.to_owned())).unwrap_or_default();
    // inside a Mac app the rest is in Resources, next to the program's own folder
    let resources = if cfg!(target_os = "macos") { program.join("../Resources") } else { program.clone() };
    let data = flag("--data").unwrap_or_else(|| data::folder(&program));
    let font = flag("--font").unwrap_or_else(|| resources.join("fonts").join("MPLUSRounded1c-Medium.ttf"));
    let python = if cfg!(windows) { "python/python.exe" } else { "python/bin/python3" };
    let tools = Tools {
        python: flag("--python").unwrap_or_else(|| resources.join(python)),
        recomp: flag("--recomp").unwrap_or_else(|| resources.join("recomp").join(if cfg!(windows) { "3dsrecomp.exe" } else { "3dsrecomp" })),
        compiler: flag("--cc-bin").unwrap_or_else(|| resources.join(if cfg!(windows) { "recomp/llvm-mingw/bin" } else { "recomp/zig/cc" })),
    };
    let mut config = match Ini::load(&data.join("config.ini")) {
        Ok(config) => config,
        Err(error) => {
            eprintln!("FabStyle: config.ini can't be read, {error}");
            std::process::exit(1);
        }
    };

    if std::env::args().any(|arg| arg == "--prepare") {
        std::process::exit(prepare_for_launcher(data, tools, &mut config));
    }

    if let Some(rom) = flag("--rom") {
        hand_over(&data, &rom, &mut config);
    }

    let size = |key, usual: f64, least: f64| config.number("video", key).unwrap_or(usual).clamp(least, 16384.0);
    let mut start = ShellOptions {
        settings: data::settings_file(&data),
        size: (size("width", 1200.0, 320.0), size("height", 720.0, 240.0)),
        fullscreen: matches!(config.get("video", "window_mode"), Some("borderless" | "fullscreen")),
        ..ShellOptions::default()
    };
    if config.get("launcher", "settings").is_none() {
        let before = config.clone();
        start.first = Some(Box::new(move |settings: &mut Settings| bring_settings(&before, settings)));
        config.set("launcher", "settings", "1");
        // now and not at the end: Steam stops games without asking, and the old settings would come back
        if let Err(error) = config.save() {
            eprintln!("FabStyle: config.ini is not saved, {error}");
        }
    }
    if std::env::args().any(|arg| arg == "--play") {
        start.play = data::ready(&data, &config).map(|rom| (rom, data::recompiled(&data)));
    }
    start.data = data.clone();
    zakuro::run_shell(Box::new(launcher::Launcher::new(data, resources.join("THIRD_PARTY_NOTICES.txt"), tools, config, std::fs::read(font).ok())), start);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn another_launcher_hands_over_the_dump_and_its_language() {
        let data = std::env::temp_dir().join(format!("fabstyle-hand-{}", std::process::id()));
        std::fs::create_dir_all(&data).unwrap();
        let rom = data.join("game.3ds");
        std::fs::write(&rom, "").unwrap();
        let mut config = Ini::load(&data.join("config.ini")).unwrap();
        hand_over(&data, &rom, &mut config);
        assert_eq!((data::ready(&data, &config), config.get("game", "variant")), (None, None));
        std::fs::write(data.join(data::PREPARED), "de\n").unwrap();
        hand_over(&data, &rom, &mut config);
        assert_eq!(data::ready(&data, &config), Some(rom));
        std::fs::remove_dir_all(&data).unwrap();
    }

    #[test]
    fn the_older_launchers_settings_come_over() {
        let mut config = Ini::load(std::path::Path::new("nowhere/config.ini")).unwrap();
        let mut settings = Settings::default();
        bring_settings(&config, &mut settings);
        assert_eq!(settings, Settings { layout: Screens::SideBySide, ..Settings::default() });
        config.set("video", "layout", "vertical");
        config.set("video", "filter", "nearest");
        config.set("audio", "master", "80");
        bring_settings(&config, &mut settings);
        assert_eq!((settings.layout, settings.filter, settings.mute), (Screens::Stacked, Filter::Pixels, false));
        assert!((settings.volume - 0.8).abs() < 1e-6);
    }
}
