#include "modes/IMode.h"
#include "nvm.h"
#include "battery.h"

static IMode *modes[node_mode_t::NUM_MODES] = { 0 };
IMode *get_mode(node_mode_t modeIdx) {
    IMode *mode = modes[modeIdx];
    if (mode == nullptr) {
        log_e("Mode %d not initialized", mode);
    }
    return mode;
}

/* The controller only passes the mode on to the buzzers. It is not a player, so it always stays in default mode. */
node_mode_t get_current_mode_id() {
    return has_external_power ? MODE_DEFAULT : nvm_data.game_config.mode;
}

IMode *get_current_mode() {
    return get_mode(get_current_mode_id());
}

/* class IMode */
IMode::IMode(node_mode_t mode) { modes[mode] = this; }

// node_mode_state_t IMode::getState() { return this->state; }

void IMode::_setState(node_mode_state_t state) {
    if (state.raw != this->state.raw) {
        this->last_state_change = millis();
    }

    this->state = state;
}

unsigned long IMode::getTimeSinceLastStateChange() { return millis() - this->last_state_change; }

void IMode::setup() { this->state = { .raw = 0 }; }
/* end class IMode*/