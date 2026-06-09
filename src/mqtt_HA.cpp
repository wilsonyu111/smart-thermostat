#include "mqtt_HA.h"

#include <ESP8266WiFi.h>
#include <PubSubClient.h>

static WiFiClient s_wifiClient;
static PubSubClient s_mqttClient(s_wifiClient);

static String s_brokerIP;
static uint16_t s_port = 1883;
static String s_clientID;
static String s_username;
static String s_password;
static unsigned long s_lastPublishMillis = 0;
static unsigned long s_lastIpBroadcastMillis = 0;
static unsigned long s_lastSubscriptionRefreshMillis = 0;
static const unsigned long MQTT_SUBSCRIPTION_REFRESH_INTERVAL_MS = 60 * 1000;

static void onDefaultMqttMessage(char* topic, byte* payload, unsigned int length) {
    Serial.print("MQTT message [");
    Serial.print(topic);
    Serial.print("] len=");
    Serial.println(length);
    (void)payload;
}

void mqttSetup(const char* brokerIP,
               uint16_t port,
               const char* clientID,
               const char* username,
               const char* password) {
    s_brokerIP = brokerIP ? brokerIP : "";
    s_port = port;
    s_clientID = clientID ? clientID : "";
    s_username = username ? username : "";
    s_password = password ? password : "";

    s_mqttClient.setServer(s_brokerIP.c_str(), s_port);
    s_mqttClient.setCallback(onDefaultMqttMessage);
}

bool mqttConnect() {
    if (s_clientID.length() == 0) {
        return false;
    }
    return s_mqttClient.connect(s_clientID.c_str(), s_username.c_str(), s_password.c_str());
}

bool mqttIsConnected() {
    return s_mqttClient.connected();
}

void mqttLoop() {
    s_mqttClient.loop();
    mqttBroadcastIpIfDue(false);

    if (!s_mqttClient.connected()) {
        return;
    }

    unsigned long now = millis();
    if (now - s_lastSubscriptionRefreshMillis >= MQTT_SUBSCRIPTION_REFRESH_INTERVAL_MS) {
        bool subscribed = s_mqttClient.subscribe(ESP8266_MQTT_ACTION_TOPIC);
        s_lastSubscriptionRefreshMillis = now;
        Serial.print("MQTT periodic subscription refresh ");
        Serial.println(subscribed ? "ok" : "failed");
    }
}

bool mqttPublish(const char* payload, const char* topic) {
    if (WiFi.status() != WL_CONNECTED) {
        return false;
    }
    if (!s_mqttClient.connected()) {
        if (!mqttConnect()) {
            return false;
        }
    }

    bool ok = s_mqttClient.publish(topic, payload);
    if (ok) {
        s_lastPublishMillis = millis();
    }
    return ok;
}

unsigned long mqttGetLastPublishMillis() {
    return s_lastPublishMillis;
}

void mqttSetCallback(void (*callback)(char* topic, byte* payload, unsigned int length)) {
    s_mqttClient.setCallback(callback ? callback : onDefaultMqttMessage);
}

bool mqttSubscribe(const char* topic) {
    if (WiFi.status() != WL_CONNECTED) {
        return false;
    }
    if (!s_mqttClient.connected()) {
        if (!mqttConnect()) {
            return false;
        }
    }
    return s_mqttClient.subscribe(topic);
}

void mqttBroadcastIpIfDue(bool force) {
    if (WiFi.status() != WL_CONNECTED) {
        return;
    }
    if (!s_mqttClient.connected()) {
        if (!mqttConnect()) {
            return;
        }
    }

    unsigned long now = millis();
    if (force || (now - s_lastIpBroadcastMillis >= MQTT_IP_BROADCAST_INTERVAL_MS)) {
        String ip = WiFi.localIP().toString();
        if (s_mqttClient.publish(MQTT_IP_TOPIC, ip.c_str())) {
            s_lastIpBroadcastMillis = now;
        }
    }
}
