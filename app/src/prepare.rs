//! The setup with no window, for RecompLauncher:
//! FabStyle --prepare --rom FILE --data FOLDER [--language CODE] [--movies]

use std::path::{Path, PathBuf};
use std::time::Duration;

use crate::data;
use crate::ini::Ini;
use crate::setup::{Problem, Setup, Step, Tools};

/// The preparation is a small part of the bar when the movies' code comes after it.
const FIRST: f32 = 0.1;

/// Sets the game up, or finds it already is. Its lines are RecompLauncher's, the exit code is what's returned.
pub fn run(data: PathBuf, tools: Tools, config: &mut Ini, rom: &Path, language: &str, movies: bool, say: &mut dyn FnMut(&str)) -> i32 {
    let mut setup = Setup::new(data, tools, config);
    setup.want_movies(movies, config);
    if !rom.is_file() {
        say("wrong-input game The file is no longer there.");
        return 2;
    }
    if data::rom(config).as_deref() != Some(rom) {
        setup.dump(rom, config);
    }
    setup.language(language, config);

    let working = |step: Step| matches!(step, Step::Preparing | Step::Movies);
    let mut worked = false;
    let mut last = None;
    while working(setup.step) {
        worked = true;
        let part = setup.progress.unwrap_or(0.0);
        let (part, words) = match setup.step {
            Step::Movies => (FIRST + (0.99 - FIRST) * part, "Building the game's code for smooth movies"),
            _ => (part * if movies { FIRST } else { 0.99 }, "Checking your copy and writing the language"),
        };
        let line = format!("progress {part:.2} {words}");
        if last.as_ref() != Some(&line) {
            say(&line);
            last = Some(line);
        }
        std::thread::sleep(Duration::from_millis(50));
        setup.poll(config);
    }

    match setup.problem.take() {
        Some(Problem::WrongDump(words)) => {
            say(&format!("wrong-input game {words}"));
            return 2;
        }
        Some(Problem::DumpGone) => {
            say("wrong-input game The file is no longer there.");
            return 2;
        }
        Some(Problem::Prepare(words, log)) => {
            if let Some(log) = log {
                say(&format!("Log: {}", log.display()));
            }
            say(&words);
            return 1;
        }
        // the game runs without them
        Some(Problem::Movies(log)) => say(&format!("The code for smooth movies was not built, the game works without it. Log: {}", log.display())),
        None if setup.step == Step::NoCompiler => say("Smooth movies need a C compiler (on a Mac, Apple's Command Line Tools). The game works without them."),
        None => {}
    }
    say(if worked { "progress 1 Ready" } else { "progress 1 Already built" });
    0
}

/// RecompLauncher shows Zakuro's settings file: a new player's starts with what the first start would choose.
pub fn first_settings(file: &Path, config: &mut Ini) -> std::io::Result<()> {
    if file.exists() || config.get("launcher", "settings").is_some() || config.get("video", "layout").is_some() {
        return Ok(());
    }
    if let Some(folder) = file.parent() {
        std::fs::create_dir_all(folder)?;
    }
    std::fs::write(file, "layout = \"side_by_side\"\n")?;
    config.set("launcher", "settings", "1");
    config.save()
}

#[cfg(test)]
mod tests {
    use super::*;

    struct Folder(PathBuf);

    impl Drop for Folder {
        fn drop(&mut self) {
            let _ = std::fs::remove_dir_all(&self.0);
        }
    }

    fn folder(name: &str) -> (Folder, Ini) {
        let data = std::env::temp_dir().join(format!("fabstyle prepare \u{e8} {name} {}", std::process::id()));
        let _ = std::fs::remove_dir_all(&data);
        std::fs::create_dir_all(&data).unwrap();
        std::fs::write(data.join("game.3ds"), "").unwrap();
        let config = Ini::load(&data.join("config.ini")).unwrap();
        (Folder(data), config)
    }

    fn prepare(folder: &Folder, config: &mut Ini, rom: &str, language: &str) -> (i32, Vec<String>) {
        let mut lines = Vec::new();
        let code = run(folder.0.clone(), Tools::default(), config, &folder.0.join(rom), language, false, &mut |line| lines.push(line.to_owned()));
        (code, lines)
    }

    #[test]
    fn a_game_already_set_up_is_left_alone() {
        let (folder, mut config) = folder("again");
        config.set("game", "rom", &folder.0.join("game.3ds").to_string_lossy());
        std::fs::write(folder.0.join(data::PREPARED), "it\n").unwrap();
        assert_eq!(prepare(&folder, &mut config, "game.3ds", "it"), (0, vec!["progress 1 Already built".to_owned()]));
        // another language is work, and here there's no tool to do it
        let (code, lines) = prepare(&folder, &mut config, "game.3ds", "de");
        assert_eq!((code, lines[0].as_str()), (1, "progress 0.00 Checking your copy and writing the language"));
    }

    #[test]
    fn a_missing_dump_is_asked_for_again() {
        let (folder, mut config) = folder("gone");
        let (code, lines) = prepare(&folder, &mut config, "none.3ds", "it");
        assert_eq!(code, 2);
        assert!(lines[0].starts_with("wrong-input game "));
    }

    #[test]
    fn a_new_player_gets_a_settings_file_and_an_old_one_keeps_theirs() {
        let (folder, mut config) = folder("settings");
        let file = data::settings_file(&folder.0);
        first_settings(&file, &mut config).unwrap();
        assert_eq!(std::fs::read_to_string(&file).unwrap(), "layout = \"side_by_side\"\n");
        assert_eq!(config.get("launcher", "settings"), Some("1"));
        std::fs::write(&file, "layout = \"stacked\"\n").unwrap();
        first_settings(&file, &mut config).unwrap();
        assert_eq!(std::fs::read_to_string(&file).unwrap(), "layout = \"stacked\"\n");
    }
}
