#include "wake_up.h"
#include <algorithm>
#include "local_time.h"

namespace wake_up {

namespace {
class Run {
public:
    Run(frame_state::State& state, Hardware& hardware)
        : state_(state),
          hardware_(hardware),
          saved_(frame_state::save(state)),
          stocked_(hardware.stocked()) {}

    std::int64_t run(Wake wake) {
        power_ = wake.power;
        estimateClock();
        if (wake.press) carryOut(*wake.press);
        // Somebody waits for this one, and the downloads can take minutes.
        if (!drew_ && wake.redrawNotice == NoticeRedraw::Now) {
            if (isChangeDue(wake, /*checked=*/false)) drawNext();
            if (!drew_) redrawShown();
        }
        if (wake.judgePower) wake.judgePower(wake);
        power_ = wake.power;
        const bool check = isCheckDue(wake);
        if (check) checkIn();
        if (isChangeDue(wake, check)) drawNext();
        if (!drew_ && (mayRedrawNotice(wake) || mayRedrawIcon(wake))) redrawShown();
        save();
        return secondsToSleep();
    }

private:
    // Without power the clock stood still. The last thing the Frame did is the
    // best guess until the server tells the time.
    void estimateClock() {
        if (hardware_.isClockTrue()) return;
        const std::int64_t atLeast = std::max(state_.lastCheck, state_.lastChange);
        if (hardware_.now() < atLeast) hardware_.setClock(atLeast, /*isTrue=*/false);
    }

    schedule::WakePlan planWake() {
        const auto local = [&](std::int64_t utc) {
            return local_time::toLocal(utc, state_.timezone);
        };
        return schedule::planWake(local(hardware_.now()), power_, state_.schedule,
                                  local(state_.lastCheck), local(state_.lastChange));
    }

    // Day and night follow the clock, so one that may be wrong must not keep the
    // Frame from asking for the time.
    std::int64_t nextAttempt() const {
        const schedule::Values& values = state_.schedule;
        return state_.lastCheck + (power_ == schedule::Power::Mains ? values.checkEveryOnMains
                                                                    : values.checkEveryOnBattery);
    }

    bool isCheckDue(const Wake& wake) {
        if (wake.checkNow) return true;
        if (hardware_.isClockTrue()) return planWake().check;
        return wake.powerOn || hardware_.now() >= nextAttempt();
    }

    // For a notice that nobody waits for. With an estimated clock the night may be
    // hours off.
    bool mayRedrawNotice(const Wake& wake) {
        if (mustSpareBattery(wake)) return false;
        const NoticeRedraw redraw = wake.redrawNotice;
        if (redraw == NoticeRedraw::Soon && !hardware_.isClockTrue()) return true;
        return (redraw == NoticeRedraw::Soon || redraw == NoticeRedraw::WhenAllowed) &&
               planWake().mayRedraw;
    }

    // The icon alone isn't worth a blank picture.
    bool mayRedrawIcon(const Wake& wake) {
        return wake.redrawIcon && state_.onPanel && planWake().mayRedraw;
    }

    // Whether the last redraw was cut short and the battery is low. It was probably
    // too much then, and trying again at every wake-up would empty the battery.
    bool mustSpareBattery(const Wake& wake) const {
        return wake.batteryLow && !state_.onPanel && wake.redrawNotice != NoticeRedraw::Now;
    }

    // Whether the Frame changes the picture by itself. A New Photo comes with a
    // check, so several of them appear one interval apart.
    bool isChangeDue(const Wake& wake, bool checked) {
        // Without a current Photo no redraw of one was cut short: the first may be tried.
        if (mustSpareBattery(wake) && state_.slideshow.current()) return false;
        // Even at night. But not right after a crash, which the redraw may have
        // caused: then the clock isn't true, and no check is due yet.
        if (!state_.onPanel) return checked || hardware_.isClockTrue();
        const schedule::WakePlan plan = planWake();
        if (!plan.mayRedraw) return false;
        if (!state_.slideshow.has(*state_.onPanel)) return true;  // it was deleted
        if (wake.press) return false;  // leave the Photo somebody just picked
        return plan.changeSlideshow ||
               (checked && state_.slideshow.hasNewPhoto(stockedIds()));
    }

    std::int64_t secondsToSleep() {
        const std::int64_t now = hardware_.now();
        if (!hardware_.isClockTrue()) return std::max<std::int64_t>(nextAttempt() - now, 1);
        const schedule::WakePlan plan = planWake();
        if (plan.check) return 1;  // it came due during the redraw
        const auto secondsLeft = [&](std::int64_t utc) {
            return plan.wakeAt - local_time::toLocal(utc, state_.timezone);
        };
        // If the clocks change on the way, this is an hour off at first.
        std::int64_t seconds = secondsLeft(now);
        seconds += secondsLeft(now + seconds);
        return std::max<std::int64_t>(seconds, 1);
    }

    void save() {
        auto bytes = frame_state::save(state_);
        if (bytes != saved_ && hardware_.saveState(bytes)) saved_ = std::move(bytes);
    }

    std::vector<PhotoId> stockedIds() const {
        std::vector<PhotoId> ids;
        for (const local_stock::Photo& photo : stocked_) ids.push_back(photo.id);
        return ids;
    }

    void carryOut(const KeyPress& key) {
        const Slideshow before = state_.slideshow;
        const canvas::Orientation orientationBefore = state_.orientation;
        const std::int64_t lastChangeBefore = state_.lastChange;
        const auto drawing = button_action::apply(key.button, key.press, state_.slideshow,
                                                  state_.orientation, stockedIds());
        const bool turned = drawing && state_.onPanel == drawing->photo;
        if (drawing && !draw(*drawing, before)) state_.orientation = orientationBefore;
        if (turned) state_.lastChange = lastChangeBefore;  // still the same Photo
        hardware_.pressDone();
        save();
    }

    void drawNext() {
        const Slideshow before = state_.slideshow;
        // A redraw was cut short: finish it, or its Photo would be skipped.
        if (!state_.onPanel && before.current() &&
            draw({*before.current(), state_.orientation}, before)) {
            return;
        }
        if (const auto photo = state_.slideshow.next(stockedIds())) {
            draw({*photo, state_.orientation}, before);
        }
    }

    // Draws the shown Photo again, for the notice or the battery icon only.
    void redrawShown() {
        if (!state_.onPanel) {
            hardware_.drawBlank(state_.orientation);
            return;
        }
        const std::int64_t lastChangeBefore = state_.lastChange;
        draw({*state_.onPanel, state_.orientation}, Slideshow(state_.slideshow));
        state_.lastChange = lastChangeBefore;
    }

    bool draw(const button_action::Drawing& drawing, const Slideshow& before) {
        // If the power goes during the redraw, the panel shows neither picture.
        const std::optional<PhotoId> onPanelBefore = state_.onPanel;
        state_.onPanel.reset();
        save();
        if (!hardware_.draw(drawing)) {
            state_.onPanel = onPanelBefore;
            state_.slideshow.couldNotDraw(before);
            return false;
        }
        state_.onPanel = drawing.photo;
        state_.lastChange = hardware_.now();
        drew_ = true;
        return true;
    }

    void checkIn() {
        // Counts even if it fails or crashes, so that it isn't tried at once again.
        state_.lastCheck = hardware_.now();
        save();
        hardware_.tidyStock();
        if (const auto reply = hardware_.checkIn(power_, state_.onPanel)) {
            takeOver(*reply);
            save();
            fillStock(reply->photos);
        }
        hardware_.disconnect();
    }

    void takeOver(const check_in::Reply& reply) {
        hardware_.setClock(reply.time, /*isTrue=*/true);
        state_.lastCheck = reply.time;
        state_.lastChange = std::min(state_.lastChange, reply.time);
        state_.schedule = reply.schedule;
        state_.timezone = reply.timezone;
        std::vector<PhotoId> photos;
        for (const check_in::Photo& photo : reply.photos) photos.push_back(photo.id);
        state_.slideshow.sync(photos);
    }

    void fillStock(const std::vector<check_in::Photo>& photos) {
        std::vector<local_stock::Photo> existing;
        for (const check_in::Photo& photo : photos) existing.push_back({photo.id, photo.version});
        const local_stock::Plan plan =
            local_stock::plan(existing, stocked_, state_.slideshow.needed());

        std::vector<PhotoId> surplus;  // the least important first
        for (PhotoId id : plan.remove) {
            if (state_.slideshow.has(id)) {
                surplus.push_back(id);
            } else {
                remove(id);
            }
        }
        auto nextSurplus = surplus.begin();
        for (PhotoId id : plan.download) {
            const auto photo = std::find_if(photos.begin(), photos.end(),
                                            [&](const check_in::Photo& p) { return p.id == id; });
            const Download result = hardware_.download(*photo);
            if (result == Download::Stopped) return;
            const auto older = findStocked(id);
            const bool isNew = older == stocked_.end();
            if (result == Download::Skipped) {
                if (isNew) state_.slideshow.skipThisRound(id);
                continue;
            }
            // Only now that the download is complete does another Photo make room.
            while (isNew && stocked_.size() >= local_stock::kCapacity &&
                   nextSurplus != surplus.end()) {
                remove(*nextSurplus++);
            }
            if (!hardware_.addToStock(id)) {
                stocked_ = hardware_.stocked();  // the older version may be gone
                return;
            }
            if (isNew) {
                stocked_.push_back({id, photo->version});
            } else {
                older->version = photo->version;
            }
        }
    }

    std::vector<local_stock::Photo>::iterator findStocked(PhotoId id) {
        return std::find_if(stocked_.begin(), stocked_.end(),
                            [&](const local_stock::Photo& photo) { return photo.id == id; });
    }

    void remove(PhotoId id) {
        hardware_.removeFromStock(id);
        stocked_.erase(findStocked(id));
    }

    frame_state::State& state_;
    Hardware& hardware_;
    schedule::Power power_ = schedule::Power::Mains;
    bool drew_ = false;                // on this wake-up
    std::vector<std::uint8_t> saved_;  // what is in flash
    std::vector<local_stock::Photo> stocked_;
};
}  // namespace

std::int64_t run(const Wake& wake, frame_state::State& state, Hardware& hardware) {
    return Run(state, hardware).run(wake);
}

}  // namespace wake_up
