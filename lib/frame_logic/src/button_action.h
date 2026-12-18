#pragma once
#include <optional>
#include "button_press.h"
#include "canvas.h"
#include "slideshow.h"

// What a button press does to the Frame.
namespace button_action {

struct Drawing {
    PhotoId photo;
    canvas::Orientation orientation;
};

// Carries out the press on the Slideshow and the Orientation, and returns what
// to draw. Nothing if the picture stays as it is, so the Frame can skip the
// redraw. stocked: the Photos in the Local Stock.
std::optional<Drawing> apply(button_press::Button button, button_press::Press press,
                             Slideshow& slideshow, canvas::Orientation& orientation,
                             const std::vector<PhotoId>& stocked);

}  // namespace button_action
