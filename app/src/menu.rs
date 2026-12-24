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
        for button in &state.pressed {
            self.on_pad = true;
            match button {
                Button::DPadUp => moves.vertical -= 1,
                Button::DPadDown => moves.vertical += 1,
                Button::DPadLeft => moves.change -= 1,
                Button::DPadRight => moves.change += 1,
                Button::South | Button::Start => moves.ok = true,
                Button::East | Button::Mode => moves.back = true,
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
    pub label: &'static str,
    pub value: Option<String>,
}

pub enum Hit {
    /// The row was picked.
    Pick(usize),
    /// Its value goes back or forward.
    Change(usize, i32),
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
    let row_height = (52.0 * s).min((bottom - y) / page.rows.len().max(1) as f32);

    if moves.vertical != 0 {
        *at = step(*at, moves.vertical, page.rows.len());
    }
    *at = (*at).min(page.rows.len().saturating_sub(1));
    let mut hit = None;
    let moved = ui.input(|input| input.pointer.delta() != egui::Vec2::ZERO || input.pointer.any_pressed());
    for (index, row) in page.rows.iter().enumerate() {
        let rect = Rect::from_min_size(pos2(left - 10.0 * s, y + row_height * index as f32), vec2(menu_width + 10.0 * s, row_height * 0.88));
        let response = ui.interact(rect, ui.id().with(("row", index)), Sense::CLICK);
        if moved && response.contains_pointer() {
            *at = index;
        }
        let chosen = *at == index;
        if chosen {
            painter.rect_filled(rect, 8.0 * s, ACCENT);
        }
        let color = if chosen { Color32::WHITE } else { TEXT };
        painter.text(pos2(left + 12.0 * s, rect.center().y), Align2::LEFT_CENTER, row.label, font(22.0), color);
        let arrows = rect.right() - 210.0 * s;
        if let Some(value) = &row.value {
            let middle = (arrows + rect.right()) / 2.0;
            fit(&painter, pos2(middle, rect.center().y), value, 19.0 * s, 156.0 * s, if chosen { Color32::WHITE } else { DIM });
            if chosen {
                triangle(&painter, pos2(arrows + 14.0 * s, rect.center().y), -6.0 * s);
                triangle(&painter, pos2(rect.right() - 14.0 * s, rect.center().y), 6.0 * s);
            }
        }
        if response.clicked() {
            let click = response.interact_pointer_pos().unwrap_or(rect.center());
            hit = Some(match row.value {
                Some(_) if click.x > arrows && click.x < arrows + 60.0 * s => Hit::Change(index, -1),
                Some(_) => Hit::Change(index, 1),
                None => Hit::Pick(index),
            });
        } else if chosen && row.value.is_some() && (moves.change != 0 || moves.ok) {
            hit = Some(Hit::Change(index, if moves.change < 0 { -1 } else { 1 }));
        } else if chosen && row.value.is_none() && moves.ok {
            hit = Some(Hit::Pick(index));
        }
    }

    if !(page.panel_title.is_empty() && page.panel.is_empty()) {
        let after = y + row_height * page.rows.len() as f32 + 12.0 * s;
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
            clipped.galley(pos2(inside.left(), under), body, TEXT);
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

fn triangle(painter: &egui::Painter, center: Pos2, reach: f32) {
    let half = reach.abs();
    let points = vec![center + vec2(reach, 0.0), center + vec2(-reach * 0.6, half), center + vec2(-reach * 0.6, -half)];
    painter.add(egui::Shape::convex_polygon(points, Color32::WHITE, Stroke::NONE));
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_selection_goes_round() {
        assert_eq!(step(0, -1, 4), 3);
        assert_eq!(step(3, 1, 4), 0);
        assert_eq!(step(1, 1, 4), 2);
        assert_eq!(step(0, 1, 0), 0);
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
