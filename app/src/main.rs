//! FabStyle: the launcher and the game in one window, on Zakuro's emulation.
#![cfg_attr(all(windows, not(debug_assertions)), windows_subsystem = "windows")]

mod data;
mod ini;
mod launcher;
mod menu;
mod process;
mod setup;
mod text;

use std::path::PathBuf;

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

fn main() {
    let program = std::env::current_exe().ok().and_then(|exe| Some(exe.parent()?.to_owned())).unwrap_or_default();
    // inside a Mac app the rest is in Resources, next to the program's own folder
    let resources = if cfg!(target_os = "macos") { program.join("../Resources") } else { program.clone() };
    let data = flag("--data").unwrap_or_else(|| data::folder(&program));
    let font = flag("--font").unwrap_or_else(|| resources.join("fonts").join("MPLUSRounded1c-Medium.ttf"));
    let python = if cfg!(windows) { "python/python.exe" } else { "python/bin/python3" };
    let tools = Tools {
        python: flag("--python").unwrap_or_else(|| resources.join(python)),
        recomp: flag("--recomp").unwrap_or_else(|| resources.join("recomp").join(if cfg!(windows) { "3dsrecomp.exe" } else { "3dsrecomp" })),
        compiler: flag("--cc-bin").unwrap_or_else(|| resources.join("recomp/llvm-mingw/bin")),
    };
    let mut config = match Ini::load(&data.join("config.ini")) {
        Ok(config) => config,
        Err(error) => {
            eprintln!("FabStyle: config.ini can't be read, {error}");
            std::process::exit(1);
        }
    };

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
