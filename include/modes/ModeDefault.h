#pragma once

#include "IMode.h"

class ModeDefault : public IMode {
  private:
    /* Only used by the controller: whoever it heard first keeps the buzz */
    mac_addr_t winner_mac      = { 0 };
    unsigned long winner_until = 0;

    unsigned long buzzes_forgotten_at = 0; /* Buzzes last seen before this are over */
    unsigned long ignore_buzzes_until = 0; /* Buzzes that were already running when this buzzer was enabled do not disable it */

    unsigned long buzzed_at   = 0;
    uint8_t sent_buzz_repeats = 0;

    bool isWinner(const uint8_t *mac_addr);
    unsigned long otherBuzzesUntil();

  public:
    unsigned long buzzer_active_until;
    unsigned long buzzer_disabled_until;

    ModeDefault();
    ~ModeDefault() {};

    void setup();
    void update_mode_specific_state(mode_specific_state_t *mode_state);
    void onReceiveState(peer_data_t *previous_state, payload_node_info_t *received_state);
    void loop();
    void display();
    void setActive(bool active);
    void buzz(bool forced = false);
    void rejectBuzz(uint32_t remaining_ms);
    void forgetBuzzes();
    void ignoreCurrentBuzzes();
    bool cleanup_peer_data(peer_data_t *peer_data);
};

extern ModeDefault *modeDefault;