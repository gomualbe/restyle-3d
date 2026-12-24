//! The data folder: where it is, and what the setup left in it.

use std::path::{Path, PathBuf};

use crate::ini::Ini;

/// The setup's done marker, it holds the language's code.
pub const PREPARED: &str = "prepared-0.4.5";

/// The folder of the older launchers: portable next to the program, or the user's own.
pub fn folder(program: &Path) -> PathBuf {
    let var = |name: &str| std::env::var_os(name).filter(|value| !value.is_empty()).map(PathBuf::from);
    // an AppImage runs from a read-only place, what's next to it is next to the file itself
    let image = var("APPIMAGE").filter(|_| cfg!(target_os = "linux")).and_then(|file| Some(file.parent()?.to_owned()));
    let program = image.as_deref().unwrap_or(program);
    if program.join("portable.txt").exists() {
        return program.join("data");
    }
    let user = if cfg!(windows) {
        var("APPDATA").map(|base| base.join("FabStyle"))
    } else if cfg!(target_os = "macos") {
        var("HOME").map(|home| home.join("Library/Application Support/FabStyle"))
    } else {
        var("XDG_DATA_HOME").or_else(|| var("HOME").map(|home| home.join(".local/share"))).map(|base| base.join("fabstyle"))
    };
    user.unwrap_or_else(|| program.join("data"))
}

/// Our own copy of Zakuro's settings, where the older launchers kept it.
pub fn settings_file(data: &Path) -> PathBuf {
    let base = if cfg!(target_os = "macos") { "zakuro-home/Library/Application Support" } else { "zakuro-appdata" };
    data.join(base).join("zakuro").join("settings.toml")
}

/// The dump the player chose, when it's still there.
pub fn rom(config: &Ini) -> Option<PathBuf> {
    config.get("game", "rom").filter(|rom| !rom.is_empty()).map(PathBuf::from).filter(|rom| rom.is_file())
}

/// The dump, when it's there and set up in the language config.ini names.
pub fn ready(data: &Path, config: &Ini) -> Option<PathBuf> {
    let rom = rom(config)?;
    let done = std::fs::read_to_string(data.join(PREPARED)).ok()?;
    let language = config.get("game", "variant").unwrap_or("en");
    (done.split_whitespace().next() == Some(language)).then_some(rom)
}

/// The folder of the smooth movies' code, when a library is in it.
pub fn recompiled(data: &Path) -> Option<PathBuf> {
    let folder = data.join("recompiled");
    let library = |path: PathBuf| path.extension().is_some_and(|kind| kind == std::env::consts::DLL_EXTENSION);
    let found = std::fs::read_dir(&folder).ok()?.flatten().any(|entry| library(entry.path()));
    (found && data.join("recompiled.txt").is_file()).then_some(folder)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ready_needs_the_dump_and_the_same_language() {
        let data = std::env::temp_dir().join(format!("fabstyle-data-{}", std::process::id()));
        std::fs::create_dir_all(data.join("recompiled")).unwrap();
        let mut config = Ini::load(&data.join("config.ini")).unwrap();
        let rom = data.join("a.3ds");
        config.set("game", "rom", &rom.to_string_lossy());
        config.set("game", "variant", "it");
        std::fs::write(data.join(PREPARED), "it\n").unwrap();
        assert_eq!(ready(&data, &config), None, "the dump was moved");
        std::fs::write(&rom, "").unwrap();
        assert_eq!(ready(&data, &config), Some(rom));
        config.set("game", "variant", "de");
        assert_eq!(ready(&data, &config), None, "set up in another language");

        std::fs::write(data.join("recompiled.txt"), "x").unwrap();
        assert_eq!(recompiled(&data), None, "a marker without its library");
        std::fs::write(data.join("recompiled").join(format!("x.{}", std::env::consts::DLL_EXTENSION)), "").unwrap();
        assert!(recompiled(&data).is_some());
        std::fs::remove_dir_all(data).unwrap();
    }
}
