#include "processMessageQueue.h"

#include <ArduinoJson.h>

// Controlled in thermostat.cpp
extern bool heatMode;
extern bool coldMode;
extern bool renderModeDisplay;

void setTargetTemperature(int temp);
void setFanState(bool state);

bool processMqtt(const char* topic, byte* payload, unsigned int length) {
    (void)topic;

    String payloadText;
    payloadText.reserve(length);
    for (unsigned int i = 0; i < length; i++) {
        payloadText += (char)payload[i];
    }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, payloadText);
    if (err) {
        return false;
    }

    if (!doc["action"].is<int>()) {
        return false;
    }

    int action = doc["action"].as<int>();
    JsonVariantConst payloadVar = doc["payload"];
    JsonVariantConst valueVar = doc["value"];

    bool handled = false;

    if (action == 1) {
        if (!payloadVar.is<bool>()) {
            return false;
        }
        bool enableHeat = payloadVar.as<bool>();
        heatMode = enableHeat;
        if (enableHeat) {
            coldMode = false;
        }
        handled = true;
    } else if (action == 2) {
        if (!payloadVar.is<bool>()) {
            return false;
        }
        bool enableCold = payloadVar.as<bool>();
        coldMode = enableCold;
        if (enableCold) {
            heatMode = false;
        }
        handled = true;
    } else if (action == 3) {
        if (!payloadVar.is<bool>()) {
            return false;
        }
        bool fanOn = payloadVar.as<bool>();
        setFanState(fanOn);
        handled = true;
    } else if (action == 4) {
        if (valueVar.is<int>()) {
            setTargetTemperature(valueVar.as<int>());
            handled = true;
        }
    }

    if (handled) {
        // Trigger a full mode/status redraw after MQTT command processing.
        renderModeDisplay = true;
    }

    return handled;
}
