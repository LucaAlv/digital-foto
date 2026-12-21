#include "setup_session.h"
#include <algorithm>
#include <utility>

namespace setup_session {

using setup_form::Status;
using setup_mode::Change;
using setup_mode::TryResult;
using wake_up::NoticeRedraw;
using wake_up::Wake;

namespace {
constexpr std::int64_t kRetryHotspotSeconds = 60;

Status::Kind kindOf(TryResult result) {
    switch (result) {
        case TryResult::WrongPassword: return Status::Kind::WrongPassword;
        case TryResult::NotFound: return Status::Kind::NotFound;
        default: return Status::Kind::Failed;
    }
}

class Session {
public:
    Session(bool crashed, setup_mode::Record& record, schedule::Power power, Hardware& hardware)
        : crashed_(crashed),
          record_(record),
          power_(power),
          hardware_(hardware),
          saved_(setup_mode::save(record)) {}

    std::int64_t run(Wake wake) {
        if (crashed_) {
            changed(setup_mode::onCrash(record_, hardware_.secondsNow()), "the second crash");
        } else if (wake.press) {
            onKey(*wake.press);
        }
        while (true) {
            const Change change = pass(wake);
            if (crashed_) break;
            wake = {};
            if (change != Change::None) continue;  // for the notice
            if (!record_.active) break;
            wake = serve();
        }
        return secondsToSleep();
    }

private:
    Change pass(Wake wake) {
        // After a crash the notice waits for the next wake-up. See run().
        if (!crashed_) wake.redrawNotice = setup_mode::noticeRedraw(record_, byPerson_);
        byPerson_ = false;
        // Before the redraw: if the power goes meanwhile, the record says that the
        // notice on the panel isn't right.
        save();
        hardware_.feedWatchdog();
        // A restart into an update would lose the redraw somebody waits for.
        if (!record_.active && wake.redrawNotice != NoticeRedraw::Now) {
            hardware_.updateIfDue(wake);
            hardware_.feedWatchdog();
        }
        const Pass result = hardware_.runPass(wake);
        hardware_.feedWatchdog();
        passSeconds_ = result.seconds;

        const std::int64_t now = hardware_.secondsNow();
        setup_mode::noteWifi(record_, now, result.wifi, result.checkEvery);
        const Change change =
            setup_mode::afterWake(record_, now, power_, result.wifi, hardware_.random());
        changed(change, change == Change::Started ? "no Wi-Fi for an hour"
                        : result.wifi == setup_mode::WifiOutcome::Joined ? "the Wi-Fi is back"
                                                                         : "its time is up");
        save();
        return change;
    }

    // Until the next pass, which gets what this returns.
    Wake serve() {
        const std::int64_t passAt = hardware_.secondsNow() + passSeconds_;
        auto endsAt = sessionEnd();
        hardware_.startServing();
        while (true) {
            const std::int64_t now = hardware_.secondsNow();
            if (now >= passAt || (endsAt && now >= *endsAt)) return {};
            hardware_.feedWatchdog();
            if (!hotspotUp_ && (!hotspotTriedAt_ || now - *hotspotTriedAt_ >= kRetryHotspotSeconds)) {
                startHotspot();
            }
            if (const auto pressed = hardware_.pollKey()) {
                const wake_up::KeyPress key{pressed->button, pressed->press};
                Wake wake;
                if (!onKey(key)) wake.press = key;
                return wake;
            }
            if (const auto details = hardware_.takeSubmitted()) {
                if (takeOver(*details)) {
                    Wake wake;
                    wake.checkNow = true;
                    return wake;
                }
                endsAt = sessionEnd();
            }
        }
    }

    // Whether this was the hold that starts or ends Setup Mode.
    bool onKey(const wake_up::KeyPress& key) {
        if (key.button != button_press::Button::Orientation ||
            key.press != button_press::Press::Hold) {
            return false;
        }
        changed(setup_mode::onHold(record_, hardware_.secondsNow(), hardware_.random()), "a hold");
        byPerson_ = true;
        return true;
    }

    // Whether the Frame now uses these details, and Setup Mode is over.
    bool takeOver(const setup_mode::Details& details) {
        setup_mode::onSubmitted(record_, hardware_.secondsNow());
        const TryResult result = hardware_.tryWifi(details);
        hardware_.feedWatchdog();
        if (result != TryResult::Joined) {
            hardware_.setStatus({kindOf(result), details.name, ""});
            return false;
        }
        stopHotspot();
        const Proof proof = hardware_.proveAndSave(details);
        hardware_.feedWatchdog();
        if (proof == Proof::Saved) {
            changed(setup_mode::onNewWifiJoined(record_), "new Wi-Fi details");
            byPerson_ = true;
            return true;
        }
        hardware_.setStatus({proof == Proof::NoServer ? Status::Kind::NoServer
                                                      : Status::Kind::NotSaved,
                             details.name, ""});
        startHotspot();
        return false;
    }

    // Nothing may talk to the server while the hotspot is on, so it goes off as
    // soon as the session is over.
    void changed(Change change, const char* reason) {
        if (change == Change::None) return;
        hardware_.say(std::string(change == Change::Started ? "Setup Mode starts: "
                                                            : "Setup Mode ends: ") +
                      reason);
        if (change == Change::Ended) {
            stopHotspot();
            hardware_.setStatus({});
        }
    }

    void startHotspot() {
        hotspotTriedAt_ = hardware_.secondsNow();
        hotspotUp_ = hardware_.startHotspot(record_.password);
    }

    void stopHotspot() {
        if (hotspotUp_) hardware_.stopHotspot();
        hotspotUp_ = false;
        hotspotTriedAt_.reset();
    }

    std::optional<std::int64_t> sessionEnd() const {
        const std::int64_t now = hardware_.secondsNow();
        const auto left = setup_mode::secondsUntilEnd(record_, now);
        return left ? std::optional(now + *left) : std::nullopt;
    }

    std::int64_t secondsToSleep() const {
        // An update can't run in Setup Mode, so being due mustn't wake the Frame.
        const std::int64_t other =
            record_.active ? setup_mode::secondsUntilEnd(record_, hardware_.secondsNow())
                                 .value_or(passSeconds_)
                           : hardware_.secondsUntilUpdate();
        return std::max<std::int64_t>(std::min(passSeconds_, other), 1);
    }

    void save() {
        auto bytes = setup_mode::save(record_);
        if (bytes != saved_ && hardware_.saveRecord(bytes)) saved_ = std::move(bytes);
    }

    const bool crashed_;
    setup_mode::Record& record_;
    const schedule::Power power_;
    Hardware& hardware_;
    std::vector<std::uint8_t> saved_;  // what is in flash

    bool byPerson_ = false;  // somebody waits for the notice to change
    std::int64_t passSeconds_ = 1;
    bool hotspotUp_ = false;
    std::optional<std::int64_t> hotspotTriedAt_;
};
}  // namespace

std::int64_t run(const Wake& wake, bool crashed, setup_mode::Record& record,
                 schedule::Power power, Hardware& hardware) {
    return Session(crashed, record, power, hardware).run(wake);
}

}  // namespace setup_session
