#include "mode.h"
#include "modes/IMode.h"
#include "nvm.h"
#include "battery.h"

node_state_t current_state      = STATE_DEFAULT;
unsigned long last_state_change = 0;
void set_state(node_state_t state) {
    current_state     = state;
    last_state_change = millis();
}

/* Must run before the LED task starts drawing the mode */
void mode_validate() {
    /* The controller is not a player, so it always stays in default mode */
    if (nvm_data.mode >= node_mode_t::NUM_MODES || has_external_power) {
        nvm_data.mode = node_mode_t::MODE_DEFAULT;
    }
}

void mode_setup() {
    set_mode(nvm_data.mode, true);
}