//! The look (vertical menu, info panel, key prompts) and moving around with keys, pad, mouse and touch.

use std::time::{Duration, Instant};

use zakuro::egui::{self, pos2, vec2, Align2, Color32, FontId, Key, Pos2, Rect, Sense, Stroke, Ui};
use zakuro::gilrs::Button;
use zakuro::ShellState;

pub const BACKGROUND: Color32 = Color32::from_rgb(0x1E, 0x14, 0x24);
const CARD: Color32 = Color32::from_rgb(0x2B, 0x1D, 0x33);
const KEYCAP: Color32 = Color32::from_rgb(0x3A, 0x28, 0x44);
const EDGE: Color32 = Color32::from_rgb(0x4A, 0x36, 0x54);
const STRIPE: Color32 = Color32::from_rgb(0x26, 0x1A, 0x2D);
const ACCENT: Color32 = Color32::from_rgb(0xB0, 0x4A, 0x8C);
const PINK: Color32 = Color32::from_rgb(0xF2, 0xA7, 0xCF);
const TEXT: Color32 = Color32::from_rgb(0xF4, 0xEE, 0xF6);
const DIM: Color32 = Color32::from_rgb(0xA8, 0x98, 0xB0);
const HEART: Color32 = Color32::from_rgb(0xFF, 0x5E, 0x5B);

/// https://ko-fi.com/gomualbe as a QR code (version 2): a row each, the leftmost module in bit 24.
const SUPPORT_CODE: [u32; 25] = [
    0x1fc887f, 0x105bf41, 0x174e75d, 0x175ac5d, 0x174515d, 0x1054f41, 0x1fd557f, 0x0001500, 0x1f7dcaa,
    0x07a8922, 0x0bcbfbb, 0x162e491, 0x147be57, 0x1b1592a, 0x12f46bb, 0x148c5f1, 0x1d65df4, 0x0016718,
    0x1fd5557, 0x104b718, 0x175dff4, 0x175a0df, 0x175530d, 0x105c7f9, 0x1fdbc3f,
];

/// What the player did this frame.
#[derive(Default, Clone, Copy, PartialEq, Debug)]
pub struct Moves {
    pub vertical: i32,
    pub change: i32,
    pub ok: bool,
    pub back: bool,
}

/// Turns keys, buttons and the stick into moves; a held stick repeats.
#[derive(Default)]
pub struct Reader {
    leaning: (i32, i32),
    again: Option<Instant>,
    /// The controller spoke last, prompts show its buttons.
    pub on_pad: bool,
}

/// Whose names a controller's buttons go by.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Family {
    Xbox,
    PlayStation,
    Nintendo,
}

impl Family {
    pub fn of(name: &str) -> Family {
        let name = name.to_lowercase();
        let any = |words: &[&str]| words.iter().any(|word| name.contains(word));
        if any(&["xbox", "x-box", "xinput"]) {
            Family::Xbox
        } else if any(&["playstation", "dualsense", "dualshock", "sony", "ps3", "ps4", "ps5"]) || name == "wireless controller" {
            Family::PlayStation
        } else if any(&["nintendo", "switch", "joy-con", "pro controller"]) {
            Family::Nintendo
        } else {
            Family::Xbox
        }
    }

    /// Buttons that say yes and no: Nintendo's A is on the right, the others' yes is at the bottom.
    pub fn yes_no(self) -> (Button, Button) {
        if self == Family::Nintendo { (Button::East, Button::South) } else { (Button::South, Button::East) }
    }

    pub fn name(self, button: Button) -> &'static str {
        let [xbox, playstation, nintendo] = match button {
            Button::South => ["A", "\u{d7}", "B"],
            Button::East => ["B", "\u{25cb}", "A"],
            Button::North => ["Y", "\u{25b3}", "X"],
            Button::West => ["X", "\u{25a1}", "Y"],
            Button::LeftTrigger => ["LB", "L1", "L"],
            Button::RightTrigger => ["RB", "R1", "R"],
            Button::LeftTrigger2 => ["LT", "L2", "ZL"],
            Button::RightTrigger2 => ["RT", "R2", "ZR"],
            Button::Select => ["View", "Create", "-"],
            Button::Start => ["Menu", "Options", "+"],
            Button::LeftThumb => ["LS", "L3", "LS"],
            Button::RightThumb => ["RS", "R3", "RS"],
            Button::Mode => ["Home", "PS", "Home"],
            Button::DPadUp => ["\u{2191}"; 3],
            Button::DPadDown => ["\u{2193}"; 3],
            Button::DPadLeft => ["\u{2190}"; 3],
            Button::DPadRight => ["\u{2192}"; 3],
            other => [zakuro::button_name(other); 3],
        };
        match self {
            Family::Xbox => xbox,
            Family::PlayStation => playstation,
            Family::Nintendo => nintendo,
        }
    }
}

impl Reader {
    pub fn read(&mut self, ui: &Ui, state: &ShellState) -> Moves {
        let mut moves = Moves::default();
        ui.input(|input| {
            for event in &input.events {
                let egui::Event::Key { key, pressed: true, repeat, .. } = event else { continue };
                self.on_pad = false;
                match key {
                    Key::ArrowUp => moves.vertical -= 1,
                    Key::ArrowDown => moves.vertical += 1,
                    Key::ArrowLeft => moves.change -= 1,
                    Key::ArrowRight => moves.change += 1,
                    Key::Enter | Key::Space if !repeat => moves.ok = true,
                    Key::Escape if !repeat => moves.back = true,
                    _ => {}
                }
            }
        });
        let (yes, no) = Family::of(state.pad.as_deref().unwrap_or_default()).yes_no();
        for button in &state.pressed {
            self.on_pad = true;
            match button {
                Button::DPadUp => moves.vertical -= 1,
                Button::DPadDown => moves.vertical += 1,
                Button::DPadLeft => moves.change -= 1,
                Button::DPadRight => moves.change += 1,
                Button::Start => moves.ok = true,
                Button::Mode => moves.back = true,
                button if *button == yes => moves.ok = true,
                button if *button == no => moves.back = true,
                _ => {}
            }
        }
        let (vertical, change) = self.stick(state.stick, Instant::now());
        moves.vertical += vertical;
        moves.change += change;
        moves
    }

    fn stick(&mut self, [x, y]: [f32; 2], now: Instant) -> (i32, i32) {
        let lean = if y.abs() > 0.6 && y.abs() >= x.abs() {
            (-y.signum() as i32, 0)
        } else if x.abs() > 0.6 {
            (0, x.signum() as i32)
        } else {
            (0, 0)
        };
        let wait = if lean != self.leaning { Duration::from_millis(400) } else { Duration::from_millis(120) };
        let due = lean != self.leaning || self.again.is_some_and(|again| now >= again);
        self.leaning = lean;
        if lean == (0, 0) {
            self.again = None;
        } else if due {
            self.on_pad = true;
            self.again = Some(now + wait);
            return lean;
        }
        (0, 0)
    }
}

/// The row after moving, going round.
pub fn step(at: usize, by: i32, count: usize) -> usize {
    if count == 0 {
        return 0;
    }
    (at as i64 + i64::from(by)).rem_euclid(count as i64) as usize
}

/// A row: its words, and its value when it holds one.
pub struct Row {
    pub label: String,
    pub value: Option<String>,
    /// Left and right change the value; otherwise the row is picked to change it.
    pub turns: bool,
    /// A heart before the words.
    pub heart: bool,
}

pub enum Hit {
    /// The row was picked.
    Pick(usize),
    /// Its value goes back or forward.
    Change(usize, i32),
    /// The card that asks for support.
    Support,
}

pub struct Page<'a> {
    pub over: String,
    pub title: &'a str,
    pub rows: &'a [Row],
    pub panel_title: &'a str,
    pub panel: &'a str,
    /// Work going on: how far it is, or nothing known yet.
    pub progress: Option<Option<f32>>,
    /// Key and what it does.
    pub prompts: &'a [(&'a str, &'a str)],
    pub device: &'a str,
    /// The game shows through.
    pub over_game: bool,
    /// The card that asks for support: its title and its words.
    pub support: Option<(&'a str, &'a str)>,
}

/// Draws a page, moves the selection, and tells what was done.
pub fn show(ui: &mut Ui, page: &Page, at: &mut usize, moves: Moves) -> Option<Hit> {
    let all = ui.max_rect();
    let wide = all.width() > all.height() * 1.15;
    let s = if wide { (all.height() / 720.0).min(all.width() / 1100.0) } else { (all.width() / 520.0).min(all.height() / 760.0) }.clamp(0.4, 3.0);
    let painter = ui.painter().clone();

    let back = if page.over_game { BACKGROUND.gamma_multiply(0.90) } else { BACKGROUND };
    painter.rect_filled(all, 0.0, back);
    if !page.over_game {
        let mut x = all.left() - all.height() * 0.45;
        while x < all.right() {
            painter.line_segment([pos2(x, all.bottom()), pos2(x + all.height() * 0.45, all.top())], Stroke::new(1.5 * s, STRIPE));
            x += 96.0 * s;
        }
    }
    painter.rect_filled(Rect::from_min_size(all.min, vec2(5.0 * s, all.height())), 0.0, ACCENT);

    let margin = if wide { 72.0 * s } else { 32.0 * s };
    let left = all.left() + margin;
    let font = |size: f32| FontId::proportional(size * s);
    let mut y = all.top() + if wide { 64.0 * s } else { 36.0 * s };
    painter.text(pos2(left, y), Align2::LEFT_TOP, &page.over, font(15.0), DIM);
    y += 24.0 * s;
    painter.text(pos2(left, y), Align2::LEFT_TOP, page.title, font(54.0), TEXT);
    y += 104.0 * s;

    let menu_width = if wide { all.width() * 0.46 - margin } else { all.width() - margin * 2.0 };
    let bottom = all.bottom() - 84.0 * s;
    // rows shrink a little to fit, past that the list scrolls
    let row_height = (52.0 * s).min((bottom - y) / page.rows.len().max(1) as f32).max(38.0 * s);
    let shown = (((bottom - y) / row_height + 0.01) as usize).clamp(1, page.rows.len().max(1));
    let last_first = page.rows.len() - shown.min(page.rows.len());
    let place = ui.id().with(("first row", page.title));
    let (mut first, mut slid) = ui.data(|data| data.get_temp::<(usize, f32)>(place)).unwrap_or_default();

    if moves.vertical != 0 {
        *at = step(*at, moves.vertical, page.rows.len());
    }
    *at = (*at).min(page.rows.len().saturating_sub(1));
    let mut hit = None;
    let moved = ui.input(|input| input.pointer.delta() != egui::Vec2::ZERO || input.pointer.any_pressed());
    if last_first > 0 {
        // the wheel, or a finger dragging the list
        let list = Rect::from_min_size(pos2(left - 10.0 * s, y), vec2(menu_width + 10.0 * s, row_height * shown as f32));
        let dragged = ui.interact(list, ui.id().with("list"), Sense::DRAG).drag_delta().y;
        slid += dragged + if ui.rect_contains_pointer(list) { ui.input(|input| input.smooth_scroll_delta().y) } else { 0.0 };
        let by = (slid / row_height) as i64;
        if by != 0 {
            slid -= by as f32 * row_height;
            first = (first as i64 - by).clamp(0, last_first as i64) as usize;
            *at = (*at).clamp(first, first + shown - 1);
        }
        let middle = left - 24.0 * s;
        if first > 0 {
            arrow(&painter, pos2(middle, y + row_height * 0.44), -7.0 * s);
        }
        if first < last_first {
            arrow(&painter, pos2(middle, y + row_height * (shown as f32 - 0.56)), 7.0 * s);
        }
    }
    first = first.max((*at + 1).saturating_sub(shown)).min(*at).min(last_first);
    ui.data_mut(|data| data.insert_temp(place, (first, slid)));
    for (index, row) in page.rows.iter().enumerate().skip(first).take(shown) {
        let rect = Rect::from_min_size(pos2(left - 10.0 * s, y + row_height * (index - first) as f32), vec2(menu_width + 10.0 * s, row_height * 0.88));
        let response = ui.interact(rect, ui.id().with(("row", index)), Sense::CLICK);
        if moved && response.contains_pointer() {
            *at = index;
        }
        let chosen = *at == index;
        if chosen {
            painter.rect_filled(rect, 8.0 * s, ACCENT);
        }
        let color = if chosen { Color32::WHITE } else { TEXT };
        let mut words = left + 12.0 * s;
        if row.heart {
            heart(&painter, pos2(words + 10.0 * s, rect.center().y), 20.0 * s, if chosen { Color32::WHITE } else { HEART });
            words += 30.0 * s;
        }
        painter.text(pos2(words, rect.center().y), Align2::LEFT_CENTER, &row.label, font(22.0), color);
        let arrows = rect.right() - 210.0 * s;
        if let Some(value) = &row.value {
            let middle = (arrows + rect.right()) / 2.0;
            fit(&painter, pos2(middle, rect.center().y), value, 19.0 * s, 156.0 * s, if chosen { Color32::WHITE } else { DIM });
            if chosen && row.turns {
                triangle(&painter, pos2(arrows + 14.0 * s, rect.center().y), -6.0 * s);
                triangle(&painter, pos2(rect.right() - 14.0 * s, rect.center().y), 6.0 * s);
            }
        }
        if response.clicked() {
            let click = response.interact_pointer_pos().unwrap_or(rect.center());
            hit = Some(match row.turns {
                true if click.x > arrows && click.x < arrows + 60.0 * s => Hit::Change(index, -1),
                true => Hit::Change(index, 1),
                false => Hit::Pick(index),
            });
        } else if chosen && row.turns && (moves.change != 0 || moves.ok) {
            hit = Some(Hit::Change(index, if moves.change < 0 { -1 } else { 1 }));
        } else if chosen && !row.turns && moves.ok {
            hit = Some(Hit::Pick(index));
        }
    }

    if !(page.panel_title.is_empty() && page.panel.is_empty()) {
        let after = y + row_height * shown as f32 + 12.0 * s;
        let card = if wide {
            Rect::from_min_max(pos2(all.left() + all.width() * 0.52, y), pos2(all.right() - margin, bottom - 12.0 * s))
        } else {
            Rect::from_min_max(pos2(left, after), pos2(all.right() - margin, bottom - 12.0 * s))
        };
        if card.height() > 70.0 * s {
            painter.rect(card, 12.0 * s, CARD, Stroke::new(1.0, EDGE), egui::StrokeKind::Inside);
            let inside = card.shrink(24.0 * s);
            let clipped = painter.with_clip_rect(card);
            let title = clipped.layout(page.panel_title.to_owned(), font(22.0), PINK, inside.width());
            let under = inside.top() + title.size().y + 12.0 * s;
            clipped.galley(inside.min, title, PINK);
            let body = clipped.layout(page.panel.to_owned(), font(17.0), TEXT, inside.width());
            let mut free = Rect::from_min_max(pos2(inside.left(), under + body.size().y + 12.0 * s), inside.max);
            clipped.galley(pos2(inside.left(), under), body, TEXT);
            if page.progress.is_some() {
                free.max.y = card.bottom() - 80.0 * s;
            }
            if let Some(words) = page.support {
                // beside a long text there's no room, but then the list is short
                let under_list = Rect::from_min_max(pos2(left - 10.0 * s, y + row_height * shown as f32 + 12.0 * s), pos2(left + menu_width, card.bottom()));
                let clicked = support(ui, &clipped, free, s, words).or_else(|| if wide { support(ui, &painter, under_list, s, words) } else { None });
                if clicked == Some(true) {
                    hit = Some(Hit::Support);
                }
            }
            if let Some(progress) = page.progress {
                bar(&painter, Rect::from_min_max(pos2(inside.left(), card.bottom() - 40.0 * s), pos2(inside.right(), card.bottom() - 24.0 * s)), progress, ui.input(|input| input.time));
                if let Some(part) = progress {
                    painter.text(pos2(inside.right(), card.bottom() - 46.0 * s), Align2::RIGHT_BOTTOM, format!("{:.0}%", part * 100.0), font(15.0), PINK);
                }
            }
        }
    }

    let foot = all.bottom() - 40.0 * s;
    let mut x = left;
    for (key, does) in page.prompts {
        let key = painter.layout_no_wrap((*key).to_owned(), font(15.0), TEXT);
        let cap = Rect::from_min_size(pos2(x, foot - 14.0 * s), vec2(key.size().x + 18.0 * s, 28.0 * s));
        painter.rect(cap, 6.0 * s, KEYCAP, Stroke::new(1.0, EDGE), egui::StrokeKind::Inside);
        painter.galley(cap.center() - key.size() / 2.0, key, TEXT);
        let does = painter.text(pos2(cap.right() + 8.0 * s, foot), Align2::LEFT_CENTER, *does, font(15.0), DIM);
        x = does.right() + 26.0 * s;
    }
    if wide {
        painter.text(pos2(all.right() - margin, foot), Align2::RIGHT_CENTER, page.device, font(15.0), DIM);
    }
    hit
}

/// The card that asks for support, at the bottom of the room and whether it's clicked; None when there isn't enough room.
/// The code is for a phone: in a Steam Deck's game mode a browser is awkward.
fn support(ui: &Ui, painter: &egui::Painter, room: Rect, s: f32, (title, words): (&str, &str)) -> Option<bool> {
    // whole pixels for every module, 3 modules of white around
    let scale = ui.ctx().pixels_per_point();
    let module = (4.0 * s * scale).floor().max(2.0) / scale;
    let (side, pad) = (module * 31.0, 14.0 * s);
    let width = room.width() - side - pad * 3.0;
    if width < 150.0 * s {
        return None;
    }
    let font = |size: f32| FontId::proportional(size * s);
    let title = painter.layout(title.to_owned(), font(19.0), TEXT, width - 28.0 * s);
    let words = painter.layout(words.to_owned(), font(15.0), DIM, width);
    let link = painter.layout("ko-fi.com/gomualbe".to_owned(), font(15.0), PINK, width);
    let tall = title.size().y + words.size().y + link.size().y + 10.0 * s;
    let height = tall.max(side) + pad * 2.0;
    if height > room.height() {
        return None;
    }
    let card = Rect::from_min_max(pos2(room.left(), room.bottom() - height), room.max);
    let response = ui.interact(card, ui.id().with("support"), Sense::CLICK);
    let edge = if response.hovered() { HEART } else { ACCENT };
    painter.rect(card, 10.0 * s, KEYCAP, Stroke::new(1.0, edge), egui::StrokeKind::Inside);

    let snap = |at: f32| (at * scale).round() / scale;
    let corner = pos2(snap(card.right() - pad - side), snap(card.center().y - side / 2.0));
    painter.rect_filled(Rect::from_min_size(corner, vec2(side, side)), 0.0, Color32::WHITE);
    for (y, row) in SUPPORT_CODE.iter().enumerate() {
        for x in (0..25).filter(|x| row >> (24 - x) & 1 == 1) {
            let at = corner + vec2((x + 3) as f32, (y + 3) as f32) * module;
            painter.rect_filled(Rect::from_min_size(at, vec2(module, module)), 0.0, Color32::BLACK);
        }
    }

    let left = card.left() + pad;
    let mut y = card.center().y - tall / 2.0;
    heart(painter, pos2(left + 9.0 * s, y + 13.0 * s), 18.0 * s, HEART);
    for (galley, at, gap) in [(title, left + 28.0 * s, 6.0 * s), (words, left, 4.0 * s), (link, left, 0.0)] {
        let next = y + galley.size().y + gap;
        painter.galley(pos2(at, y), galley, TEXT);
        y = next;
    }
    Some(response.clicked())
}

/// A heart this wide.
fn heart(painter: &egui::Painter, center: Pos2, width: f32, color: Color32) {
    let r = width / 32.0;
    let edge = |at: usize| {
        let t = at as f32 / 48.0 * std::f32::consts::TAU;
        center + vec2(16.0 * t.sin().powi(3), -(13.0 * t.cos() - 5.0 * (2.0 * t).cos() - 2.0 * (3.0 * t).cos() - (4.0 * t).cos())) * r
    };
    // not convex, but every point of its edge is seen from the center
    let mut mesh = egui::Mesh::default();
    mesh.colored_vertex(center, color);
    for at in 0..=48 {
        mesh.colored_vertex(edge(at), color);
        if at > 0 {
            mesh.add_triangle(0, at as u32, at as u32 + 1);
        }
    }
    painter.add(egui::Shape::mesh(mesh));
    // smooths the edge, open at the point: a corner that sharp would stick out
    painter.add(egui::Shape::line((25..72).map(edge).collect(), Stroke::new(1.0, color)));
}

/// Text centered there, smaller when it's wider than there's room.
fn fit(painter: &egui::Painter, center: Pos2, text: &str, size: f32, width: f32, color: Color32) {
    let mut galley = painter.layout_no_wrap(text.to_owned(), FontId::proportional(size), color);
    if galley.size().x > width {
        galley = painter.layout_no_wrap(text.to_owned(), FontId::proportional(size * width / galley.size().x), color);
    }
    painter.galley(center - galley.size() / 2.0, galley, color);
}

/// How far the work is; a piece going back and forth while that's unknown.
fn bar(painter: &egui::Painter, room: Rect, progress: Option<f32>, time: f64) {
    let round = room.height() / 2.0;
    painter.rect_filled(room, round, KEYCAP);
    let (from, to) = match progress {
        Some(part) => (0.0, part.clamp(0.0, 1.0)),
        None => {
            let at = (time * 0.6).rem_euclid(2.0) as f32;
            let at = 0.8 * if at > 1.0 { 2.0 - at } else { at };
            (at, at + 0.2)
        }
    };
    let filled = Rect::from_min_max(pos2(room.left() + room.width() * from, room.top()), pos2(room.left() + room.width() * to, room.bottom()));
    if filled.width() >= room.height() {
        painter.rect_filled(filled, round, PINK);
    }
}

/// Up or down: there's more that way.
fn arrow(painter: &egui::Painter, center: Pos2, reach: f32) {
    let half = reach.abs();
    let points = vec![center + vec2(0.0, reach), center + vec2(half, -reach * 0.6), center + vec2(-half, -reach * 0.6)];
    painter.add(egui::Shape::convex_polygon(points, PINK, Stroke::NONE));
}

fn triangle(painter: &egui::Painter, center: Pos2, reach: f32) {
    let half = reach.abs();
    let points = vec![center + vec2(reach, 0.0), center + vec2(-reach * 0.6, half), center + vec2(-reach * 0.6, -half)];
    painter.add(egui::Shape::convex_polygon(points, Color32::WHITE, Stroke::NONE));
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Where a click hits the card, looking over the whole window; each click is two frames, as from a mouse.
    fn support_clicks(panel: &str, progress: Option<Option<f32>>) -> Vec<Pos2> {
        let ctx = egui::Context::default();
        let rows = [Row { label: "Cancel".into(), value: None, turns: false, heart: false }];
        let window = Rect::from_min_size(Pos2::ZERO, vec2(1200.0, 720.0));
        let frame = |events| {
            let page = Page {
                over: String::new(), title: "Title", rows: &rows, panel_title: "Panel", panel, progress,
                prompts: &[], device: "Mouse", over_game: false, support: Some(("Like it?", "Buy me a coffee.")),
            };
            let mut hit = None;
            let input = egui::RawInput { events, screen_rect: Some(window), ..Default::default() };
            let _ = ctx.run_ui(input, |ui| hit = show(ui, &page, &mut 0, Moves::default()));
            matches!(hit, Some(Hit::Support))
        };
        let mut found = Vec::new();
        frame(vec![]);
        for x in (0..1200).step_by(100) {
            for y in (0..720).step_by(40) {
                let pos = pos2(x as f32, y as f32);
                let button = |pressed| egui::Event::PointerButton { pos, button: egui::PointerButton::Primary, pressed, modifiers: egui::Modifiers::NONE };
                frame(vec![egui::Event::PointerMoved(pos)]);
                let down = frame(vec![button(true)]);
                if frame(vec![button(false)]) || down {
                    found.push(pos);
                }
            }
        }
        found
    }

    #[test]
    fn a_click_on_the_card_asks_for_support() {
        // in the panel, above the progress bar
        let there = support_clicks("Short.", Some(Some(0.5)));
        assert!(!there.is_empty() && there.iter().all(|at| at.x > 600.0), "{there:?}");
        // the panel is full: under the list
        let there = support_clicks(&"A long text that fills the panel. ".repeat(14), Some(None));
        assert!(!there.is_empty() && there.iter().all(|at| at.x < 600.0), "{there:?}");
    }

    #[test]
    fn the_selection_goes_round() {
        assert_eq!(step(0, -1, 4), 3);
        assert_eq!(step(3, 1, 4), 0);
        assert_eq!(step(1, 1, 4), 2);
        assert_eq!(step(0, 1, 0), 0);
    }

    #[test]
    fn controllers_go_by_their_own_names() {
        let named = |name| Family::of(name).name(Button::South);
        assert_eq!(named("Xbox Wireless Controller"), "A");
        assert_eq!(named("Microsoft X-Box 360 pad 0"), "A");
        assert_eq!(named("Sony Interactive Entertainment DualSense Wireless Controller"), "\u{d7}");
        assert_eq!(named("Wireless Controller"), "\u{d7}");
        assert_eq!(named("Pro Controller"), "B");
        assert_eq!(named(""), "A");
        // yes is what says A on every pad that has one
        assert_eq!(Family::Nintendo.name(Family::Nintendo.yes_no().0), "A");
        assert_eq!(Family::Xbox.name(Family::Xbox.yes_no().0), "A");
    }

    #[test]
    fn a_held_stick_moves_once_then_repeats() {
        let mut reader = Reader::default();
        let start = Instant::now();
        let at = |ms| start + Duration::from_millis(ms);
        assert_eq!(reader.stick([0.0, -1.0], at(0)), (1, 0));
        assert_eq!(reader.stick([0.0, -1.0], at(300)), (0, 0));
        assert_eq!(reader.stick([0.0, -1.0], at(401)), (1, 0));
        assert_eq!(reader.stick([0.0, -1.0], at(450)), (0, 0));
        assert_eq!(reader.stick([0.0, -1.0], at(530)), (1, 0));
        assert_eq!(reader.stick([0.0, 0.0], at(540)), (0, 0));
        assert_eq!(reader.stick([1.0, 0.0], at(550)), (0, 1));
    }
}
