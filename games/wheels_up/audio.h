#pragma once

#include <array>
#include <string_view>

#include "engine/audio.h"
#include "engine/scene_tree.h"
#include "games/wheels_up/flight.h"
#include "games/wheels_up/pursuit.h"

namespace pocket {

// Last scene child so the chase, handoff and flight state all refer to this tick.
class WheelsUpAudio : public Node {
public:
    WheelsUpAudio() : Node("WheelsUpAudio") {}

protected:
    void _ready() override {
        jet_ = static_cast<WheelsUpJet*>(get_parent()->get_node("Jet"));
        pursuit_ = static_cast<WheelsUpPursuit*>(get_parent()->get_node("Pursuit"));
        car_ = static_cast<CharacterBody2D*>(get_parent()->get_node("Car"));
        if (jet_) update();
    }

    void _physics_process(double delta) override {
        if (!jet_) return;
        spool_left_ -= delta;
        update();
    }

    void _exit_tree() override {
        for (int i = 0; i < kAudioTracks; ++i) {
            if (!clips_[i].empty()) get_tree()->audio().stop_track(i, 60);
        }
    }

private:
    enum Track { Score, Motor, Siren, Alarm };
    using Alert = WheelsUpPursuit::Alert;
    using Phase = WheelsUpJet::Phase;

    void set_track(Track track, std::string_view clip = {}, real_t gain = 0, bool loop = true) {
        if (clips_[track] == clip) return;
        clips_[track] = clip;
        Audio& audio = get_tree()->audio();
        const int fade = track == Score ? 180 : 90;
        if (clip.empty()) {
            audio.stop_track(track, fade);
        } else {
            std::string path = track == Score ? "res://assets/music/wheels-up/" : "res://assets/sfx/wheels-up/";
            path += clip;
            audio.play_track(track, path + ".wav", gain, loop, fade);
        }
    }

    void update() {
        const Alert alert = pursuit_ ? pursuit_->get_alert() : Alert::Clear;
        const Phase phase = jet_->get_phase();
        if (alert == Alert::Caught || phase == Phase::Failed || phase == Phase::Finished) {
            set_track(Motor);
            set_track(Siren);
            set_track(Alarm);
            set_track(Score, phase == Phase::Finished ? "escaped" : "caught", 0.55f, false);
            return;
        }

        if (alert == Alert::Ready) set_track(Score, "title", 0.45f, false);
        else if (phase == Phase::Flying) set_track(Score, "flight", 0.40f);
        else if (alert == Alert::Base || jet_->is_practice()) set_track(Score, "base", 0.50f);
        else set_track(Score, "chase", 0.55f);

        if (alert == Alert::City && pursuit_->audible()) set_track(Siren, "police-siren", 0.054f);
        else if (pursuit_ && pursuit_->is_jeep_active()) set_track(Siren, "mp-siren", 0.04f);
        else set_track(Siren);
        if (pursuit_ && pursuit_->shows_base_alarm()) set_track(Alarm, "base-alarm", 0.055f);
        else set_track(Alarm);

        if (jet_->is_in_group("players")) {
            if (!aboard_ && !jet_->is_practice()) {
                get_tree()->audio().play("res://assets/sfx/wheels-up/canopy.wav", 0.5f);
                spool_left_ = 2;
            }
            aboard_ = true;
            // Hysteresis keeps small throttle changes from retriggering ignition.
            const bool burning = jet_->get_burner() > (burning_ ? 0.20f : 0.65f);
            if (burning && !burning_ && phase == Phase::Taxi) {
                get_tree()->audio().play("res://assets/sfx/wheels-up/ignition.wav", 0.52f);
            }
            burning_ = burning;
            if (jet_->has_ground_clearance()) {
                if (burning) set_track(Motor, "boost", 0.29f);
                else set_track(Motor, "cruise", 0.23f);
            } else if (burning) set_track(Motor, "burner", 0.34f);
            else if (spool_left_ > 0) set_track(Motor, "spool", 0.28f, false);
            else set_track(Motor, "taxi", 0.14f);
        } else if (car_ && car_->is_in_group("players")) {
            const real_t speed = car_->velocity.length();
            if (speed > (clips_[Motor] == "engine-rev" ? 130 : 150)) set_track(Motor, "engine-rev", 0.16f);
            else if (speed > (clips_[Motor] == "engine-idle" ? 38 : 25)) set_track(Motor, "engine-drive", 0.13f);
            else set_track(Motor, "engine-idle", 0.09f);
        } else {
            set_track(Motor);
        }
    }

    WheelsUpJet* jet_ = nullptr;
    WheelsUpPursuit* pursuit_ = nullptr;
    CharacterBody2D* car_ = nullptr;
    std::array<std::string_view, kAudioTracks> clips_{};
    bool aboard_ = false;
    bool burning_ = false;
    double spool_left_ = 0;
};

}  // namespace pocket
