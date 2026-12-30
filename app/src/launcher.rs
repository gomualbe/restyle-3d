//! The launcher's pages, over nothing or over the game.

use std::path::{Path, PathBuf};
use std::time::SystemTime;

use zakuro::egui::{self, Ui};
use zakuro::gilrs::Button;
use zakuro::settings::{Filter, Keys, PadButtons, Screens, Settings};
use zakuro::{Notice, Shell, ShellAction, ShellState};

use crate::data;
use crate::ini::Ini;
use crate::menu::{self, Family, Hit, Moves, Page, Reader, Row};
use crate::process;
use crate::setup::{Problem, Setup, Step, Tools};
use crate::text::{Lang, Text, LANGUAGES};

const MOST_DETAIL: u32 = 8;
/// The bindings shown, the first ones of Keys::all_mut and PadButtons::all_mut: the rest came with later consoles, the game has no use for them.
const KEYS: usize = 16;
const BUTTONS: usize = 12;
const SUPPORT: &str = "https://ko-fi.com/gomualbe";
/// Zakuro's own keys while a game runs.
const TAKEN: [&str; 7] = ["F1", "F5", "F8", "F9", "F10", "F11", "Tab"];

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Place {
    /// The first page, or the pause over a game.
    Top,
    Screen,
    Sound,
    Language,
    Controls,
    Keys,
    Buttons,
    About,
}

/// What a row stands for.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Item {
    Play,
    Resume,
    SaveState,
    LoadState,
    Slot,
    Open(Place),
    ToMenu,
    Quit,
    Back,
    Layout,
    Detail,
    Filter,
    FullScreen,
    FrameRate,
    Volume,
    Mute,
    PickDump,
    /// A language, by its place in LANGUAGES, or past them the Japanese original.
    Speak(usize),
    /// Stops the setup's work, or goes on without the smooth movies.
    Cancel,
    InstallCompiler,
    CheckCompiler,
    /// A binding, by its place in Keys::all_mut or PadButtons::all_mut.
    Key(usize),
    Button(usize),
    ResetKeys,
    ResetButtons,
    Notices,
    Folder,
    Support,
}

pub struct Launcher {
    data: PathBuf,
    /// The file with everyone's licenses.
    notices: PathBuf,
    config: Ini,
    setup: Setup,
    /// The setup's step last frame.
    step: Step,
    lang: Lang,
    font: Option<Vec<u8>>,
    place: Place,
    /// The chosen row here, and on the first page to come back to.
    at: usize,
    top_at: usize,
    reader: Reader,
    /// The menu was already open over the game last frame.
    open: bool,
    /// A binding was waiting last frame, its key isn't a move.
    was_rebinding: bool,
    /// The binding that waits, and the ones before it.
    waiting: Option<(Item, Keys, PadButtons)>,
    /// What went wrong with the game, and whether it was running.
    error: Option<(String, bool)>,
}

fn items(step: Step, place: Place, paused: bool) -> Vec<Item> {
    let languages = (0..=LANGUAGES.len()).map(Item::Speak).chain([Item::PickDump]);
    if !paused {
        match step {
            Step::Dump => return vec![Item::PickDump, Item::Quit],
            Step::Language => return languages.collect(),
            Step::Preparing | Step::Movies => return vec![Item::Cancel],
            Step::NoCompiler if cfg!(target_os = "macos") => return vec![Item::InstallCompiler, Item::CheckCompiler, Item::Cancel],
            Step::NoCompiler => return vec![Item::CheckCompiler, Item::Cancel],
            Step::Ready => {}
        }
    }
    match (place, paused) {
        (Place::Top, false) => vec![Item::Play, Item::Open(Place::Screen), Item::Open(Place::Sound), Item::Open(Place::Controls), Item::Open(Place::Language), Item::Open(Place::About), Item::Support, Item::Quit],
        (Place::Top, true) => vec![
            Item::Resume,
            Item::SaveState,
            Item::LoadState,
            Item::Slot,
            Item::Open(Place::Screen),
            Item::Open(Place::Sound),
            Item::Open(Place::Controls),
            Item::Support,
            Item::ToMenu,
        ],
        (Place::Screen, _) => vec![Item::Layout, Item::Detail, Item::Filter, Item::FullScreen, Item::FrameRate, Item::Back],
        (Place::Sound, _) => vec![Item::Volume, Item::Mute, Item::Back],
        (Place::Language, _) => languages.chain([Item::Back]).collect(),
        (Place::Controls, _) => vec![Item::Open(Place::Keys), Item::Open(Place::Buttons), Item::Back],
        (Place::Keys, _) => (0..KEYS).map(Item::Key).chain([Item::ResetKeys, Item::Back]).collect(),
        (Place::Buttons, _) => (0..BUTTONS).map(Item::Button).chain([Item::ResetButtons, Item::Back]).collect(),
        (Place::About, _) => vec![Item::Notices, Item::Folder, Item::Back],
    }
}

/// Gives what a binding just took from another one the place it left, or puts it back when it isn't ours to take.
fn swap<T: PartialEq + Copy, const N: usize>(now: [(&'static str, &mut T); N], before: [(&'static str, &mut T); N], index: usize, free: impl Fn(T) -> bool) -> bool {
    let left = *before[index].1;
    let taken = *now[index].1;
    if taken == left {
        return false;
    }
    let back = !free(taken);
    for (at, (_, one)) in now.into_iter().enumerate() {
        if (at == index && back) || (at != index && !back && *one == taken) {
            *one = left;
        }
    }
    true
}

/// The one after (or before) value in all, going round.
fn next<T: Copy + PartialEq>(all: &[T], value: T, by: i32) -> T {
    let at = all.iter().position(|&one| one == value).unwrap_or(0);
    all[menu::step(at, by, all.len())]
}

/// A key as its cap says it.
fn key_name(name: &str) -> String {
    let short = match name {
        "Up" => "\u{2191}",
        "Down" => "\u{2193}",
        "Left" => "\u{2190}",
        "Right" => "\u{2192}",
        "ShiftLeft" => "Shift \u{2190}",
        "ShiftRight" => "Shift \u{2192}",
        "ControlLeft" => "Ctrl \u{2190}",
        "ControlRight" => "Ctrl \u{2192}",
        "AltLeft" => "Alt",
        "AltRight" => "Alt Gr",
        other => other,
    };
    short.to_owned()
}

fn ago(time: SystemTime) -> String {
    let minutes = time.elapsed().map_or(0, |time| time.as_secs() / 60);
    match minutes {
        0..=59 => format!("{minutes} min"),
        60..=2879 => format!("{} h", minutes / 60),
        _ => format!("{} d", minutes / 1440),
    }
}

impl Launcher {
    pub fn new(data: PathBuf, notices: PathBuf, tools: Tools, config: Ini, font: Option<Vec<u8>>) -> Launcher {
        let lang = Lang::of(config.get("game", "variant").unwrap_or_default());
        let setup = Setup::new(data.clone(), tools, &config);
        let mut launcher = Launcher {
            data,
            notices,
            config,
            step: setup.step,
            setup,
            lang,
            font,
            place: Place::Top,
            at: 0,
            top_at: 0,
            reader: Reader::default(),
            open: false,
            was_rebinding: false,
            waiting: None,
            error: None,
        };
        launcher.at = launcher.first_row();
        launcher
    }

    /// The row to start from: the language in use on their page, or the first.
    fn first_row(&self) -> usize {
        match self.step {
            Step::Language => self.language_row(),
            _ => 0,
        }
    }

    fn language_row(&self) -> usize {
        match self.config.get("game", "variant") {
            Some("jp") => LANGUAGES.len(),
            code => Lang::of(code.unwrap_or_default()).index(),
        }
    }

    /// Words follow the language in use, or the one under the selection while choosing.
    fn follow_language(&mut self, item: Item) {
        self.lang = match item {
            Item::Speak(index) => LANGUAGES.get(index).map_or_else(Lang::system, |(code, _)| Lang::of(code)),
            // the rows after the languages keep the last one's
            _ if self.step == Step::Language || self.place == Place::Language => self.lang,
            _ => Lang::of(self.config.get("game", "variant").unwrap_or_default()),
        };
    }

    /// Asks for the dump; the window waits meanwhile.
    fn pick_dump(&mut self) {
        let mut dialog = rfd::FileDialog::new().set_title(self.lang.say(Text::DumpTitle)).add_filter(self.lang.say(Text::GameFile), &["3ds", "cci"]);
        if let Some(folder) = data::rom(&self.config).and_then(|rom| Some(rom.parent()?.to_owned())) {
            dialog = dialog.set_directory(folder);
        }
        if let Some(file) = dialog.pick_file() {
            self.setup.dump(&file, &mut self.config);
        }
    }

    fn row(&self, item: Item, state: &ShellState, settings: &Settings) -> Row {
        let say = |text| self.lang.say(text);
        let switch = |on: bool| Some(say(if on { Text::On } else { Text::Off }).to_owned());
        let (label, value) = match item {
            Item::Play => (Text::Play, None),
            Item::Resume => (Text::Resume, None),
            Item::SaveState => (Text::SaveState, None),
            Item::LoadState => (Text::LoadState, None),
            Item::Slot => (Text::Slot, Some(format!("{} - {}", state.slot, state.saved.map_or_else(|| say(Text::Empty).to_owned(), ago)))),
            Item::Open(Place::Sound) => (Text::Sound, None),
            Item::Open(Place::Language) => (Text::Language, None),
            Item::Open(Place::Controls) => (Text::Controls, None),
            Item::Open(Place::Keys) => (Text::Keyboard, None),
            Item::Open(Place::Buttons) => (Text::Controller, None),
            Item::Open(Place::About) => (Text::About, None),
            Item::Key(index) | Item::Button(index) => {
                let key = item == Item::Key(index);
                let value = if state.rebinding && self.waiting.as_ref().is_some_and(|(waiting, ..)| *waiting == item) {
                    say(if key { Text::PressKey } else { Text::PressButton }).to_owned()
                } else if key {
                    key_name(&zakuro::key_name(*settings.keys.clone().all_mut()[index].1))
                } else {
                    self.family(state).name(*settings.pad.clone().all_mut()[index].1).to_owned()
                };
                return Row { label: self.console_button(index), value: Some(value), turns: false, heart: false };
            }
            Item::ResetKeys | Item::ResetButtons => (Text::AsBefore, None),
            Item::Notices => (Text::Notices, None),
            Item::Folder => (Text::Folder, None),
            Item::Support => (Text::Support, None),
            Item::Speak(index) => {
                let label = LANGUAGES.get(index).map_or_else(|| say(Text::Original), |(_, name)| name);
                return Row { label: label.to_owned(), value: None, turns: false, heart: false };
            }
            Item::PickDump if self.step == Step::Dump => (Text::PickDump, None),
            Item::PickDump => (Text::PickOther, None),
            Item::Cancel if self.step == Step::Preparing => (Text::Cancel, None),
            Item::Cancel => (Text::Skip, None),
            Item::InstallCompiler => (Text::InstallTools, None),
            Item::CheckCompiler => (Text::CheckAgain, None),
            Item::Open(_) => (Text::Screen, None),
            Item::ToMenu => (Text::ToMenu, None),
            Item::Quit => (Text::Quit, None),
            Item::Back => (Text::Back, None),
            Item::Layout => {
                let name = match settings.layout {
                    Screens::Stacked => Text::Stacked,
                    Screens::SideBySide => Text::SideBySide,
                    Screens::LargeTop => Text::LargeTop,
                    Screens::TopOnly => Text::TopOnly,
                    Screens::BottomOnly => Text::BottomOnly,
                };
                (Text::Layout, Some(say(name).to_owned()))
            }
            Item::Detail => (Text::Detail, Some(format!("{}x", settings.resolution))),
            Item::Filter => {
                let name = match settings.filter {
                    Filter::Smooth => Text::Smooth,
                    Filter::Sharp => Text::Sharp,
                    Filter::Pixels => Text::Pixels,
                };
                (Text::Filter, Some(say(name).to_owned()))
            }
            Item::FullScreen => (Text::FullScreen, switch(state.fullscreen)),
            Item::FrameRate => (Text::FrameRate, switch(settings.show_fps)),
            Item::Volume => (Text::Volume, Some(format!("{:.0}%", settings.volume * 100.0))),
            Item::Mute => (Text::Mute, switch(settings.mute)),
        };
        let turns = value.is_some();
        Row { label: say(label).to_owned(), value, turns, heart: item == Item::Support }
    }

    /// A button of the console, by its place in the bindings.
    fn console_button(&self, index: usize) -> String {
        const PLAIN: [&str; 8] = ["A", "B", "X", "Y", "L", "R", "Start", "Select"];
        const WAYS: [&str; 4] = ["\u{2191}", "\u{2193}", "\u{2190}", "\u{2192}"];
        match PLAIN.get(index) {
            Some(name) => (*name).to_owned(),
            None => format!("{} {}", self.lang.say(if index < 12 { Text::CrossPad } else { Text::CirclePad }), WAYS[index % 4]),
        }
    }

    fn family(&self, state: &ShellState) -> Family {
        Family::of(state.pad.as_deref().unwrap_or_default())
    }

    /// The page behind this one.
    fn behind(&self) -> Place {
        if matches!(self.place, Place::Keys | Place::Buttons) { Place::Controls } else { Place::Top }
    }

    fn go(&mut self, place: Place) {
        if self.place == Place::Top {
            self.top_at = self.at;
        }
        self.at = match place {
            Place::Top => self.top_at,
            Place::Language => self.language_row(),
            Place::Controls if self.place == Place::Buttons => 1,
            _ => 0,
        };
        self.setup.problem = None;
        self.place = place;
    }

    /// Does what a row says; by is which way its value goes.
    fn act(&mut self, item: Item, by: i32, state: &ShellState, settings: &mut Settings) -> Option<ShellAction> {
        match item {
            Item::Play => {
                self.error = None;
                self.setup.problem = None;
                if !self.setup.check(&self.config) {
                    return None;
                }
                let path = data::ready(&self.data, &self.config)?;
                return Some(ShellAction::Play { path, recompiled: data::recompiled(&self.data) });
            }
            Item::Resume => return Some(ShellAction::Resume),
            Item::SaveState => return Some(ShellAction::SaveState),
            // nothing saved there, nothing to load
            Item::LoadState => return state.saved.is_some().then_some(ShellAction::LoadState),
            Item::Slot => return Some(ShellAction::Slot(menu::step(usize::from(state.slot) - 1, by, 9) as u8 + 1)),
            Item::ToMenu => {
                (self.at, self.open) = (0, false);
                return Some(ShellAction::Stop);
            }
            Item::Quit => return Some(ShellAction::Quit),
            Item::PickDump => {
                self.pick_dump();
                return None;
            }
            Item::Speak(index) => {
                self.setup.language(LANGUAGES.get(index).map_or("jp", |(code, _)| code), &mut self.config);
                // the same one as before: nothing to do, back to the menu
                if self.setup.step == Step::Ready {
                    self.go(Place::Top);
                }
                return None;
            }
            Item::Cancel => {
                self.setup.cancel(&self.config);
                return None;
            }
            Item::CheckCompiler => {
                self.setup.look_for_compiler(&self.config);
                return None;
            }
            Item::InstallCompiler => {
                // Apple's own installer opens, it goes on by itself
                let _ = std::process::Command::new("xcode-select").arg("--install").spawn();
                return None;
            }
            Item::FullScreen => return Some(ShellAction::Fullscreen),
            Item::Open(place) => {
                self.go(place);
                return None;
            }
            Item::Back => {
                self.go(self.behind());
                return None;
            }
            Item::Key(index) | Item::Button(index) => {
                self.waiting = Some((item, settings.keys.clone(), settings.pad.clone()));
                return Some(if item == Item::Key(index) { ShellAction::RebindKey(index) } else { ShellAction::RebindPad(index) });
            }
            Item::ResetKeys => settings.keys = Keys::default(),
            Item::ResetButtons => settings.pad = PadButtons::default(),
            Item::Notices | Item::Folder => {
                let path = if item == Item::Folder { &self.data } else { &self.notices };
                if let Err(error) = process::open(path) {
                    log::warn!("{} can't be opened, {error}", path.display());
                }
                return None;
            }
            Item::Support => {
                // a test opens no browser
                if !cfg!(test) {
                    if let Err(error) = process::open(Path::new(SUPPORT)) {
                        log::warn!("{SUPPORT} can't be opened, {error}");
                    }
                }
                return None;
            }
            Item::Layout => settings.layout = next(&Screens::ALL, settings.layout, by),
            Item::Detail => settings.resolution = settings.resolution.saturating_add_signed(by).clamp(1, MOST_DETAIL),
            Item::Filter => settings.filter = next(&Filter::ALL, settings.filter, by),
            Item::FrameRate => settings.show_fps = !settings.show_fps,
            Item::Volume => settings.volume = ((settings.volume * 20.0).round() + by as f32).clamp(0.0, 20.0) / 20.0,
            Item::Mute => settings.mute = !settings.mute,
        }
        Some(ShellAction::Settings)
    }

    fn panel(&self, item: Item, state: &ShellState) -> (&'static str, String) {
        let say = |text| self.lang.say(text);
        if let Some((error, ran)) = &self.error {
            if *ran {
                return (say(Text::Stopped), format!("{}\n\n{}: {error}", say(Text::StoppedNote), say(Text::Details)));
            }
            return (say(Text::Failed), error.clone());
        }
        let logged = |log: &Path| format!("{}: {}", say(Text::Log), log.display());
        match &self.setup.problem {
            Some(Problem::WrongDump(words)) => {
                return (say(Text::WrongDump), format!("{}\n\n{}: {words}", say(Text::WrongDumpNote), say(Text::Details)));
            }
            Some(Problem::DumpGone) => return (say(Text::DumpGone), say(Text::DumpGoneNote).to_owned()),
            Some(Problem::Prepare(words, log)) => {
                let log = log.as_deref().map(|log| format!("\n\n{}", logged(log))).unwrap_or_default();
                return (say(Text::PrepareFailed), format!("{words}{log}"));
            }
            Some(Problem::Movies(log)) => return (say(Text::Movies), format!("{}\n\n{}", say(Text::MoviesFailedNote), logged(log))),
            None => {}
        }
        let (title, note) = match (self.step, self.place, item) {
            (_, _, Item::Detail) => (Text::Detail, Text::DetailNote),
            (_, _, Item::SaveState | Item::LoadState | Item::Slot) => (Text::SaveState, Text::StateNote),
            (_, _, Item::ToMenu) => (Text::ToMenu, Text::ToMenuNote),
            (_, _, Item::Support) => (Text::Support, Text::SupportNote),
            (Step::Dump, ..) => (Text::DumpTitle, Text::DumpNote),
            (_, _, Item::PickDump) => (Text::DumpTitle, Text::DumpNote),
            (_, _, Item::Speak(index)) if index == LANGUAGES.len() => (Text::Original, Text::OriginalNote),
            (Step::Language, ..) | (_, Place::Language, _) => (Text::Language, Text::LanguageNote),
            (Step::Preparing, ..) => (Text::Preparing, Text::PreparingNote),
            (Step::Movies, ..) => (Text::Movies, Text::MoviesNote),
            (Step::NoCompiler, ..) => (Text::Movies, Text::CompilerNote),
            (_, Place::Controls, _) => (Text::Controls, Text::ControlsNote),
            (_, Place::Keys, _) => (Text::Keyboard, Text::KeysNote),
            (_, Place::Buttons, _) => (Text::Controller, Text::PadNote),
            (_, Place::About, _) => (Text::About, Text::AboutNote),
            (Step::Ready, Place::Top, _) if !state.paused => (Text::Ready, Text::ReadyNote),
            _ => return ("", String::new()),
        };
        (say(title), say(note).to_owned())
    }

    /// What going back does here: its word, and the action it is.
    fn way_back(&self, paused: bool) -> (Text, Option<Item>) {
        match (self.step, self.place) {
            _ if paused && self.place == Place::Top => (Text::Resume, Some(Item::Resume)),
            (Step::Preparing, _) if !paused => (Text::Cancel, Some(Item::Cancel)),
            (Step::Movies | Step::NoCompiler, _) if !paused => (Text::Skip, Some(Item::Cancel)),
            (Step::Dump | Step::Language, _) | (_, Place::Top) => (Text::Quit, Some(Item::Quit)),
            _ => (Text::Back, Some(Item::Back)),
        }
    }
}

impl Shell for Launcher {
    fn title(&self) -> String {
        "FabStyle".to_owned()
    }

    fn icon(&self) -> Option<(Vec<u8>, u32, u32)> {
        let picture = image::load_from_memory(include_bytes!("../../packaging/icon.png")).ok()?.thumbnail(256, 256).into_rgba8();
        let (width, height) = picture.dimensions();
        Some((picture.into_raw(), width, height))
    }

    fn setup(&mut self, ctx: &egui::Context) {
        use egui::epaint::text::{FontInsert, FontPriority, InsertFontFamily};
        ctx.set_theme(egui::Theme::Dark);
        // a second pass over a frame would take its keys twice
        ctx.options_mut(|options| options.max_passes = std::num::NonZeroUsize::MIN);
        if let Some(font) = self.font.take() {
            let families = vec![InsertFontFamily { family: egui::FontFamily::Proportional, priority: FontPriority::Highest }];
            ctx.add_font(FontInsert::new("M PLUS Rounded 1c", egui::FontData::from_owned(font), families));
        }
    }

    fn frame(&mut self, ui: &mut Ui, state: &ShellState, settings: &mut Settings) -> Vec<ShellAction> {
        let mut moves = self.reader.read(ui, state);
        // the key that opened the pause, or that a binding took, isn't for the menu
        let opening = state.paused && !self.open;
        if opening {
            (self.place, self.at, self.top_at) = (Place::Top, 0, 0);
        }
        if opening || state.rebinding || self.was_rebinding {
            moves = Moves::default();
        }
        self.open = state.paused;
        let mut actions = Vec::new();
        if !state.rebinding {
            if let Some((item, mut keys, mut pad)) = self.waiting.take_if(|_| self.was_rebinding) {
                let changed = match item {
                    Item::Key(index) => swap(settings.keys.all_mut(), keys.all_mut(), index, |key| !TAKEN.contains(&zakuro::key_name(key).as_str())),
                    Item::Button(index) => swap(settings.pad.all_mut(), pad.all_mut(), index, |button| button != Button::Mode),
                    _ => false,
                };
                actions.extend(changed.then_some(ShellAction::Settings));
            }
        }
        self.was_rebinding = state.rebinding;

        self.setup.poll(&mut self.config);
        if moves.back {
            if let (_, Some(item)) = self.way_back(state.paused) {
                actions.extend(self.act(item, 1, state, settings));
            }
            (moves.ok, moves.change, moves.vertical) = (false, 0, 0);
        }
        // the setup went on: its page, from the top, and a key meant for the last one doesn't count
        if self.setup.step != self.step {
            self.step = self.setup.step;
            (self.place, self.top_at) = (Place::Top, 0);
            self.at = self.first_row();
            moves = Moves::default();
        }

        let items = items(self.step, self.place, state.paused);
        self.at = menu::step(self.at.min(items.len() - 1), moves.vertical, items.len());
        moves.vertical = 0;
        if !state.paused {
            self.follow_language(items[self.at]);
        }
        let rows: Vec<Row> = items.iter().map(|&item| self.row(item, state, settings)).collect();
        let say = |text| self.lang.say(text);
        let title = match self.place {
            Place::Top if state.paused => say(Text::Paused),
            Place::Top => match self.step {
                Step::Dump => say(Text::Welcome),
                Step::Language => say(Text::Language),
                Step::Preparing => say(Text::Preparing),
                Step::Movies | Step::NoCompiler => say(Text::Movies),
                Step::Ready => "FabStyle",
            },
            Place::Language => say(Text::Language),
            Place::Screen => say(Text::Screen),
            Place::Sound => say(Text::Sound),
            Place::Controls => say(Text::Controls),
            Place::Keys => say(Text::Keyboard),
            Place::Buttons => say(Text::Controller),
            Place::About => say(Text::About),
        };
        let pad = self.reader.on_pad;
        let family = self.family(state);
        let (ok, back) = if pad { (family.name(family.yes_no().0), family.name(family.yes_no().1)) } else { ("Enter", "Esc") };
        let does = if rows[self.at].value.is_some() { Text::Change } else { Text::Select };
        let (leave, _) = self.way_back(state.paused);
        let (panel_title, panel) = self.panel(items[self.at], state);
        // while there's something to wait for, on the first page, and on its own row; not beside a problem
        let quiet = self.error.is_none() && self.setup.problem.is_none();
        let shown = items[self.at] == Item::Support || !state.paused && self.place == Place::Top && matches!(self.step, Step::Preparing | Step::Movies | Step::Ready);
        let page = Page {
            over: format!("FabStyle v{}", env!("CARGO_PKG_VERSION")),
            title,
            rows: &rows,
            panel_title,
            panel: &panel,
            progress: (!state.paused && matches!(self.step, Step::Preparing | Step::Movies)).then_some(self.setup.progress),
            prompts: &[(ok, say(does)), (back, say(leave))],
            device: if pad { state.pad.as_deref().unwrap_or("") } else { say(Text::Keyboard) },
            over_game: state.paused,
            support: (quiet && shown).then(|| (say(Text::LikeIt), say(Text::Coffee))),
        };
        let mut at = self.at;
        let hit = menu::show(ui, &page, &mut at, moves);
        self.at = at;
        let picked = match hit {
            Some(Hit::Pick(index)) => Some((index, 1)),
            Some(Hit::Change(index, by)) => Some((index, by)),
            Some(Hit::Support) if !state.rebinding => {
                actions.extend(self.act(Item::Support, 1, state, settings));
                None
            }
            Some(Hit::Support) | None => None,
        };
        if state.rebinding {
            // a click or a finger anywhere on the list gives up the change
            actions.extend(picked.map(|_| ShellAction::KeepBinding));
        } else if let Some((index, by)) = picked {
            actions.extend(self.act(items[index], by, state, settings));
        }
        // the pause opens anew next time
        if actions.iter().any(|action| matches!(action, ShellAction::Resume)) {
            self.open = false;
        }
        actions
    }

    fn failed(&mut self, error: String, ran: bool) {
        self.error = Some((error, ran));
    }

    fn words(&self, notice: Notice) -> String {
        let say = |text| self.lang.say(text);
        match notice {
            Notice::Saved(slot) => format!("{} {slot}", say(Text::Saved)),
            Notice::Loaded(slot) => format!("{} {slot}", say(Text::Loaded)),
            Notice::Empty(slot) => format!("{} {slot}", say(Text::NothingSaved)),
            Notice::NotSaved(error) => format!("{}\n{error}", say(Text::NotSaved)),
            Notice::NotLoaded(error) => format!("{}\n{error}", say(Text::NotLoaded)),
            Notice::Slow => say(Text::Slow).to_owned(),
        }
    }

    fn closing(&mut self, state: &ShellState) {
        self.config.set("video", "window_mode", if state.fullscreen { "fullscreen" } else { "windowed" });
        if !state.fullscreen && state.size.0 >= 1.0 {
            self.config.set("video", "width", &format!("{:.0}", state.size.0));
            self.config.set("video", "height", &format!("{:.0}", state.size.1));
        }
        if let Err(error) = self.config.save() {
            log::warn!("config.ini is not saved, {error}");
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn state(paused: bool) -> ShellState {
        ShellState {
            paused,
            pressed: Vec::new(),
            stick: [0.0; 2],
            pad: None,
            rebinding: false,
            slot: 1,
            saved: None,
            fullscreen: false,
            size: (1000.0, 700.0),
        }
    }

    fn launcher() -> Launcher {
        let mut config = Ini::load(Path::new("nowhere/config.ini")).unwrap();
        config.set("game", "variant", "en");
        let mut launcher = Launcher::new(PathBuf::from("nowhere"), PathBuf::from("nowhere"), Tools::default(), config, None);
        at_step(&mut launcher, Step::Ready);
        launcher
    }

    fn at_step(launcher: &mut Launcher, step: Step) {
        (launcher.setup.step, launcher.step, launcher.at) = (step, step, 0);
    }

    /// One frame of the menu with these keys pressed, in a window of this size.
    fn frame(launcher: &mut Launcher, ctx: &egui::Context, state: &ShellState, settings: &mut Settings, keys: &[egui::Key], size: [f32; 2]) -> Vec<ShellAction> {
        let press = |key, pressed| egui::Event::Key { key, physical_key: None, pressed, repeat: false, modifiers: egui::Modifiers::NONE };
        let events = keys.iter().flat_map(|&key| [press(key, true), press(key, false)]).collect();
        let input = egui::RawInput { events, screen_rect: Some(egui::Rect::from_min_size(egui::Pos2::ZERO, size.into())), ..Default::default() };
        let mut actions = Vec::new();
        let _ = ctx.run_ui(input, |ui| actions.extend(launcher.frame(ui, state, settings)));
        actions
    }

    #[test]
    fn the_key_that_opens_the_pause_does_not_close_it() {
        let (mut launcher, ctx, mut settings) = (launcher(), egui::Context::default(), Settings::default());
        let size = [1000.0, 700.0];
        assert!(frame(&mut launcher, &ctx, &state(true), &mut settings, &[egui::Key::Escape], size).is_empty());
        let actions = frame(&mut launcher, &ctx, &state(true), &mut settings, &[egui::Key::Escape], size);
        assert!(matches!(actions[..], [ShellAction::Resume]));
        // and again the next time it opens
        assert!(frame(&mut launcher, &ctx, &state(true), &mut settings, &[egui::Key::Escape], size).is_empty());
    }

    #[test]
    fn escape_goes_back_one_page_and_a_setting_changes() {
        let (mut launcher, ctx, mut settings) = (launcher(), egui::Context::default(), Settings::default());
        let size = [1000.0, 700.0];
        frame(&mut launcher, &ctx, &state(false), &mut settings, &[egui::Key::ArrowDown, egui::Key::Enter], size);
        assert_eq!(launcher.place, Place::Screen);
        let actions = frame(&mut launcher, &ctx, &state(false), &mut settings, &[egui::Key::ArrowRight], size);
        assert!(matches!(actions[..], [ShellAction::Settings]));
        assert_eq!(settings.layout, Screens::SideBySide);
        assert!(frame(&mut launcher, &ctx, &state(false), &mut settings, &[egui::Key::Escape], size).is_empty());
        assert_eq!((launcher.place, launcher.at), (Place::Top, 1));
    }

    #[test]
    fn the_support_row_is_next_to_last_and_stays_on_the_page() {
        let (mut launcher, ctx, mut settings) = (launcher(), egui::Context::default(), Settings::default());
        for paused in [false, true] {
            let rows = items(Step::Ready, Place::Top, paused);
            let at = rows.iter().position(|&item| item == Item::Support).unwrap();
            // next to last: leaving stays at the end
            assert_eq!(at + 2, rows.len());
            launcher.open = paused;
            launcher.at = at;
            assert!(frame(&mut launcher, &ctx, &state(paused), &mut settings, &[egui::Key::Enter], [1200.0, 720.0]).is_empty());
            assert_eq!((launcher.place, launcher.at), (Place::Top, at));
        }
    }

    #[test]
    fn every_page_draws_in_any_window() {
        let (mut launcher, ctx, mut settings) = (launcher(), egui::Context::default(), Settings::default());
        for size in [[200.0, 120.0], [400.0, 480.0], [600.0, 1400.0], [3840.0, 1080.0], [1.0, 1.0]] {
            for paused in [false, true] {
                for step in [Step::Dump, Step::Language, Step::Preparing, Step::Movies, Step::NoCompiler, Step::Ready] {
                    for place in [Place::Top, Place::Screen, Place::Sound, Place::Language, Place::Controls, Place::Keys, Place::Buttons, Place::About] {
                        at_step(&mut launcher, step);
                        launcher.open = paused;
                        launcher.place = place;
                        frame(&mut launcher, &ctx, &state(paused), &mut settings, &[], size);
                    }
                }
            }
        }
    }

    #[test]
    fn the_menu_speaks_the_language_under_the_selection() {
        let (mut launcher, ctx, mut settings) = (launcher(), egui::Context::default(), Settings::default());
        at_step(&mut launcher, Step::Language);
        for (index, (code, _)) in LANGUAGES.iter().enumerate() {
            launcher.at = index;
            frame(&mut launcher, &ctx, &state(false), &mut settings, &[], [1000.0, 700.0]);
            assert_eq!(launcher.lang, Lang::of(code));
        }
        // the row for another file keeps the last one
        launcher.at = LANGUAGES.len() + 1;
        frame(&mut launcher, &ctx, &state(false), &mut settings, &[], [1000.0, 700.0]);
        assert_eq!(launcher.lang, Lang::of("pt"));
    }

    #[test]
    fn a_step_that_changes_shows_its_page_and_drops_the_key() {
        let (mut launcher, ctx, mut settings) = (launcher(), egui::Context::default(), Settings::default());
        launcher.place = Place::Sound;
        launcher.setup.step = Step::Dump;
        // Enter here would open the file dialog
        assert!(frame(&mut launcher, &ctx, &state(false), &mut settings, &[egui::Key::Enter], [1000.0, 700.0]).is_empty());
        assert_eq!((launcher.step, launcher.place, launcher.at), (Step::Dump, Place::Top, 0));
        assert!(matches!(frame(&mut launcher, &ctx, &state(false), &mut settings, &[egui::Key::Escape], [1000.0, 700.0])[..], [ShellAction::Quit]));
    }

    /// Asks for a binding from its row and gives it that key, as Zakuro would.
    fn bind(launcher: &mut Launcher, settings: &mut Settings, index: usize, key: impl FnOnce(&mut Keys)) -> Vec<ShellAction> {
        let ctx = egui::Context::default();
        launcher.place = Place::Keys;
        launcher.at = index;
        let mut state = state(false);
        let asked = frame(launcher, &ctx, &state, settings, &[egui::Key::Enter], [1000.0, 700.0]);
        assert!(matches!(asked[..], [ShellAction::RebindKey(row)] if row == index));
        state.rebinding = true;
        assert!(frame(launcher, &ctx, &state, settings, &[], [1000.0, 700.0]).is_empty());
        key(&mut settings.keys);
        state.rebinding = false;
        frame(launcher, &ctx, &state, settings, &[egui::Key::Escape], [1000.0, 700.0])
    }

    #[test]
    fn a_key_in_use_swaps_and_the_emulators_own_stay() {
        let (mut launcher, mut settings) = (launcher(), Settings::default());
        let usual = Keys::default();
        // B's key on A: B gets A's
        assert!(matches!(bind(&mut launcher, &mut settings, 0, |keys| keys.a = keys.b)[..], [ShellAction::Settings]));
        assert_eq!((settings.keys.a, settings.keys.b), (usual.b, usual.a));
        // the key that was taken is not a move of the menu
        assert_eq!(launcher.place, Place::Keys);
        // left as it was with Escape
        let before = settings.keys.clone();
        assert!(bind(&mut launcher, &mut settings, 3, |_| {}).is_empty());
        assert_eq!(settings.keys, before);
        launcher.act(Item::ResetKeys, 1, &state(false), &mut settings);
        assert_eq!(settings.keys, usual);
        // Zakuro's own keys, and a controller's Home, can't be taken
        let (mut pad, mut old) = (PadButtons { a: Button::Mode, ..PadButtons::default() }, PadButtons::default());
        assert!(swap(pad.all_mut(), old.all_mut(), 0, |button| button != Button::Mode));
        assert_eq!(pad, PadButtons::default());
    }

    #[test]
    fn pages_go_back_one_at_a_time() {
        let (mut launcher, ctx, mut settings) = (launcher(), egui::Context::default(), Settings::default());
        let size = [1000.0, 700.0];
        launcher.place = Place::Controls;
        launcher.act(Item::Open(Place::Buttons), 1, &state(false), &mut settings);
        frame(&mut launcher, &ctx, &state(false), &mut settings, &[egui::Key::Escape], size);
        assert_eq!((launcher.place, launcher.at), (Place::Controls, 1));
        frame(&mut launcher, &ctx, &state(false), &mut settings, &[egui::Key::Escape], size);
        assert_eq!(launcher.place, Place::Top);
    }

    #[test]
    fn a_long_list_follows_the_selection() {
        let (mut launcher, ctx, mut settings) = (launcher(), egui::Context::default(), Settings::default());
        launcher.place = Place::Keys;
        for _ in 0..KEYS + 1 {
            frame(&mut launcher, &ctx, &state(false), &mut settings, &[egui::Key::ArrowDown], [600.0, 300.0]);
        }
        assert_eq!(launcher.at, KEYS + 1);
        frame(&mut launcher, &ctx, &state(false), &mut settings, &[egui::Key::Enter], [600.0, 300.0]);
        assert_eq!(launcher.place, Place::Controls);
    }

    #[test]
    fn play_without_a_game_does_nothing_and_volume_stays_in_range() {
        let (mut launcher, mut settings) = (launcher(), Settings::default());
        assert!(launcher.act(Item::Play, 1, &state(false), &mut settings).is_none());
        launcher.act(Item::Volume, 1, &state(false), &mut settings);
        assert_eq!(settings.volume, 1.0);
        for _ in 0..30 {
            launcher.act(Item::Volume, -1, &state(false), &mut settings);
        }
        assert_eq!(settings.volume, 0.0);
        assert!(matches!(launcher.act(Item::Slot, -1, &state(true), &mut settings), Some(ShellAction::Slot(9))));
    }
}
