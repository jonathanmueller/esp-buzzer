#pragma once

// Pins
#define BAT_VOLTAGE_PIN                    D2
#define BOOT_BUTTON_PIN                    D9
#define BUZZER_BUTTON_PIN                  D0
#define BACK_BUTTON_PIN                    D1
#define LED_PIN                            D4
#define LED_ENABLE_PIN                     D3

// Battery
#define BAT_VOLTAGE_EXTERNAL_POWER         6000
#define BAT_VOLTAGE_CUTOFF                 3100 // [mV] measured under load, counts as empty regardless of the estimate

#define BAT_SAMPLE_INTERVAL                50   // [ms]
#define BAT_SAMPLE_READINGS                2    // ADC readings averaged per sample
#define BAT_SAMPLE_QUEUE_SIZE              32
#define BAT_UPDATE_INTERVAL                500  // [ms]
#define BAT_VOLTAGE_FILTER_SIZE            16   // [updates] measured voltage
#define BAT_OCV_FILTER_SIZE                60   // [updates] load-compensated voltage

#define BAT_BASE_CURRENT                   80   // [mA] everything except the LEDs
#define BAT_RESISTANCE_DEFAULT             400  // [mOhm] cell, protection board, wires; used until a value has been learned
#define BAT_RESISTANCE_MIN                 100  // An unnoticed charger makes the resistance look lower
#define BAT_RESISTANCE_MAX                 1500
#define BAT_LEARN_SAMPLES                  40   // Samples per window, about 2-3 s
#define BAT_LEARN_MIN_VARIATION            2e5f // [mA^2] summed squared deviation of the LED current needed for a measurement, about 1-3 buzzes
#define BAT_LEARN_MEASUREMENTS             5    // The median of the last measurements is used
#define BAT_LEARN_SAVE_INTERVAL            10   // [measurements] once enough have been collected

#define BAT_CHARGE_STEP                    50   // [mV] sudden voltage change that means a charger has been connected or disconnected
#define BAT_CHARGE_STEP_UPDATES            8    // [updates] in which the change has to happen
#define BAT_CHARGE_STEP_MAX_SKIPPED        60   // [updates] longest time with a different LED current, e.g. the buzz animation
#define BAT_CHARGE_STEP_MAX_LOAD_CHANGE    20   // [mA] ignore voltage changes if the LED current changes more than this

#define BAT_RISE_THRESHOLD                 0.08 // The shown charge only rises if the estimate is this much higher ...
#define BAT_RISE_TIME                      60   // [s] ... for this long, i.e. while charging

#define LOW_BATTERY_THRESHOLD              0.01
#define LOW_BATTERY_RECOVERY_THRESHOLD     0.05

// Game
#define BUZZER_ACTIVE_TIME                 5000
#define BUZZER_DISABLED_TIME               3000
#define BUZZ_REPEAT_DELAYS                 { 10, 30 } // [ms] after the buzz, in case the first broadcast gets lost
#define BUZZ_MAX_AGE                       1000       // [ms] The controller does not type the key of older buzzes anymore
#define BUZZ_REJECT_INTERVAL               50         // [ms] The controller answers the copies of a rejected buzz only once
#define BUZZ_CONFLICT_MARGIN               50         // [ms] In the last moments of a buzz, another one is not a conflict: the next buzzer might already be enabled again

// Simon Says
#define SIMON_SAYS_INITIAL_DELAY           1000
#define SIMON_SAYS_SPEEDS                  { { 14, 200, 200 }, { 6, 300, 200 }, { 0, 400, 200 } } // From this sequence length on: [ms] lit, [ms] pause
#define SIMON_SAYS_LIGHTUP_DURATION        400 // [ms] after a press
#define SIMON_SAYS_PAUSE_DURATION          200 // [ms] after a press
#define SIMON_SAYS_RESULT_DURATION         1000
#define SIMON_SAYS_REPEAT_DELAYS           { 10, 30, 60 } // [ms] after a press or a change of the participants, in case the first broadcast gets lost

// Comm
#define VERSION_CODE                       0x16      // Increment in case of breaking struct changes in communication
#define SECONDS_TO_REMEMBER_PEERS          30
#define ANNOUNCEMENT_INTERVAL              2000      // [ms] The website shows "no signal" after 7 s
#define ANNOUNCEMENT_INTERVAL_WHILE_ACTIVE 200       // [ms]
#define STATE_ANSWER_MAX_DELAY             30        // [ms] Every device waits a random time, so that the answers to a broadcast do not collide
#define SHUTDOWN_TIME_NO_BUZZING_SECONDS   (60 * 20) // 20 minutes without buzzing, even when others are around -> shut down
#define SHUTDOWN_TIME_NO_COMMS_SECONDS     (60 * 5)  // 5 minutes without another nearby buzzer -> shutdown
#define DEFAULT_PING_INTERVAL              10000     // Ping interval
#define GAME_CONFIG_RESEND_INTERVAL        2000      // [ms] The controller sends its game config to buzzers with a different one ...
#define GAME_CONFIG_MAX_SENDS              5         // ... at most this often. Otherwise two controllers would overwrite each other's config forever.
#define BLUETOOTH_AUTO_DISABLE_TIME        30000     // [ms]

// Debug
#define DEBUG_LOG_BUFFER_SIZE              4096      // [bytes] about 40 lines
#define DEBUG_CPU_LOAD_INTERVAL            10000     // [ms]
#define DEBUG_WEBSITE_CPU_LOAD_INTERVAL    2000      // [ms] while the website shows the log
#define DEBUG_WEBSITE_TIMEOUT              10000     // [ms] The website asks for the log every 3 s as long as it shows it
#define DEBUG_WEBSITE_BUFFER_SIZE          8192      // [bytes] What all devices have sent until the website reads it
#define DEBUG_LOG_SEND_INTERVAL            1000      // [ms] Buzzers collect their lines to save radio time ...
#define DEBUG_LOG_SEND_INTERVAL_BACKLOG    100       // [ms] ... unless there are more than fit into one packet
#define DEBUG_LOG_SEND_PAUSE               50        // [ms] Wait this long after a state update, because others might follow

// Task priorities
#define TASK_PRIO_LOG                      1 // Same as loop()
#define TASK_PRIO_LED                      2
#define TASK_PRIO_COMM                     3

// Led
#define NUM_LEDS                           38
#define MAX_CURRENT                        900 // [mA] all LEDs together

#define SHUTDOWN_ANIMATION_DURATION        1000
#define SHUTDOWN_REPORTS                   5 // Sent during the animation, so that everyone forgets the buzzer even if some get lost
#define FLASH_EFFECT_PRE_FLASH_COUNT       4
#define FLASH_EFFECT_PRE_FLASH_DURATION    100
#define FLASH_EFFECT_DURATION              600

#define BRIGHTNESS_IDLE                    30
#define BRIGHTNESS_DISABLED                5

#define ACTIVE_EFFECT_NUM_WAVES            4
#define ACTIVE_EFFECT_SPEED                6