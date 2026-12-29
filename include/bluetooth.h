
#pragma once

void bluetooth_init();
bool bluetooth_connected();

void bluetooth_set_state(bool state);
void bluetooth_loop();