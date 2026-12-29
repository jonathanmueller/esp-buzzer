#pragma once

#include "IMode.h"

class ModeDefault : public IMode {
  private:
    /* Only used by the controller: whoever it heard first keeps the buzz */
    mac_addr_t winner_mac      = { 0 };
    unsigned long winner_until = 0;

    unsigned long buzzes_forgotten_at = 0; /* Buzzes last seen before this are over */
    unsigned long ignore_buzzes_until = 0; /* Buzzes that were already running when this buzzer was enabled do not disable it */

    /* Another task might send the state during a buzz. A new ID with an old time would look like an old buzz,
     * so write the time first and read it last. */
    volatile unsigned long buzzed_at = 0;
    volatile uint16_t last_buzz_id   = 0; /* 0 if there was no buzz yet or if it was rejected */
    uint8_t sent_buzz_repeats        = 0;

    bool isWinner(const uint8_t *mac_addr);
    bool losesAgainst(const peer_data_t *peer, uint16_t last_buzz_id);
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