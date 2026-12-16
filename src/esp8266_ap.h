#pragma once
// ESP8266 Async Web Server libraries
#include <ESPAsyncTCP.h>              // ESP8266Async/ESPAsyncTCP
#include <ESPAsyncWebServer.h>        // ESP8266Async/ESPAsyncWebServer
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP.h>
#include <Preferences.h>

// Web server functions
bool initLittleFS();
void initWebServer(uint16_t port = 80);
void startWebServer();
void stopWebServer();
void setupWiFi();
void handleWiFiConnection();

// Thermostat control functions
void setTargetTemperature(int temp);
int getTargetTemperature();
void setFanState(bool state);
void setFanMode(uint8_t mode);
int getFanMode();
const char* getFanModeString();
void setHeatMode(bool enabled);
void setColdMode(bool enabled);
void sendSSEUpdate();

// Network/config getters for runtime services (MQTT, etc.)
const String& getWifiSsid();
const String& getWifiPassword();
const String& getMqttBrokerIp();
int getMqttPort();
const String& getMqttClientId();
const String& getMqttUsername();
const String& getMqttPassword();

