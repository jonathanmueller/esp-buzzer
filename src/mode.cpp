#include "mode.h"
#include "modes/IMode.h"

node_state_t current_state      = STATE_DEFAULT;
unsigned long last_state_change = 0;
void set_state(node_state_t state) {
    current_state     = state;
    last_state_change = millis();
}

void mode_setup() {
    log_d("Starting mode %d.", get_current_mode_id());
    get_current_mode()->setup();
    send_state_update();
}