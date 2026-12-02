// esp32/preferences_storage.cpp: Storage backed by ESP32 Preferences (NVS flash)

#include "preferences_storage.h"
#include <Preferences.h>

static const char* PREFS_AREA = "blackjack";   // NVS namespace
static const char* PREFS_KEY  = "bankroll";    // keys are max 15 chars

// getInt returns fallback when nothing has been saved yet
int PreferencesStorage::loadBankroll(int fallback) {
    Preferences prefs;
    prefs.begin(PREFS_AREA, true);   // read-only
    int saved = prefs.getInt(PREFS_KEY, fallback);
    prefs.end();
    return saved;
}

void PreferencesStorage::saveBankroll(int currentBankroll) {
    Preferences prefs;
    prefs.begin(PREFS_AREA, false);  // read-write
    prefs.putInt(PREFS_KEY, currentBankroll);
    prefs.end();
}
