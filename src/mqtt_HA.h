#ifndef MQTT_HA_H
#define MQTT_HA_H

#include <Arduino.h>

#define MQTT_IP_TOPIC "esp8266/smart-thermostat/ip"
#define MQTT_IP_BROADCAST_INTERVAL_MS (60 * 1000UL)
#define ESP8266_MQTT_ACTION_TOPIC "esp8266/smart-thermostat/action"
#define ESP8266_MQTT_STATUS_TOPIC "esp8266/smart-thermostat/status"

void mqttSetup(const char* brokerIP,
               uint16_t port,
               const char* clientID,
               const char* username,
               const char* password);

bool mqttConnect();
bool mqttIsConnected();
void mqttLoop();
void mqttBroadcastIpIfDue(bool force = false);
bool mqttPublish(const char* payload, const char* topic);
unsigned long mqttGetLastPublishMillis();
void mqttSetCallback(void (*callback)(char* topic, byte* payload, unsigned int length));
bool mqttSubscribe(const char* topic);

#endif
