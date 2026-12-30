//! The first run: the dump, the language, the game's files, the smooth movies. The tools do the work.

use std::ffi::OsString;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::time::Duration;

use crate::data::{self, PREPARED};
use crate::ini::Ini;
use crate::process::Running;

/// Changes when the shipped Zakuro or 3dsrecomp make other code: players build it again once.
const MOVIES: &str = "zakuro-0.2.33+3dsrecomp-d143f2c";
const GRACE: Duration = Duration::from_secs(3);

/// Where the shipped tools are.
#[derive(Clone, Default)]
pub struct Tools {
    pub python: PathBuf,
    pub recomp: PathBuf,
    /// The C compiler's folder on Windows, the compiler itself on Linux; a Mac has Apple's.
    pub compiler: PathBuf,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Step {
    Dump,
    Language,
    Preparing,
    Movies,
    NoCompiler,
    Ready,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Job {
    Prepare,
    Movies,
}

#[derive(Clone, PartialEq, Eq, Debug)]
pub enum Problem {
    /// The chosen file isn't the game, or can't be read.
    WrongDump(String),
    /// The dump is no longer where it was.
    DumpGone,
    /// The setup failed, with the tool's words and its log.
    Prepare(String, Option<PathBuf>),
    /// The movies' code wasn't built; the game runs without it.
    Movies(PathBuf),
}

pub struct Setup {
    data: PathBuf,
    tools: Tools,
    pub step: Step,
    pub problem: Option<Problem>,
    /// 0 to 1, none before the tool says.
    pub progress: Option<f32>,
    /// To start as soon as the last tool is gone.
    wanted: Option<Job>,
    running: Option<(Job, Running)>,
    /// Told to stop, its words don't count any more.
    leaving: Option<Running>,
    log: Option<std::fs::File>,
    said: Option<(String, Option<PathBuf>)>,
    skip_movies: bool,
    has_compiler: bool,
}

/// Is there a C compiler: the one we ship, or the system's.
fn compiler_there(tools: &Tools) -> bool {
    let quiet = |program: &str, args: &[&str]| {
        let mut command = std::process::Command::new(program);
        command.args(args).stdout(std::process::Stdio::null()).stderr(std::process::Stdio::null());
        command.status().is_ok_and(|status| status.success())
    };
    if cfg!(windows) {
        true
    } else if cfg!(target_os = "macos") {
        quiet("xcode-select", &["-p"])
    } else {
        tools.compiler.is_file() || ["cc", "gcc", "clang"].iter().any(|name| quiet(name, &["--version"]))
    }
}

/// "compiled N of M" from 3dsrecomp, as a part of the whole.
fn compiled(line: &str) -> Option<f32> {
    let (done, all) = line.strip_prefix("compiled ")?.split_once(" of ")?;
    let (done, all): (f32, f32) = (done.trim().parse().ok()?, all.split_whitespace().next()?.parse().ok()?);
    (all > 0.0).then(|| (done / all).clamp(0.0, 1.0))
}

impl Setup {
    pub fn new(data: PathBuf, tools: Tools, config: &Ini) -> Setup {
        let has_compiler = compiler_there(&tools);
        let mut setup = Setup {
            data,
            tools,
            step: Step::Dump,
            problem: None,
            progress: None,
            wanted: None,
            running: None,
            leaving: None,
            log: None,
            said: None,
            skip_movies: false,
            has_compiler,
        };
        setup.advance(config);
        setup
    }

    /// Whether this run builds the smooth movies when they're missing.
    pub fn want_movies(&mut self, wanted: bool, config: &Ini) {
        self.skip_movies = !wanted;
        self.wanted = None;
        self.advance(config);
    }

    fn movies_built(&self) -> bool {
        let made_by = std::fs::read_to_string(self.data.join("recompiled.txt")).unwrap_or_default();
        made_by.lines().next() == Some(MOVIES) && data::recompiled(&self.data).is_some()
    }

    /// The step the files on disk call for.
    pub fn advance(&mut self, config: &Ini) {
        self.progress = None;
        self.step = if data::rom(config).is_none() {
            Step::Dump
        } else if data::ready(&self.data, config).is_none() {
            Step::Language
        } else if self.skip_movies || self.movies_built() || !self.tools.recomp.is_file() {
            Step::Ready
        } else if !self.has_compiler {
            Step::NoCompiler
        } else {
            self.wanted = Some(Job::Movies);
            Step::Movies
        };
    }

    /// A dump was picked: unchecked until it's prepared, so the old marker goes.
    pub fn dump(&mut self, rom: &Path, config: &mut Ini) {
        self.problem = None;
        config.set("game", "rom", &rom.to_string_lossy());
        save(config);
        let _ = std::fs::remove_file(self.data.join(PREPARED));
        self.advance(config);
    }

    /// A language was picked. The one already there changes nothing.
    pub fn language(&mut self, code: &str, config: &mut Ini) {
        self.problem = None;
        config.set("game", "variant", code);
        save(config);
        self.advance(config);
        if self.step == Step::Language {
            self.progress = None;
            self.wanted = Some(Job::Prepare);
            self.step = Step::Preparing;
        }
    }

    /// Stops the preparation, or goes on without the smooth movies until the next start.
    pub fn cancel(&mut self, config: &Ini) {
        self.wanted = None;
        self.log = None;
        self.said = None;
        if let Some((_, mut running)) = self.running.take() {
            running.stop(GRACE);
            self.leaving = Some(running);
        }
        if matches!(self.step, Step::Movies | Step::NoCompiler) {
            self.skip_movies = true;
        }
        self.advance(config);
    }

    pub fn look_for_compiler(&mut self, config: &Ini) {
        self.has_compiler = compiler_there(&self.tools);
        self.advance(config);
    }

    /// Before a game starts: is it all still there.
    pub fn check(&mut self, config: &Ini) -> bool {
        if data::rom(config).is_none() {
            self.problem = Some(Problem::DumpGone);
        }
        if data::ready(&self.data, config).is_none() {
            self.advance(config);
            return false;
        }
        true
    }

    fn start(&mut self, job: Job, config: &Ini) -> std::io::Result<Running> {
        let rom = data::rom(config).unwrap_or_default();
        match job {
            Job::Prepare => {
                let mut line: Vec<OsString> = vec![self.tools.python.clone().into()];
                // nothing gets written inside the Mac app, that would break its signature
                line.extend(cfg!(target_os = "macos").then(|| OsString::from("-B")));
                line.extend(["-I", "-m", "fabstyle_tools.build", "prepare", "--rom"].map(OsString::from));
                line.extend([rom.into(), "--data".into(), self.data.clone().into()]);
                let language = config.get("game", "variant").unwrap_or("en");
                if language != "jp" {
                    line.extend(["--language".into(), language.into()]);
                }
                line.push("--cancel-on-stdin-eof".into());
                Running::start(&line, &[])
            }
            Job::Movies => {
                let logs = self.data.join("logs");
                let _ = std::fs::create_dir_all(&logs);
                self.log = std::fs::File::create(logs.join("recompile.log")).ok();
                let line = [self.tools.recomp.clone().into(), "build".into(), rom.into(), self.data.join("recompiled").into()];
                let mut variables = Vec::new();
                if cfg!(windows) {
                    // 3dsrecomp takes the first compiler in PATH
                    let mut path = self.tools.compiler.clone().into_os_string();
                    if let Some(old) = std::env::var_os("PATH") {
                        path.push(";");
                        path.push(old);
                    }
                    variables.push(("PATH", path));
                }
                if cfg!(target_os = "linux") && self.tools.compiler.is_file() {
                    // ours comes first: a Steam Deck may have a gcc without the C library's headers
                    let cache = self.data.join("zig-cache");
                    variables.push(("CC", self.tools.compiler.clone().into_os_string()));
                    variables.push(("ZIG_GLOBAL_CACHE_DIR", cache.clone().into_os_string()));
                    variables.push(("ZIG_LOCAL_CACHE_DIR", cache.into_os_string()));
                }
                Running::start(&line, &variables)
            }
        }
    }

    /// Takes in what the tools did since the last frame.
    pub fn poll(&mut self, config: &mut Ini) {
        if self.leaving.as_mut().is_some_and(|running| running.over().is_some()) {
            self.leaving = None;
        }
        if self.leaving.is_none() && self.running.is_none() {
            if let Some(job) = self.wanted.take() {
                match self.start(job, config) {
                    Ok(running) => self.running = Some((job, running)),
                    Err(error) => {
                        self.said = Some((error.to_string(), None));
                        self.over(job, 127, config);
                    }
                }
            }
        }
        let Some((job, running)) = &mut self.running else { return };
        let job = *job;
        // the exit first, the lines after, so the last ones are in
        let code = running.over();
        if code.is_some() {
            std::thread::sleep(Duration::from_millis(50));
        }
        for line in running.lines() {
            self.line(job, &line);
        }
        if let Some(code) = code {
            self.running = None;
            self.over(job, code, config);
        }
    }

    fn line(&mut self, job: Job, line: &str) {
        match job {
            Job::Movies => {
                if let Some(log) = &mut self.log {
                    let _ = writeln!(log, "{line}");
                }
                self.progress = compiled(line).or(self.progress);
            }
            Job::Prepare => {
                let Ok(said) = serde_json::from_str::<serde_json::Value>(line) else {
                    log::info!("setup: {line}");
                    return;
                };
                let word = |key: &str| said.get(key).and_then(|value| value.as_str());
                if word("phase") == Some("error") {
                    self.said = Some((word("message").unwrap_or_default().to_owned(), word("log").map(PathBuf::from)));
                } else if let Some(part) = said.get("progress").and_then(|value| value.as_f64()) {
                    self.progress = Some((part as f32).clamp(0.0, 1.0));
                }
            }
        }
    }

    /// A tool ended.
    fn over(&mut self, job: Job, code: i32, config: &mut Ini) {
        let said = self.said.take();
        self.log = None;
        match (job, code) {
            (Job::Prepare, 0) => self.advance(config),
            (Job::Prepare, 2) => {
                config.set("game", "rom", "");
                save(config);
                self.advance(config);
                self.problem = Some(Problem::WrongDump(said.map(|(words, _)| words).unwrap_or_default()));
            }
            (Job::Prepare, code) => {
                let (words, log) = said.unwrap_or_else(|| (format!("code {code}"), None));
                self.advance(config);
                self.problem = Some(Problem::Prepare(words, log));
            }
            (Job::Movies, 0) => {
                let _ = std::fs::remove_dir_all(self.data.join("zig-cache"));
                if let Err(error) = std::fs::write(self.data.join("recompiled.txt"), format!("{MOVIES}\n")) {
                    log::warn!("recompiled.txt is not written, {error}");
                }
                self.tidy();
                // never twice in one run, even if something is off with the result
                self.skip_movies = true;
                self.advance(config);
            }
            (Job::Movies, _) => {
                self.skip_movies = true;
                self.advance(config);
                self.problem = Some(Problem::Movies(self.data.join("logs").join("recompile.log")));
            }
        }
    }

    /// Keeps the library and its hints; the C and the objects around them are some 160 MB.
    fn tidy(&self) {
        for entry in std::fs::read_dir(self.data.join("recompiled")).into_iter().flatten().flatten() {
            let path = entry.path();
            let kept = path.extension().is_some_and(|kind| kind == std::env::consts::DLL_EXTENSION || kind == "hints");
            if !kept && path.is_file() {
                let _ = std::fs::remove_file(path);
            }
        }
    }
}

fn save(config: &Ini) {
    if let Err(error) = config.save() {
        log::warn!("config.ini is not saved, {error}");
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::time::Instant;

    struct Folder(PathBuf);

    impl Drop for Folder {
        fn drop(&mut self) {
            let _ = std::fs::remove_dir_all(&self.0);
        }
    }

    /// A data folder with accents and spaces, a dump in it, and tools that aren't there (3dsrecomp only as a file).
    fn folder(name: &str) -> (Folder, Ini, Tools) {
        let data = std::env::temp_dir().join(format!("fabstyle setup \u{e8} {name} {}", std::process::id()));
        let _ = std::fs::remove_dir_all(&data);
        std::fs::create_dir_all(&data).unwrap();
        std::fs::write(data.join("game.3ds"), "").unwrap();
        std::fs::write(data.join("recomp"), "").unwrap();
        let config = Ini::load(&data.join("config.ini")).unwrap();
        let tools = Tools { python: data.join("none"), recomp: data.join("recomp"), compiler: PathBuf::new() };
        (Folder(data), config, tools)
    }

    fn setup(folder: &Folder, tools: Tools, config: &Ini) -> Setup {
        let mut setup = Setup::new(folder.0.clone(), tools, config);
        setup.has_compiler = true;
        setup
    }

    #[test]
    fn a_first_run_goes_step_by_step() {
        let (folder, mut config, tools) = folder("first");
        let mut setup = setup(&folder, tools, &config);
        assert_eq!(setup.step, Step::Dump);
        std::fs::write(folder.0.join(PREPARED), "it").unwrap();
        setup.dump(&folder.0.join("game.3ds"), &mut config);
        assert_eq!(setup.step, Step::Language);
        assert!(!folder.0.join(PREPARED).exists(), "another dump is unchecked");
        setup.language("it", &mut config);
        assert_eq!((setup.step, setup.wanted), (Step::Preparing, Some(Job::Prepare)));

        setup.wanted = None;
        setup.line(Job::Prepare, r#"{"phase": "english", "progress": 0.5, "message": "x"}"#);
        assert_eq!(setup.progress, Some(0.5));
        setup.line(Job::Prepare, "not json");
        std::fs::write(folder.0.join(PREPARED), "it\n").unwrap();
        setup.over(Job::Prepare, 0, &mut config);
        assert_eq!((setup.step, setup.wanted), (Step::Movies, Some(Job::Movies)));

        setup.wanted = None;
        let made = folder.0.join("recompiled");
        std::fs::create_dir_all(&made).unwrap();
        let library = format!("x.{}", std::env::consts::DLL_EXTENSION);
        for name in [library.as_str(), "x.hints", "x.c", "x.o"] {
            std::fs::write(made.join(name), "").unwrap();
        }
        setup.line(Job::Movies, "compiled 3 of 4");
        assert_eq!(setup.progress, Some(0.75));
        setup.over(Job::Movies, 0, &mut config);
        assert_eq!((setup.step, setup.problem.clone()), (Step::Ready, None));
        assert!(made.join(library).exists() && made.join("x.hints").exists() && !made.join("x.c").exists() && !made.join("x.o").exists());
        // the next start has nothing to do, and the file was saved
        let config = Ini::load(&folder.0.join("config.ini")).unwrap();
        assert_eq!(Setup::new(folder.0.clone(), setup.tools.clone(), &config).step, Step::Ready);
    }

    #[test]
    fn a_wrong_dump_asks_for_another() {
        let (folder, mut config, tools) = folder("wrong");
        let mut setup = setup(&folder, tools, &config);
        setup.dump(&folder.0.join("game.3ds"), &mut config);
        setup.language("en", &mut config);
        setup.line(Job::Prepare, r#"{"phase": "error", "failed_phase": "check", "progress": 1.0, "message": "no"}"#);
        setup.over(Job::Prepare, 2, &mut config);
        assert_eq!((setup.step, setup.problem.clone()), (Step::Dump, Some(Problem::WrongDump("no".into()))));
        assert!(data::rom(&config).is_none());
    }

    #[test]
    fn a_failed_setup_goes_back_to_the_language() {
        let (folder, mut config, tools) = folder("failed");
        let mut setup = setup(&folder, tools, &config);
        setup.dump(&folder.0.join("game.3ds"), &mut config);
        setup.language("en", &mut config);
        // python isn't there
        setup.poll(&mut config);
        assert_eq!(setup.step, Step::Language);
        assert!(matches!(setup.problem, Some(Problem::Prepare(..))));
        setup.language("fr", &mut config);
        assert_eq!((setup.step, setup.problem.clone()), (Step::Preparing, None));
        setup.cancel(&config);
        assert_eq!((setup.step, setup.wanted), (Step::Language, None));
    }

    #[test]
    fn movies_can_be_skipped_or_fail_and_the_game_is_ready() {
        let (folder, mut config, tools) = folder("movies");
        config.set("game", "rom", &folder.0.join("game.3ds").to_string_lossy());
        std::fs::write(folder.0.join(PREPARED), "en").unwrap();
        let mut one = setup(&folder, tools.clone(), &config);
        one.advance(&config);
        assert_eq!(one.step, Step::Movies);
        one.cancel(&config);
        assert_eq!((one.step, one.wanted), (Step::Ready, None));

        let mut two = setup(&folder, tools.clone(), &config);
        two.advance(&config);
        two.over(Job::Movies, 1, &mut config);
        assert_eq!(two.step, Step::Ready);
        assert!(matches!(two.problem, Some(Problem::Movies(_))));
        assert!(!folder.0.join("recompiled.txt").exists());

        let mut three = setup(&folder, tools, &config);
        three.has_compiler = false;
        three.advance(&config);
        assert_eq!(three.step, Step::NoCompiler);
        three.cancel(&config);
        assert_eq!(three.step, Step::Ready);
    }

    #[test]
    fn a_dump_moved_after_the_setup_is_asked_for_again() {
        let (folder, mut config, tools) = folder("moved");
        config.set("game", "rom", &folder.0.join("game.3ds").to_string_lossy());
        std::fs::write(folder.0.join(PREPARED), "en").unwrap();
        let mut setup = setup(&folder, tools, &config);
        assert!(setup.check(&config));
        std::fs::remove_file(folder.0.join("game.3ds")).unwrap();
        assert!(!setup.check(&config));
        assert_eq!((setup.step, setup.problem.clone()), (Step::Dump, Some(Problem::DumpGone)));
    }

    /// The shipped tools, when the repository has them: a file that isn't the game is turned down.
    #[test]
    fn the_real_tool_turns_down_another_file() {
        let repo = Path::new(env!("CARGO_MANIFEST_DIR")).join("..");
        let python = repo.join(if cfg!(windows) { ".venv/Scripts/python.exe" } else { ".venv/bin/python" });
        if !python.is_file() {
            eprintln!("no .venv here");
            return;
        }
        let (folder, mut config, mut tools) = folder("real");
        tools.python = python;
        let mut setup = setup(&folder, tools, &config);
        setup.dump(&folder.0.join("game.3ds"), &mut config);
        setup.language("it", &mut config);
        let start = Instant::now();
        while setup.step == Step::Preparing {
            setup.poll(&mut config);
            assert!(start.elapsed() < Duration::from_secs(40));
            std::thread::sleep(Duration::from_millis(20));
        }
        assert_eq!(setup.step, Step::Dump);
        assert!(matches!(&setup.problem, Some(Problem::WrongDump(words)) if !words.is_empty()), "{:?}", setup.problem);
    }

    #[test]
    fn progress_lines() {
        assert_eq!(compiled("compiled 1 of 2"), Some(0.5));
        assert_eq!(compiled("compiled 1 of 0"), None);
        assert_eq!(compiled("compiled x of 2"), None);
        assert_eq!(compiled("built it"), None);
    }
}
