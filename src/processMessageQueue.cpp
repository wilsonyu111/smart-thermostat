#include "processMessageQueue.h"

#include <ArduinoJson.h>

// Controlled in thermostat.cpp
extern bool renderModeDisplay;

void setTargetTemperature(int temp);
void setFanMode(uint8_t mode);
void setHeatMode(bool enabled);
void setColdMode(bool enabled);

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
        setHeatMode(payloadVar.as<bool>());
        handled = true;
    } else if (action == 2) {
        if (!payloadVar.is<bool>()) {
            return false;
        }
        setColdMode(payloadVar.as<bool>());
        handled = true;
    } else if (action == 3) {
        if (!payloadVar.is<int>()) {
            return false;
        }
        int mode = payloadVar.as<int>();
        if (mode < 0 || mode > 2) {
            return false;
        }
        setFanMode(static_cast<uint8_t>(mode));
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
