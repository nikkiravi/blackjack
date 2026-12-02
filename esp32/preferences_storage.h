// esp32/preferences_storage.h: ESP32 Storage; persists the bankroll in flash via Preferences

#pragma once
#include "storage.h"

struct PreferencesStorage : public Storage {
    int loadBankroll(int fallback) override;
    void saveBankroll(int currentBankroll) override;
};