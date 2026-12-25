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
// How often a WifiLost session looks whether the power is gone. Its next pass can
// be a whole night away.
constexpr std::int64_t kJudgePowerSeconds = 5 * 60;

Status::Kind kindOf(TryResult result) {
    switch (result) {
        case TryResult::WrongPassword: return Status::Kind::WrongPassword;
        case TryResult::NotFound: return Status::Kind::NotFound;
        default: return Status::Kind::Failed;
    }
}

class Session {
public:
    Session(bool crashed, setup_mode::Record& record, power_source::Record& power,
            Hardware& hardware)
        : crashed_(crashed),
          record_(record),
          power_(power),
          hardware_(hardware),
          saved_(setup_mode::save(record)),
          savedPower_(power_source::save(power)) {}

    std::int64_t run(Wake wake) {
        if (wake.powerOn) power_source::onColdStart(power_);
        if (crashed_) {
            power_source::onCrash(power_);
            changed(setup_mode::onCrash(record_, hardware_.secondsNow()), "the second crash");
        } else if (wake.press) {
            onKey(*wake.press);
        }
        while (true) {
            const Change change = pass(wake);
            if (crashed_) break;
            wake = {};
            // The old Wi-Fi is back, and was only joined beside the hotspot. The check
            // also tells the time before the notice goes.
            wake.checkNow = change == Change::Ended && record_.entry == setup_mode::Entry::WifiLost;
            if (change != Change::None) continue;  // for the notice
            if (std::exchange(endedInPass_, false) && record_.noticeOnPanel) {
                justJudged_ = true;
                continue;  // for the notice, too: the redraw came before the end
            }
            if (!record_.active) break;
            wake = serve();
        }
        return secondsUntilPass();
    }

private:
    Change pass(Wake wake) {
        if (wake.press || byPerson_) {
            wake.judgePower = [this](Wake& now) {
                const bool wasActive = record_.active;
                judgePower();
                endedInPass_ = wasActive && !record_.active;
                bringUpToDate(now);
            };
        } else {
            judgePower();
        }
        bringUpToDate(wake);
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
        // Not now: a redraw after the join would put off the next check's hour.
        setup_mode::noteWifi(record_, result.triedAt, result.wifi, result.checkEvery);
        takeForm();  // before the time can be up: the visitor was told that it is tried
        const Change change =
            setup_mode::afterWake(record_, now, power_.power, result.wifi, hardware_.random());
        changed(change, change == Change::Started ? "no Wi-Fi for an hour"
                        : result.wifi == setup_mode::WifiOutcome::Joined ? "the Wi-Fi is back"
                                                                         : "its time is up");
        save();
        return change;
    }

    // What the redraws and the check depend on, as it is now.
    void bringUpToDate(Wake& wake) {
        wake.power = power_.power;
        wake.batteryLow = power_.low;
        // After a crash these wait for the next wake-up. See run().
        if (!crashed_) {
            wake.redrawNotice = setup_mode::noticeRedraw(record_, byPerson_);
            wake.redrawIcon = power_source::needsIconRedraw(power_);
        }
        byPerson_ = false;
        // Before the redraw: if the power goes meanwhile, the records say that the
        // notice or the icon on the panel isn't right.
        save();
    }

    // Finds out what the Frame runs on, which takes seconds. Not after a crash,
    // which the load may have caused, and not while the hotspot is on.
    void judgePower() {
        if (crashed_ || hotspotUp_ || std::exchange(justJudged_, false)) return;
        const power_source::Record before = power_;
        power_source::judge(power_, [this] {
            hardware_.feedWatchdog();
            return hardware_.readBattery();
        });
        judgedAt_ = hardware_.secondsNow();
        const bool onBattery = power_.power == schedule::Power::Battery;
        if (power_.power != before.power) hardware_.say(onBattery ? "On battery now" : "On mains now");
        if (power_.low && !before.low) hardware_.say("The battery is low");
        if (onBattery) changed(setup_mode::onBattery(record_), "the power is gone");
    }

    // Until the next pass, which gets what this returns.
    Wake serve() {
        const std::int64_t passAt = hardware_.secondsNow() + secondsUntilPass();
        hardware_.startServing();
        while (true) {
            const std::int64_t now = hardware_.secondsNow();
            if (now >= passAt) return {};
            hardware_.feedWatchdog();
            if (!hotspotUp_ && (!hotspotTriedAt_ || now - *hotspotTriedAt_ >= kRetryHotspotSeconds)) {
                hotspotTriedAt_ = now;
                hotspotUp_ = hardware_.startHotspot(record_.password);
            }
            if (const auto pressed = hardware_.pollKey()) {
                const wake_up::KeyPress key{pressed->button, pressed->press};
                Wake wake;
                if (!onKey(key)) wake.press = key;
                return wake;
            }
            takeForm();
            if (submitted_) {
                const setup_mode::Details details = *std::exchange(submitted_, std::nullopt);
                if (takeOver(details)) {
                    Wake wake;
                    wake.checkNow = true;
                    return wake;
                }
            }
            // The hotspot has to go off for this, which would throw a phone off.
            if (record_.entry == setup_mode::Entry::WifiLost &&
                hardware_.secondsNow() - judgedAt_ >= kJudgePowerSeconds &&
                !hardware_.phoneConnected()) {
                stopHotspot();
                judgePower();
                if (!record_.active) {
                    justJudged_ = true;  // so the next pass needn't
                    return {};
                }
                hardware_.startServing();  // a press during the reading is over by now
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

    void takeForm() {
        if (!hotspotUp_ || submitted_) return;
        submitted_ = hardware_.takeSubmitted();
        if (submitted_) setup_mode::onSubmitted(record_, hardware_.secondsNow());
    }

    // Whether the Frame now uses these details, and Setup Mode is over.
    bool takeOver(const setup_mode::Details& details) {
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
        return false;  // and serve() opens the hotspot again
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
            submitted_.reset();
            hardware_.setStatus({});
        }
    }

    void stopHotspot() {
        if (hotspotUp_) hardware_.stopHotspot();
        hotspotUp_ = false;
        hotspotTriedAt_.reset();
    }

    // Until something is due, which may be the end of the session. In Setup Mode
    // an update can't run, so being due mustn't wake the Frame.
    std::int64_t secondsUntilPass() const {
        const std::int64_t other =
            record_.active ? setup_mode::secondsUntilEnd(record_, hardware_.secondsNow())
                                 .value_or(passSeconds_)
                           : hardware_.secondsUntilUpdate();
        return std::max<std::int64_t>(std::min(passSeconds_, other), 1);
    }

    void save() {
        auto bytes = setup_mode::save(record_);
        if (bytes != saved_ && hardware_.saveRecord(bytes)) saved_ = std::move(bytes);
        auto power = power_source::save(power_);
        if (power != savedPower_ && hardware_.savePowerRecord(power)) savedPower_ = std::move(power);
    }

    const bool crashed_;
    setup_mode::Record& record_;
    power_source::Record& power_;
    Hardware& hardware_;
    std::vector<std::uint8_t> saved_;  // what is in flash
    std::vector<std::uint8_t> savedPower_;

    bool byPerson_ = false;  // somebody waits for the notice to change
    std::int64_t passSeconds_ = 1;
    std::int64_t judgedAt_ = 0;
    bool justJudged_ = false;
    bool endedInPass_ = false;  // the session, because the power was found gone
    bool hotspotUp_ = false;
    std::optional<std::int64_t> hotspotTriedAt_;
    std::optional<setup_mode::Details> submitted_;  // not tried yet
};
}  // namespace

std::int64_t run(const Wake& wake, bool crashed, setup_mode::Record& record,
                 power_source::Record& power, Hardware& hardware) {
    return Session(crashed, record, power, hardware).run(wake);
}

}  // namespace setup_session
