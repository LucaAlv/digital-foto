#include "button_action.h"

namespace button_action {

using button_press::Button;
using button_press::Press;
using canvas::Orientation;

std::optional<Drawing> apply(Button button, Press press, Slideshow& slideshow,
                             Orientation& orientation, const std::vector<PhotoId>& stocked) {
    // Holding Orientation is for Setup Mode (todo 15), not for the picture.
    if (press == Press::Hold) return std::nullopt;

    std::optional<PhotoId> photo;
    switch (button) {
        case Button::Back:
            photo = slideshow.back();
            break;
        case Button::Next:
            photo = slideshow.next(stocked);
            break;
        case Button::Orientation:
            orientation = orientation == Orientation::Landscape ? Orientation::Portrait
                                                                : Orientation::Landscape;
            photo = slideshow.current();
            if (!photo) photo = slideshow.next(stocked);
            break;
    }
    if (!photo) return std::nullopt;
    return Drawing{*photo, orientation};
}

}  // namespace button_action
