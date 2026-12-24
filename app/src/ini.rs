//! config.ini, shared with the older launchers: values change in place, everything else in the file stays.

use std::io;
use std::path::{Path, PathBuf};

#[derive(Clone)]
pub struct Ini {
    path: PathBuf,
    lines: Vec<String>,
}

fn section(line: &str) -> Option<&str> {
    line.trim().strip_prefix('[')?.strip_suffix(']').map(str::trim)
}

fn pair(line: &str) -> Option<(&str, &str)> {
    let line = line.trim();
    if line.starts_with([';', '#', '[']) {
        return None;
    }
    let (key, value) = line.split_once('=')?;
    Some((key.trim(), value.trim()))
}

impl Ini {
    /// The file at path; a missing one is empty.
    pub fn load(path: &Path) -> io::Result<Ini> {
        let text = match std::fs::read(path) {
            Ok(bytes) => String::from_utf8_lossy(&bytes).into_owned(),
            Err(error) if error.kind() == io::ErrorKind::NotFound => String::new(),
            Err(error) => return Err(error),
        };
        let lines = text.trim_start_matches('\u{feff}').lines().map(str::to_owned).collect();
        Ok(Ini { path: path.to_owned(), lines })
    }

    /// The last value of key in the section, like the older launchers read it.
    fn place(&self, wanted: &str, key: &str) -> Option<usize> {
        let mut current = "";
        let mut found = None;
        for (at, line) in self.lines.iter().enumerate() {
            if let Some(name) = section(line) {
                current = name;
            } else if current == wanted && pair(line).is_some_and(|(name, _)| name == key) {
                found = Some(at);
            }
        }
        found
    }

    pub fn get(&self, section: &str, key: &str) -> Option<&str> {
        self.place(section, key).and_then(|at| pair(&self.lines[at])).map(|(_, value)| value)
    }

    pub fn number(&self, section: &str, key: &str) -> Option<f64> {
        self.get(section, key)?.parse().ok()
    }

    pub fn set(&mut self, wanted: &str, key: &str, value: &str) {
        let line = format!("{key} = {value}");
        if let Some(at) = self.place(wanted, key) {
            self.lines[at] = line;
        } else if let Some(at) = self.lines.iter().position(|line| section(line) == Some(wanted)) {
            self.lines.insert(at + 1, line);
        } else {
            self.lines.extend([format!("[{wanted}]"), line]);
        }
    }

    /// Written beside the file first, so a write cut short never loses it.
    pub fn save(&self) -> io::Result<()> {
        if let Some(folder) = self.path.parent() {
            std::fs::create_dir_all(folder)?;
        }
        let partial = self.path.with_extension("ini.tmp");
        std::fs::write(&partial, self.lines.join("\n") + "\n")?;
        std::fs::rename(&partial, &self.path)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn ini(text: &str) -> Ini {
        Ini { path: PathBuf::new(), lines: text.lines().map(str::to_owned).collect() }
    }

    #[test]
    fn a_change_keeps_everything_else() {
        let mut file = ini("[video]\nscale = 3\n; note\n\n[game]\nvariant = it\nrom = D:\\a = b.3ds\n[input.keyboard]\nA = K");
        file.set("game", "variant", "de");
        file.set("video", "width", "1000");
        file.set("launcher", "settings", "1");
        assert_eq!(
            file.lines.join("\n"),
            "[video]\nwidth = 1000\nscale = 3\n; note\n\n[game]\nvariant = de\nrom = D:\\a = b.3ds\n[input.keyboard]\nA = K\n[launcher]\nsettings = 1"
        );
        assert_eq!(file.get("game", "rom"), Some("D:\\a = b.3ds"));
    }

    #[test]
    fn a_key_belongs_to_its_section() {
        let file = ini("[a]\nx = 1\n[b]\nx = 2\nx = 3");
        assert_eq!(file.get("a", "x"), Some("1"));
        assert_eq!(file.get("b", "x"), Some("3"));
        assert_eq!(file.get("c", "x"), None);
    }

    #[test]
    fn comes_back_as_saved_and_a_missing_file_is_empty() {
        let folder = std::env::temp_dir().join(format!("fabstyle-ini-{}-\u{e8}", std::process::id()));
        let path = folder.join("config.ini");
        let mut file = Ini::load(&path).unwrap();
        assert_eq!(file.get("game", "rom"), None);
        file.set("game", "rom", "C:\\Giochi \u{e8}\\x.3ds");
        file.save().unwrap();
        file.save().unwrap();
        assert_eq!(Ini::load(&path).unwrap().get("game", "rom"), Some("C:\\Giochi \u{e8}\\x.3ds"));
        std::fs::remove_dir_all(folder).unwrap();
    }
}
