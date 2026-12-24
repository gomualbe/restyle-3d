//! The launcher's pages, over nothing or over the game.

use std::path::PathBuf;
use std::time::SystemTime;

use zakuro::egui::{self, Ui};
use zakuro::settings::{Filter, Screens, Settings};
use zakuro::{Shell, ShellAction, ShellState};

use crate::data;
use crate::ini::Ini;
use crate::menu::{self, Hit, Moves, Page, Reader, Row};
use crate::text::{Lang, Text};

const MOST_DETAIL: u32 = 8;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Place {
    /// The first page, or the pause over a game.
    Top,
    Screen,
    Sound,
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
}

pub struct Launcher {
    data: PathBuf,
    config: Ini,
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
    error: Option<String>,
}

fn items(place: Place, paused: bool) -> &'static [Item] {
    match (place, paused) {
        (Place::Top, false) => &[Item::Play, Item::Open(Place::Screen), Item::Open(Place::Sound), Item::Quit],
        (Place::Top, true) => &[
            Item::Resume,
            Item::SaveState,
            Item::LoadState,
            Item::Slot,
            Item::Open(Place::Screen),
            Item::Open(Place::Sound),
            Item::ToMenu,
        ],
        (Place::Screen, _) => &[Item::Layout, Item::Detail, Item::Filter, Item::FullScreen, Item::FrameRate, Item::Back],
        (Place::Sound, _) => &[Item::Volume, Item::Mute, Item::Back],
    }
}

/// The one after (or before) value in all, going round.
fn next<T: Copy + PartialEq>(all: &[T], value: T, by: i32) -> T {
    let at = all.iter().position(|&one| one == value).unwrap_or(0);
    all[menu::step(at, by, all.len())]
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
    pub fn new(data: PathBuf, config: Ini, font: Option<Vec<u8>>) -> Launcher {
        let lang = Lang::of(config.get("game", "variant").unwrap_or("en"));
        Launcher {
            data,
            config,
            lang,
            font,
            place: Place::Top,
            at: 0,
            top_at: 0,
            reader: Reader::default(),
            open: false,
            was_rebinding: false,
            error: None,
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
        Row { label: say(label), value }
    }

    fn go(&mut self, place: Place) {
        if self.place == Place::Top {
            self.top_at = self.at;
        }
        self.at = if place == Place::Top { self.top_at } else { 0 };
        self.place = place;
    }

    /// Does what a row says; by is which way its value goes.
    fn act(&mut self, item: Item, by: i32, state: &ShellState, settings: &mut Settings) -> Option<ShellAction> {
        match item {
            Item::Play => {
                self.error = None;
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
            Item::FullScreen => return Some(ShellAction::Fullscreen),
            Item::Open(place) => {
                self.go(place);
                return None;
            }
            Item::Back => {
                self.go(Place::Top);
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

    fn panel(&self, item: Item, state: &ShellState) -> (&str, &str) {
        let say = |text| self.lang.say(text);
        if let Some(error) = &self.error {
            return (say(Text::Failed), error);
        }
        match (self.place, item) {
            (_, Item::Detail) => (say(Text::Detail), say(Text::DetailNote)),
            (_, Item::SaveState | Item::LoadState | Item::Slot) => (say(Text::SaveState), say(Text::StateNote)),
            (_, Item::ToMenu) => (say(Text::ToMenu), say(Text::ToMenuNote)),
            (Place::Top, _) if !state.paused && data::ready(&self.data, &self.config).is_some() => (say(Text::Ready), say(Text::ReadyNote)),
            (Place::Top, _) if !state.paused => (say(Text::NotReady), say(Text::NotReadyNote)),
            _ => ("", ""),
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
        self.was_rebinding = state.rebinding;

        let mut actions = Vec::new();
        if moves.back {
            match self.place {
                Place::Top if state.paused => actions.push(ShellAction::Resume),
                Place::Top => actions.push(ShellAction::Quit),
                _ => self.go(Place::Top),
            }
            (moves.ok, moves.change, moves.vertical) = (false, 0, 0);
        }

        let items = items(self.place, state.paused);
        self.at = menu::step(self.at.min(items.len() - 1), moves.vertical, items.len());
        moves.vertical = 0;
        let rows: Vec<Row> = items.iter().map(|&item| self.row(item, state, settings)).collect();
        let say = |text| self.lang.say(text);
        let title = match self.place {
            Place::Top if state.paused => say(Text::Paused),
            Place::Top => "FabStyle",
            Place::Screen => say(Text::Screen),
            Place::Sound => say(Text::Sound),
        };
        let pad = self.reader.on_pad;
        let (ok, back) = if pad { ("A", "B") } else { ("Enter", "Esc") };
        let does = if rows[self.at].value.is_some() { Text::Change } else { Text::Select };
        let leave = match self.place {
            Place::Top if state.paused => Text::Resume,
            Place::Top => Text::Quit,
            _ => Text::Back,
        };
        let (panel_title, panel) = self.panel(items[self.at], state);
        let page = Page {
            over: format!("FabStyle v{}", env!("CARGO_PKG_VERSION")),
            title,
            rows: &rows,
            panel_title,
            panel,
            prompts: &[(ok, say(does)), (back, say(leave))],
            device: if pad { state.pad.as_deref().unwrap_or("") } else { say(Text::Keyboard) },
            over_game: state.paused,
        };
        let mut at = self.at;
        let hit = menu::show(ui, &page, &mut at, moves);
        self.at = at;
        let picked = match hit {
            Some(Hit::Pick(index)) => Some((index, 1)),
            Some(Hit::Change(index, by)) => Some((index, by)),
            None => None,
        };
        if let Some((index, by)) = picked {
            actions.extend(self.act(items[index], by, state, settings));
        }
        // the pause opens anew next time
        if actions.iter().any(|action| matches!(action, ShellAction::Resume)) {
            self.open = false;
        }
        actions
    }

    fn failed(&mut self, error: String) {
        self.error = Some(error);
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
        Launcher::new(PathBuf::from("nowhere"), Ini::load(std::path::Path::new("nowhere/config.ini")).unwrap(), None)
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
    fn every_page_draws_in_any_window() {
        let (mut launcher, ctx, mut settings) = (launcher(), egui::Context::default(), Settings::default());
        for size in [[200.0, 120.0], [400.0, 480.0], [600.0, 1400.0], [3840.0, 1080.0], [1.0, 1.0]] {
            for paused in [false, true] {
                for place in [Place::Top, Place::Screen, Place::Sound] {
                    launcher.open = paused;
                    launcher.place = place;
                    frame(&mut launcher, &ctx, &state(paused), &mut settings, &[], size);
                }
            }
        }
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
