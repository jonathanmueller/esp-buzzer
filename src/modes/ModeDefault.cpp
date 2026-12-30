#include "modes/ModeDefault.h"
#include "nvm.h"
#include "led.h"
#include "custom_usb.h"
#include "battery.h"

static CEveryNMillis buzzStateUpdate(ANNOUNCEMENT_INTERVAL_WHILE_ACTIVE);
static const uint8_t buzz_repeat_delays[] = BUZZ_REPEAT_DELAYS;

/* When the controller last rejected a peer, same order as peer_data_table */
static unsigned long buzz_rejected_at[PEER_DATA_TABLE_ENTRIES] = { 0 };

bool lastPushedBuzzerButton = false; /* Whether or not the buzzer button was pushed last loop iteration */

ModeDefault::ModeDefault() : IMode(MODE_DEFAULT) {
    this->setup();
}

void ModeDefault::setup() {
    IMode::setup();

    this->buzzer_active_until   = 0;
    this->buzzer_disabled_until = 0;
}

/* Other modes use the same values for different states */
static node_state_default_t get_default_state(const payload_node_info_t *node_info) {
    return node_info->current_mode == MODE_DEFAULT ? node_info->current_mode_state.node_state_default : MODE_DEFAULT_STATE_IDLE;
}

/* Does not depend on the peer being lit: with a duration of 0 it is off again right away, and a lit one can be buzzed again */
static bool has_new_buzz(const payload_node_info_t *previous, const payload_node_info_t *received) {
    if (received->current_mode != MODE_DEFAULT) { return false; }

    uint16_t last_buzz_id = received->mode_specific_state.mode_default.last_buzz_id;
    return last_buzz_id != 0 && received->mode_specific_state.mode_default.ms_since_last_buzz < BUZZ_MAX_AGE &&
           (previous->current_mode != MODE_DEFAULT || previous->mode_specific_state.mode_default.last_buzz_id != last_buzz_id);
}

static bool is_controller_present() {
    for (uint8_t i = 0; i < PEER_DATA_TABLE_ENTRIES; i++) {
        if (is_controller(&peer_data_table[i])) { return true; }
    }
    return false;
}

#ifdef CONFIG_TINYUSB_ENABLED
static void type_key(const key_config_t *key_config) {
    /* The modifier bits have the same order as the scan codes of the modifier keys */
    for (uint8_t bit = 0; bit < 8; bit++) {
        if ((key_config->modifiers & (1 << bit)) != 0) { Keyboard.pressRaw(HID_KEY_CONTROL_LEFT + bit); }
    }
    Keyboard.pressRaw(key_config->scan_code);
    Keyboard.releaseAll();
}
#endif

static void send_reject(uint8_t *mac_addr, uint32_t remaining_ms) {
    payload_command_t command             = { .command = COMMAND_REJECT_BUZZ };
    command.args.reject_buzz.remaining_ms = remaining_ms;
    executeCommand(mac_addr, &command, sizeof(command));
}

bool ModeDefault::isWinner(const uint8_t *mac_addr) {
    return memcmp(this->winner_mac, mac_addr, ESP_NOW_ETH_ALEN) == 0;
}

/* Who wins without a controller if two buzzers were pressed at the same time. Both have to come to the same result. */
bool ModeDefault::losesAgainst(const peer_data_t *peer, uint16_t last_buzz_id) {
    if (last_buzz_id != this->last_buzz_id) { return last_buzz_id < this->last_buzz_id; }
    return memcmp(peer->mac_addr, my_mac_addr, ESP_NOW_ETH_ALEN) < 0;
}

/* Until when other buzzers are lit, 0 if there are none */
unsigned long ModeDefault::otherBuzzesUntil() {
    unsigned long time   = millis();
    unsigned long result = 0;
    for (uint8_t i = 0; i < PEER_DATA_TABLE_ENTRIES; i++) {
        const peer_data_t *peer = &peer_data_table[i];
        if (memcmp(peer->mac_addr, s_broadcast_mac, ESP_NOW_ETH_ALEN) == 0 ||
            memcmp(peer->mac_addr, my_mac_addr, ESP_NOW_ETH_ALEN) == 0 ||
            peer->last_seen < this->buzzes_forgotten_at ||
            !is_buzzing(get_default_state(&peer->node_info))) {
            continue;
        }
        unsigned long until = peer->last_seen + peer->node_info.mode_specific_state.mode_default.buzzer_active_remaining_ms;
        if (until > time && until > result) { result = until; }
    }
    return result;
}

void ModeDefault::onReceiveState(peer_data_t *previous_state, payload_node_info_t *received_state) {
    unsigned long time = millis();

    node_state_default_t own_state  = this->getState<node_state_default_t>();
    node_state_default_t peer_state = get_default_state(received_state);
    bool is_new_buzz                = has_new_buzz(&previous_state->node_info, received_state);
    uint32_t remaining              = received_state->mode_specific_state.mode_default.buzzer_active_remaining_ms;
    bool only_one_may_buzz          = !nvm_data.game_config.can_buzz_while_other_is_active;

    if (peer_state != MODE_DEFAULT_STATE_BUZZER_ACTIVE && this->isWinner(previous_state->mac_addr)) {
        this->winner_until = 0;
    }

    if (has_external_power && only_one_may_buzz && peer_state != MODE_DEFAULT_STATE_BUZZER_FORCED &&
        !this->isWinner(previous_state->mac_addr) && this->winner_until > time + BUZZ_CONFLICT_MARGIN) {
        if (peer_state == MODE_DEFAULT_STATE_BUZZER_ACTIVE) {
            unsigned long *rejected_at = &buzz_rejected_at[previous_state - peer_data_table];
            if (time - *rejected_at >= BUZZ_REJECT_INTERVAL) {
                send_reject(previous_state->mac_addr, this->winner_until - time);
                *rejected_at = millis();
            }
            /* This ends up in the peer list */
            received_state->current_mode_state.node_state_default = MODE_DEFAULT_STATE_DISABLED;
        }
        return;
    }

    if (has_external_power && only_one_may_buzz && peer_state == MODE_DEFAULT_STATE_BUZZER_ACTIVE) {
        bool has_winner = this->winner_until > time;
        bool is_winner  = this->isWinner(previous_state->mac_addr);

        /* Packets can only be late, so the earliest end is the most accurate one */
        unsigned long until = time + remaining;
        this->winner_until  = (has_winner && is_winner && !is_new_buzz) ? min(this->winner_until, until) : until;
        memcpy(this->winner_mac, previous_state->mac_addr, ESP_NOW_ETH_ALEN);
    }

#ifdef CONFIG_TINYUSB_ENABLED
    if (is_new_buzz) { type_key(&received_state->key_config); }
#endif

    if (!is_buzzing(peer_state)) { return; }

    if (is_buzzing(own_state)) {
        if (peer_state == MODE_DEFAULT_STATE_BUZZER_ACTIVE &&
            remaining > BUZZ_CONFLICT_MARGIN && this->buzzer_active_until > time + BUZZ_CONFLICT_MARGIN &&
            this->losesAgainst(previous_state, received_state->mode_specific_state.mode_default.last_buzz_id) &&
            !has_external_power && !is_controller_present()) {
            this->rejectBuzz(remaining);
        }
        return;
    }

    if (is_new_buzz) {
        this->ignore_buzzes_until = 0;
    } else if (time < this->ignore_buzzes_until) {
        return;
    }

    if (remaining > 0 && this->buzzer_disabled_until < time + remaining) {
        reset_shutdown_timer();

        if (only_one_may_buzz) {
            this->buzzer_disabled_until = time + remaining;
            this->setState(MODE_DEFAULT_STATE_DISABLED);
            if (is_new_buzz || own_state != MODE_DEFAULT_STATE_DISABLED) {
                log_d("Received buzz from other node. Disabling for %" PRIu32 "ms", remaining);
            }
        }
    }
}

void ModeDefault::display() {
    switch (this->getState<node_state_default_t>()) {
        case MODE_DEFAULT_STATE_IDLE:
            fill_solid(leds, NUM_LEDS, baseColor.nscale8_video(BRIGHTNESS_IDLE));
            break;
        case MODE_DEFAULT_STATE_DISABLED:
            fill_solid(leds, NUM_LEDS, baseColor.nscale8_video(BRIGHTNESS_DISABLED));
            break;
        case MODE_DEFAULT_STATE_BUZZER_ACTIVE:
        case MODE_DEFAULT_STATE_BUZZER_FORCED:
            {
                uint8_t scale;
                uint8_t angle = (millis() / 10) % 256;
                for (uint8_t i = 0; i < NUM_LEDS; i++) {
                    leds[i] = baseColor;
                    scale   = sin8((int16_t)(((int16_t)(ACTIVE_EFFECT_SPEED * angle) - ACTIVE_EFFECT_NUM_WAVES * (abs((int16_t)i - (NUM_LEDS / 2))) * 255.0f / NUM_LEDS)));
                    scale   = scale < 50 ? 0 : (scale - 50) * (255.0 / (255.0 - 50));
                    scale   = scale < 1 ? 1 : scale;
                    leds[i].nscale8_video(scale);
                }

                unsigned long time_since_state_change = this->getTimeSinceLastStateChange();

                if (
                    (nvm_data.game_config.buzz_effect == EFFECT_FLASH_BASE_COLOR ||
                     nvm_data.game_config.buzz_effect == EFFECT_FLASH_WHITE) &&
                    time_since_state_change < FLASH_EFFECT_DURATION + (FLASH_EFFECT_PRE_FLASH_COUNT * FLASH_EFFECT_PRE_FLASH_DURATION)) {
                    CRGB flashColor = nvm_data.game_config.buzz_effect == EFFECT_FLASH_BASE_COLOR ? baseColor : CRGB::White;

                    fract8 fract;
                    if (time_since_state_change < (FLASH_EFFECT_PRE_FLASH_COUNT * FLASH_EFFECT_PRE_FLASH_DURATION)) {
                        fract = 255 - (uint8_t)(255.0f * (time_since_state_change) / FLASH_EFFECT_PRE_FLASH_DURATION);
                    } else {
                        fract = 255 - (255.0f * (time_since_state_change - (FLASH_EFFECT_PRE_FLASH_COUNT * FLASH_EFFECT_PRE_FLASH_DURATION)) / FLASH_EFFECT_DURATION);
                    }
                    for (uint8_t i = 0; i < NUM_LEDS; i++) {
                        leds[i] = leds[i].lerp8(flashColor, fract);
                    }
                }
            }
            break;
    }
}

void ModeDefault::cleanup_peer_data(peer_data_t *peer_data) {
    /* If the peer must be disabled by now, update */
    if (is_buzzing(get_default_state(&peer_data->node_info)) &&
        (peer_data->node_info.mode_specific_state.mode_default.buzzer_active_remaining_ms + peer_data->last_seen) < millis()) {
        peer_data->node_info.current_mode_state.node_state_default = MODE_DEFAULT_STATE_IDLE;
    }
}

void ModeDefault::update_mode_specific_state(mode_specific_state_t *mode_state) {
    unsigned long time                                  = millis();
    mode_state->mode_default.buzzer_active_remaining_ms = is_buzzing(this->getState<node_state_default_t>())
                                                              ? (time > this->buzzer_active_until ? 0 : (this->buzzer_active_until - time))
                                                              : 0;
    mode_state->mode_default.last_buzz_id               = this->last_buzz_id;
    unsigned long buzzed_at                             = this->buzzed_at;
    mode_state->mode_default.ms_since_last_buzz         = min(millis() - buzzed_at, 65535UL);
}

void ModeDefault::setActive(bool active) {
    if (!active) {
        this->setState(MODE_DEFAULT_STATE_DISABLED);
        this->buzzer_disabled_until = -1UL;
    } else {
        this->setState(MODE_DEFAULT_STATE_IDLE);
        this->buzzer_disabled_until = 0;
    }
}

void ModeDefault::loop() {
    unsigned long time = millis();

    if (this->last_buzz_id != 0 && this->sent_buzz_repeats < sizeof(buzz_repeat_delays)) {
        if (millis() - this->buzzed_at >= buzz_repeat_delays[this->sent_buzz_repeats]) {
            this->sent_buzz_repeats++;
            send_state_update();
        }
    } else if (is_buzzing(this->getState<node_state_default_t>()) && buzzStateUpdate) {
        send_state_update();
    }

    static CEveryNMillis debounceBuzzerButton(50);

    if (is_buzzing(this->getState<node_state_default_t>()) && time > this->buzzer_active_until) {
        log_d("Time's up! On cooldown for a bit.");
        this->setState(MODE_DEFAULT_STATE_DISABLED);
        if (this->buzzer_disabled_until != -1UL) {
            this->buzzer_disabled_until = time + nvm_data.game_config.deactivation_time_after_buzzing;
        }
        send_state_update();
        send_last_state_to_controllers();
    }

    if (this->getState<node_state_default_t>() == MODE_DEFAULT_STATE_DISABLED && time > this->buzzer_disabled_until) {
        log_d("Re-enabling.");
        this->setState(MODE_DEFAULT_STATE_IDLE);
        schedule_state_update(); /* All buzzers do this at the same time */
    }

    if (digitalRead(BUZZER_BUTTON_PIN) == LOW) {
        if (!lastPushedBuzzerButton || !nvm_data.game_config.must_release_before_pressing) {
            if (this->getState<node_state_default_t>() == MODE_DEFAULT_STATE_IDLE) {
                /* Enabled on purpose while another buzzer is lit */
                bool forced = time < this->ignore_buzzes_until && this->otherBuzzesUntil() > 0;
                this->buzz(forced);
            }
        }
        lastPushedBuzzerButton = true;
        debounceBuzzerButton.reset();
    } else {
        if (debounceBuzzerButton) {
            lastPushedBuzzerButton = false;
        }
    }
}

void ModeDefault::buzz(bool forced) {
    this->buzzed_at           = millis();
    this->last_buzz_id        = esp_random() % 65535 + 1;
    this->sent_buzz_repeats   = 0;
    this->buzzer_active_until = this->buzzed_at + nvm_data.game_config.buzzer_active_time;
    this->setState(forced ? MODE_DEFAULT_STATE_BUZZER_FORCED : MODE_DEFAULT_STATE_BUZZER_ACTIVE);
    send_state_update();
    send_last_state_to_controllers();
    buzzStateUpdate.reset();

    log_d("BUZZ!");

    /* This is notable! Reset shutdown timer */
    reset_shutdown_timer();
}

/* Another buzzer was first */
void ModeDefault::rejectBuzz(uint32_t remaining_ms) {
    if (this->getState<node_state_default_t>() != MODE_DEFAULT_STATE_BUZZER_ACTIVE ||
        nvm_data.game_config.can_buzz_while_other_is_active) {
        return;
    }

    log_d("Buzz rejected. Disabling for %" PRIu32 "ms", remaining_ms);
    this->last_buzz_id          = 0;
    this->buzzer_disabled_until = millis() + remaining_ms;
    this->setState(MODE_DEFAULT_STATE_DISABLED);
    send_state_update();
}

/* All buzzers have been enabled or disabled at once, so nothing that happened before counts anymore */
void ModeDefault::forgetBuzzes() {
    this->buzzes_forgotten_at = millis();
    this->winner_until        = 0;
    this->ignore_buzzes_until = 0;
}

void ModeDefault::ignoreCurrentBuzzes() {
    this->ignore_buzzes_until = this->otherBuzzesUntil();
}

ModeDefault *modeDefault = new ModeDefault();