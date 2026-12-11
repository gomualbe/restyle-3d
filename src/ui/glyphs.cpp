#include "ui/glyphs.hpp"

namespace fab {

const char* glyph_for(Btn b, Device d, ButtonLayout layout) {
    switch (d) {
        case Device::Keyboard:
            switch (b) {
                case Btn::A:      return "L";
                case Btn::B:      return "K";
                case Btn::X:      return "I";
                case Btn::Y:      return "J";
                case Btn::Select: return "Backspace";
                case Btn::Start:  return "Return";
                case Btn::Right:  return "Right";
                case Btn::Left:   return "Left";
                case Btn::Up:     return "Up";
                case Btn::Down:   return "Down";
                case Btn::L:      return "Q";
                case Btn::R:      return "E";
            }
            break;

        case Device::Xbox:
            switch (b) {
                case Btn::A: return layout == ButtonLayout::Positional ? "B" : "A";
                case Btn::B: return layout == ButtonLayout::Positional ? "A" : "B";
                case Btn::X: return layout == ButtonLayout::Positional ? "Y" : "X";
                case Btn::Y: return layout == ButtonLayout::Positional ? "X" : "Y";
                case Btn::Select: return "Select";
                case Btn::Start:  return "Start";
                case Btn::Right:  return "Right";
                case Btn::Left:   return "Left";
                case Btn::Up:     return "Up";
                case Btn::Down:   return "Down";
                case Btn::L:      return "L";
                case Btn::R:      return "R";
            }
            break;

        case Device::PlayStation:
            switch (b) {
                case Btn::A: return layout == ButtonLayout::Positional ? "Circle" : "Cross";
                case Btn::B: return layout == ButtonLayout::Positional ? "Cross" : "Circle";
                case Btn::X: return layout == ButtonLayout::Positional ? "Triangle" : "Square";
                case Btn::Y: return layout == ButtonLayout::Positional ? "Square" : "Triangle";
                case Btn::Select: return "Select";
                case Btn::Start:  return "Start";
                case Btn::Right:  return "Right";
                case Btn::Left:   return "Left";
                case Btn::Up:     return "Up";
                case Btn::Down:   return "Down";
                case Btn::L:      return "L";
                case Btn::R:      return "R";
            }
            break;

        case Device::Generic:
            switch (b) {
                case Btn::A: return "A";
                case Btn::B: return "B";
                case Btn::X: return "X";
                case Btn::Y: return "Y";
                case Btn::Select: return "Select";
                case Btn::Start:  return "Start";
                case Btn::Right:  return "Right";
                case Btn::Left:   return "Left";
                case Btn::Up:     return "Up";
                case Btn::Down:   return "Down";
                case Btn::L:      return "L";
                case Btn::R:      return "R";
            }
            break;
    }

    return "?";
}

}  // namespace fab
