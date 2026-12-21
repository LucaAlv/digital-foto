#pragma once
#include <cstdint>
#include <optional>
#include <vector>
#include "button_action.h"
#include "button_press.h"
#include "check_in.h"
#include "frame_state.h"
#include "local_stock.h"
#include "schedule.h"

// One wake-up from start to sleep: carry out a press, check in, fill the Local
// Stock, change the picture.
namespace wake_up {

// Todo 14 tells mains from battery.
constexpr schedule::Power kPower = schedule::Power::Mains;

struct KeyPress {
    button_press::Button button;
    button_press::Press press;
};

// Whether to redraw the Photo on the panel because the notice on it changes.
enum class NoticeRedraw {
    None,
    Now,
    Soon,         // by day, or while the clock is only an estimate
    WhenAllowed,  // by day
};

struct Wake {
    bool powerOn = false;           // power came back, or somebody pressed reset
    std::optional<KeyPress> press;  // the key that woke the Frame
    NoticeRedraw redrawNotice = NoticeRedraw::None;
    bool checkNow = false;  // even if no check is due
};

enum class Download {
    Done,
    Skipped,  // the server has no such Crops; others may still work
    Stopped,  // no connection, no time or no room left; don't try any more
};

// What run() needs from the board.
class Hardware {
public:
    virtual ~Hardware() = default;

    // The clock in Unix seconds. It runs on in deep sleep, but not without
    // power. isTrue: the time came from the server and is not an estimate.
    virtual std::int64_t now() = 0;
    virtual void setClock(std::int64_t utc, bool isTrue) = 0;
    virtual bool isClockTrue() = 0;

    // Replaces the state in flash. False if that failed.
    virtual bool saveState(const std::vector<std::uint8_t>& bytes) = 0;

    // Draws a stocked Photo; the panel is done when this returns. False if the
    // panel still shows the old picture.
    virtual bool draw(const button_action::Drawing& drawing) = 0;
    // The same without any Photo, for a notice on an empty panel.
    virtual bool drawBlank(canvas::Orientation orientation) = 0;
    // The press that woke the Frame has been carried out.
    virtual void pressDone() = 0;

    // The complete Photos in flash, and deleting whatever else lies there.
    virtual std::vector<local_stock::Photo> stocked() = 0;
    virtual void tidyStock() = 0;
    virtual void removeFromStock(PhotoId photo) = 0;

    // Connects and checks in. showing: the Photo on the panel. Nothing without
    // a good reply.
    virtual std::optional<check_in::Reply> checkIn(std::optional<PhotoId> showing) = 0;
    // Puts both Crops next to the stock, and addToStock() then moves them in,
    // in place of an older version. Until then the stock is as it was.
    virtual Download download(const check_in::Photo& photo) = 0;
    virtual bool addToStock(PhotoId photo) = 0;
    virtual void disconnect() = 0;
};

// Returns how many seconds to sleep, at least 1. The state is saved whenever
// losing the power would otherwise lose something.
std::int64_t run(const Wake& wake, frame_state::State& state, Hardware& hardware);

}  // namespace wake_up
