#include <Arduino.h>
#include <Wire.h>
#include <PCF8575.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_SHT4x.h>
#include <ESP8266WiFi.h>
#include <ArduinoJson.h>
#include "esp8266_ap.h"
#include "mqtt_HA.h"
#include "processMessageQueue.h"

// I2C pin definitions for ESP8266 Wemos D1 Mini
// Default pins: SDA = GPIO4 (D2), SCL = GPIO5 (D1)
#define I2C_SDA_PIN 4
#define I2C_SCL_PIN 5

// I2C device addresses
#define PCF8575_ADDRESS 0x24  // PCF8575 I2C address
#define SHT40_ADDRESS 0x44    // SHT40 sensor address
#define OLED_ADDRESS 0x3C     // OLED display address
#define DISPLAY_UPDATE_INTERVAL 1000  // 1 second
#define SSE_UPDATE_INTERVAL 10000  // 10 seconds
#define MQTT_STATUS_INTERVAL_MS 60000  // 60 seconds
#define SENSOR_READ_INTERVAL 60000  // 60 seconds

// OLED display configuration (0.96" 128x64 SSD1306 I2C OLED Module)
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1  // No reset pin needed for I2C

// Relay pins on PCF8575 (P00-P02)
#define FAN_PIN 13   // P00 - Fan
#define HEAT_PIN 14  // P01 - Heat
#define COLD_PIN 15  // P02 - Cold
#define SCREEN_ROTATION 0 // 0=normal, 1=90° rotated, 2=180° rotated, 3=270° rotated
#define TEMPERATURE_ALLOWANCE 2

// Button pins on PCF8575 (P00-P03 for Button 1-4)
// Buttons are pulled to ground, so pressed = LOW
#define BUTTON_1_PIN 0  // P00
#define BUTTON_2_PIN 1  // P01
#define BUTTON_3_PIN 2  // P02
#define BUTTON_4_PIN 3  // P03

// Up/Down control pins on PCF8575
#define DOWN_PIN 8   // P08 - Down control
#define UP_PIN 9     // P09 - Up control

// Number of relays and buttons
#define NUM_RELAYS 3
#define NUM_BUTTONS 4
#define RELAY_ON_STATE LOW
#define RELAY_OFF_STATE HIGH

// Relay states (actual relay output states)
bool fanState = false;
bool heatState = false;
bool coldState = false;

enum FanMode : uint8_t {
    FAN_MODE_ON = 0,
    FAN_MODE_OFF = 1,
    FAN_MODE_AUTO = 2
};

FanMode fanMode = FAN_MODE_AUTO;

// Temperature control modes (set by buttons)
bool heatMode = false;  // Heat mode enabled
bool coldMode = false;  // Cold mode enabled
bool renderDisplay = false;
bool renderModeDisplay = false;
bool publishChanges = false;

// Temperature setting (in Fahrenheit)
int temperatureF = 70;  // Default temperature
#define TEMP_MIN 20
#define TEMP_MAX 100

// OLED display instance
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// SHT40 sensor instance
Adafruit_SHT4x sht4 = Adafruit_SHT4x();

// Button pin array
const uint8_t buttonPins[NUM_BUTTONS] = {BUTTON_1_PIN, BUTTON_2_PIN, BUTTON_3_PIN, BUTTON_4_PIN};

// Button state tracking (buttons pulled to ground, so pressed = LOW, idle = HIGH)
int lastButtonStates[NUM_BUTTONS] = {HIGH, HIGH, HIGH};

// Up/Down button state tracking
int lastUpState = HIGH;
int lastDownState = HIGH;
unsigned long upButtonHoldStartTime = 0;
unsigned long downButtonHoldStartTime = 0;
unsigned long upButtonLastRepeatTime = 0;
unsigned long downButtonLastRepeatTime = 0;
bool upButtonHeld = false;
bool downButtonHeld = false;
#define BUTTON_HOLD_DELAY_MS 500    // Initial delay before repeat starts (500ms)
#define BUTTON_REPEAT_INTERVAL_MS 100  // Repeat interval while held (100ms)
#define DISPLAY_TIMEOUT_MS 20000     // Turn display off after 20 seconds of inactivity

// Display state
bool displayOn = true;
unsigned long lastActivityTime = 0;
IPAddress previousIP(0, 0, 0, 0);

// PCF8575 instance
PCF8575 pcf8575(PCF8575_ADDRESS);

// Function forward declarations
void scanI2C();
void setup();
void loop();
void updateDisplay();
void updateTemperatureDisplay();
void fan_heat_cold_control();
void up_down_control();
void readSHT40();
void temperature_control();
void setTargetTemperature(int temp);
int getTargetTemperature();
void updateTemperatureDisplayAsync();
void updateIpAddressDisplay();
void turnDisplayOn();
void turnDisplayOff();
void checkDisplayTimeout();
void onMqttMessage(char* topic, byte* payload, unsigned int length);
void publishMqttStatus();
void setFanMode(uint8_t mode);
int getFanMode();
const char* getFanModeString();
void setHeatMode(bool enabled);
void setColdMode(bool enabled);
void applyFanRelayFromMode();

// Scan I2C bus to verify devices are present
void scanI2C() {
    Serial.println("\nScanning I2C bus...");
    byte error, address;
    int nDevices = 0;
    
    for (address = 0x08; address < 0x78; address++) {
        Wire.beginTransmission(address);
        error = Wire.endTransmission();
        
        if (error == 0) {
            Serial.print("I2C device found at address 0x");
            if (address < 16) Serial.print("0");
            Serial.print(address, HEX);
            Serial.print(" (");
            Serial.print(address);
            Serial.print(")");
            
            if (address == PCF8575_ADDRESS) {
                Serial.print(" -> PCF8575");
            } else if (address == SHT40_ADDRESS) {
                Serial.print(" -> SHT40");
            }
            Serial.println();
            nDevices++;
        }
    }
    
    if (nDevices == 0) {
        Serial.println("No I2C devices found!");
    } else {
        Serial.print("Found ");
        Serial.print(nDevices);
        Serial.println(" device(s)");
    }
    Serial.println();
}

void setup() {
    Serial.begin(9600);
    // Initialize I2C with custom pins for ESP8266
    Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
    delay(10);
    
    // Scan I2C bus to verify devices
    scanI2C();
    
    // Verify PCF8575 is at address 0x24
    Serial.print("\nVerifying PCF8575 at address 0x");
    Serial.print(PCF8575_ADDRESS, HEX);
    Serial.println(" (0x24)...");
    Wire.beginTransmission(PCF8575_ADDRESS);
    byte error = Wire.endTransmission();
    // if (error != 0) {
    //     Serial.print("FATAL: PCF8575 not found at address 0x");
    //     Serial.print(PCF8575_ADDRESS, HEX);
    //     Serial.println(" (0x24). Check wiring and address jumpers.");
    //     Serial.println("Make sure A0, A1, A2 jumpers are set for address 0x24.");
    //     while (1) {
    //         delay(1000);
    //     }
    // }
    // Serial.println("PCF8575 detected at address 0x24");
    
    // // Initialize PCF8575
    // if (!pcf8575.begin()) {
    //     Serial.println("FATAL: PCF8575 initialization failed.");
    //     while (1) {
    //         delay(1000);
    //     }
    // }

    if (error == 0) {
        if (pcf8575.begin()) {
            Serial.println("PCF8575 initialization successful.");
        }else{
            Serial.println("FATAL: PCF8575 initialization failed.");
            Serial.println("skipping PCF8575 initialization");
        }
    }else{
        Serial.print("FATAL: PCF8575 not found at address 0x");
        Serial.print(PCF8575_ADDRESS, HEX);
        Serial.println(" (0x24). Check wiring and address jumpers.");
        Serial.println("Make sure A0, A1, A2 jumpers are set for address 0x24.");
    }
    
    // Initialize OLED display
    if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
        Serial.println("WARNING: OLED display not found at 0x3C. Continuing without display.");
    } else {
        Serial.println("OLED display initialized at 0x3C");
        // Set display rotation (0=normal, 1=90° rotated, 2=180° rotated, 3=270° rotated)
        display.setRotation(SCREEN_ROTATION);
        display.clearDisplay();
        display.setTextSize(2);
        display.setTextColor(SSD1306_WHITE);
        display.display();
    }
    
    // Initialize display state and activity timer
    displayOn = true;
    lastActivityTime = millis();
    
    // Initialize SHT40 sensor
    if (!sht4.begin()) {
        Serial.println("WARNING: SHT40 not found at 0x44. Continuing without sensor.");
    } else {
        Serial.println("SHT40 initialized at 0x44");
        sht4.setPrecision(SHT4X_HIGH_PRECISION);
        sht4.setHeater(SHT4X_NO_HEATER);
    }
    
    // Configure relay pins (P00-P02) as outputs and set to OFF
    Serial.println("\nInitializing relays...");
    pcf8575.write(FAN_PIN, RELAY_OFF_STATE);
    pcf8575.write(HEAT_PIN, RELAY_OFF_STATE);
    pcf8575.write(COLD_PIN, RELAY_OFF_STATE);
    fanState = false;
    heatState = false;
    coldState = false;
    
    // Configure button pins (P00-P03) as inputs
    // On PCF8575, writing HIGH configures pin as input (quasi-bidirectional)
    Serial.println("\nInitializing buttons...");
    for (uint8_t i = 0; i < NUM_BUTTONS; i++) {
        pcf8575.write(buttonPins[i], HIGH);  // Set as input
        lastButtonStates[i] = pcf8575.read(buttonPins[i]);  // Read initial state
    }
    
    // Configure up/down control pins (P08-P09) as inputs
    pcf8575.write(UP_PIN, HIGH);    // Set as input
    pcf8575.write(DOWN_PIN, HIGH);   // Set as input
    lastUpState = pcf8575.read(UP_PIN);
    lastDownState = pcf8575.read(DOWN_PIN);
    
    delay(10);
    Serial.println("\nSetup complete. Ready for button presses.");
    
    // Initialize WiFi and Web Server
    Serial.println("\nInitializing WiFi...");
    setupWiFi();
    initWebServer(80);
    startWebServer();

    if (getMqttBrokerIp().length() > 0 && getMqttClientId().length() > 0) {
        mqttSetup(getMqttBrokerIp().c_str(),
                  (uint16_t)getMqttPort(),
                  getMqttClientId().c_str(),
                  getMqttUsername().c_str(),
                  getMqttPassword().c_str());
        mqttSetCallback(onMqttMessage);

        if (mqttConnect()) {
            Serial.println("MQTT connected");
            mqttSubscribe(ESP8266_MQTT_ACTION_TOPIC);
            Serial.println("MQTT subscribed to action topic");
            mqttBroadcastIpIfDue(true);
            readSHT40();  // Get a real sensor reading before the initial status publish.
            publishMqttStatus();  // Publish full status immediately so HA entities aren't left unavailable after boot.
        } else {
            Serial.println("MQTT connect failed");
        }
    } else {
        Serial.println("MQTT config missing, skipping MQTT setup");
    }
    
    // Initial display update
    updateDisplay();
}

// Read SHT40 sensor data
float currentTemperatureF = 0.0;
float currentHumidity = 0.0;
bool sht40Available = false;

void readSHT40() {
    sensors_event_t humidity, temp;
    if (sht4.getEvent(&humidity, &temp)) {
        // Convert Celsius to Fahrenheit
        currentTemperatureF = (temp.temperature * 9.0 / 5.0) + 32.0;
        currentHumidity = humidity.relative_humidity;
        sht40Available = true;
    } else {
        sht40Available = false;
    }
}

// Update the OLED display
void updateDisplay() {
    // Turn display on if it was off (any display update means activity)
    if (!displayOn) {
        turnDisplayOn();
    } else {
        lastActivityTime = millis();  // Reset activity timer on any display update
    }
    
    display.clearDisplay();
    display.setTextSize(2);
    display.setTextColor(SSD1306_WHITE);
    
    // Fan mode in top left corner: ON => "Fan", AUTO => "Auto", OFF => nothing.
    if (fanMode == FAN_MODE_ON) {
        display.setCursor(0, 0);
        display.print("Fan");
    } else if (fanMode == FAN_MODE_AUTO) {
        display.setCursor(0, 0);
        display.print("Auto");
    }
    
    // Heat or Cold mode in top right corner (shows mode, not relay state)
    if (heatMode) {
        // Calculate position to align right (128 pixels wide, text size 2 = ~12 pixels per char, "Heat" = 4 chars = 48 pixels)
        display.setCursor(SCREEN_WIDTH - 48, 0);
        display.print("Heat");
    } else if (coldMode) {
        // "Cold" = 4 chars = 48 pixels
        display.setCursor(SCREEN_WIDTH - 48, 0);
        display.print("Cold");
    }
    
    // Display controlled temperature (SET) and current temperature (NOW)
    display.setTextSize(1);  // Smaller text to fit both lines
    
    // SET temperature (controlled setpoint)
    display.setCursor(0, 24);
    display.print("SET: ");
    display.print(temperatureF);
    display.print("F");
    
    // NOW temperature and HUM humidity (SHT40 reading)
    display.setCursor(0, 36);
    display.print("NOW: ");
    if (sht40Available) {
        display.print((int)currentTemperatureF);
        display.print("F  HUM: ");
        display.print((int)currentHumidity);
        display.print("%");
    } else {
        display.print("---F  HUM: ---%");
    }
    
    display.display();
}

// Set target temperature (can be called from web server)
void setTargetTemperature(int temp) {
    if (temp < TEMP_MIN || temp > TEMP_MAX || temperatureF == temp) {
        return;
    }
    temperatureF = temp;
    updateTemperatureDisplayAsync();
    publishChanges = true;
}

void setFanState(bool state) {
    setFanMode(state ? FAN_MODE_ON : FAN_MODE_OFF);
}

void setFanMode(uint8_t mode) {
    if (mode > FAN_MODE_AUTO) {
        return;
    }
    if (fanMode == static_cast<FanMode>(mode)) {
        return;
    }
    fanMode = static_cast<FanMode>(mode);
    applyFanRelayFromMode();
    publishChanges = true;
}

void setHeatMode(bool enabled) {
    bool changed = (heatMode != enabled) || (enabled && coldMode);
    if (!changed) {
        return;
    }
    heatMode = enabled;
    if (enabled) {
        coldMode = false;
        coldState = false;
        pcf8575.write(COLD_PIN, RELAY_OFF_STATE);
    }
    publishChanges = true;
}

void setColdMode(bool enabled) {
    bool changed = (coldMode != enabled) || (enabled && heatMode);
    if (!changed) {
        return;
    }
    coldMode = enabled;
    if (enabled) {
        heatMode = false;
        heatState = false;
        pcf8575.write(HEAT_PIN, RELAY_OFF_STATE);
    }
    publishChanges = true;
}

int getFanMode() {
    return static_cast<int>(fanMode);
}

const char* getFanModeString() {
    if (fanMode == FAN_MODE_ON) {
        return "on";
    }
    if (fanMode == FAN_MODE_OFF) {
        return "off";
    }
    return "auto";
}

void applyFanRelayFromMode() {
    bool desiredFanState = false;

    if (fanMode == FAN_MODE_ON) {
        desiredFanState = true;
    } else if (fanMode == FAN_MODE_OFF) {
        desiredFanState = false;
    } else {
        // AUTO: fan follows cooling relay.
        desiredFanState = coldState;
    }

    if (fanState != desiredFanState) {
        fanState = desiredFanState;
        pcf8575.write(FAN_PIN, fanState ? RELAY_ON_STATE : RELAY_OFF_STATE);
        renderModeDisplay = true;
    }
}

// Get target temperature
int getTargetTemperature() {
    return temperatureF;
}

// Update only the temperature number on display
void updateTemperatureDisplay() {
    // Clear only the SET temperature area (0, 24 to end of first line)
    display.fillRect(0, 24, SCREEN_WIDTH, 12, SSD1306_BLACK);
    
    // Redraw SET temperature
    display.setCursor(0, 24);
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.print("SET: ");
    display.print(temperatureF);
    display.print("F");
    display.display();
}

void updateTemperatureDisplayAsync() {
    // Clear only the SET temperature area (0, 24 to end of first line)
    display.fillRect(0, 24, SCREEN_WIDTH, 12, SSD1306_BLACK);
    
    // Redraw SET temperature
    display.setCursor(0, 24);
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.print("SET: ");
    display.print(temperatureF);
    display.print("F");
    renderDisplay = true;
}

void updateIpAddressDisplay() {
    IPAddress currentIP;

    if (WiFi.status() == WL_CONNECTED) {
        currentIP = WiFi.localIP();
    } else {
        currentIP = WiFi.softAPIP();
    }

    if (currentIP == previousIP) {
        return;
    }

    previousIP = currentIP;
    display.fillRect(0, 48, SCREEN_WIDTH, 12, SSD1306_BLACK);
    display.setCursor(0, 48);
    display.print("IP: ");
    display.print(currentIP);
}

void fan_heat_cold_control() {
    // Read all button states from PCF8575
    for (uint8_t i = 0; i < NUM_BUTTONS; i++) {
        int currentButtonState = pcf8575.read(buttonPins[i]);
        
        // Check if button state changed
        if (currentButtonState != lastButtonStates[i]) {
            // Button pressed (transition from HIGH to LOW) - toggle mode or fan
            if (currentButtonState == LOW && lastButtonStates[i] == HIGH) {
                if (i == 0) {
                    // Button 1 (P00) - Cycle fan mode: ON -> OFF -> AUTO -> ON
                    setFanMode((static_cast<uint8_t>(fanMode) + 1) % 3);
                    updateDisplay();  // Update display when fan state changes
                } else if (i == 1) {
                    // Button 2 (P01) - Toggle Heat Mode
                    setHeatMode(!heatMode);
                    // Temperature control function will handle heat relay based on temperature
                    updateDisplay();  // Update display when mode changes
                } else if (i == 2) {
                    // Button 3 (P02) - Toggle Cold Mode
                    setColdMode(!coldMode);
                    // Temperature control function will handle cold relay based on temperature
                    updateDisplay();  // Update display when mode changes
                } else if (i == 3) {
                    // Button 4 (P03) - Toggle display on/off
                    if (displayOn) {
                        turnDisplayOff();
                    } else {
                        turnDisplayOn();
                        updateDisplay();  // Refresh display when turning on
                    }
                }
            }
            
            lastButtonStates[i] = currentButtonState;
        }
    }
}

// Temperature-based relay control
void temperature_control() {
    // Only control relays if we have valid temperature reading
    if (!sht40Available) {
        return;  // Can't control without temperature reading
    }
    
    // Heat mode: turn on heat relay if current temp is below setpoint
    if (heatMode) {

        // turn on heat relay if current temp is at or below setpoint
        if (currentTemperatureF <= temperatureF) {
            heatState = true;
            pcf8575.write(HEAT_PIN, RELAY_ON_STATE);
            updateDisplay();
        
        // turn off heat relay if current temp is at or above setpoint + allowance
        } else if (currentTemperatureF >= temperatureF + TEMPERATURE_ALLOWANCE) {
            heatState = false;
            pcf8575.write(HEAT_PIN, RELAY_OFF_STATE);
            updateDisplay();
        }
        
    } else {
        // Heat mode off - ensure heat relay is off
        if (heatState) {
            heatState = false;
            pcf8575.write(HEAT_PIN, RELAY_OFF_STATE);
            updateDisplay();
        }
    }
    
    // Cold mode: turn on cold relay if current temp is above setpoint
    if (coldMode) {
        // turn on cold relay if current temp is at or above setpoint
        if (currentTemperatureF >= temperatureF) {
            coldState = true;
            pcf8575.write(COLD_PIN, RELAY_ON_STATE);
            updateDisplay();
        
        // turn off cold relay if current temp is at or below setpoint - allowance
        } else if (currentTemperatureF <= temperatureF - TEMPERATURE_ALLOWANCE) {
            coldState = false;
            pcf8575.write(COLD_PIN, RELAY_OFF_STATE);
            updateDisplay();
        }
    } else {
        // Cold mode off - ensure cold relay is off
        if (coldState) {
            coldState = false;
            pcf8575.write(COLD_PIN, RELAY_OFF_STATE);
            updateDisplay();
        }
    }

    // Keep fan relay synchronized with selected fan mode.
    applyFanRelayFromMode();
}

// Turn display on
void turnDisplayOn() {
    if (!displayOn) {
        displayOn = true;
        display.ssd1306_command(SSD1306_DISPLAYON);
    }
    lastActivityTime = millis();  // Reset activity timer
}

// Turn display off
void turnDisplayOff() {
    if (displayOn) {
        displayOn = false;
        display.ssd1306_command(SSD1306_DISPLAYOFF);
    }
}

// Check and handle display timeout
void checkDisplayTimeout() {
    if (!displayOn) {
        return;  // Display already off, no need to check
    }
    
    unsigned long currentTime = millis();
    if (currentTime - lastActivityTime >= DISPLAY_TIMEOUT_MS) {
        turnDisplayOff();
    }
}

void up_down_control() {
    unsigned long currentTime = millis();
    
    // Read up button state (P09)
    int currentUpState = pcf8575.read(UP_PIN);
    if (currentUpState != lastUpState) {
        if (currentUpState == LOW && lastUpState == HIGH) {
            // Up button pressed - start hold timer
            turnDisplayOn();  // Turn on display and reset activity timer
            upButtonHoldStartTime = currentTime;
            upButtonLastRepeatTime = currentTime;
            upButtonHeld = true;
            // Immediate increment on first press
            if (temperatureF < TEMP_MAX) {
                setTargetTemperature(temperatureF + 1);
                updateTemperatureDisplay();
            }
            Serial.println("up pressed");
        } else if (currentUpState == HIGH && lastUpState == LOW) {
            // Up button released
            upButtonHeld = false;
            upButtonHoldStartTime = 0;
            upButtonLastRepeatTime = 0;
        }
        lastUpState = currentUpState;
    }
    
    // Handle continuous increment while up button is held
    if (upButtonHeld && currentUpState == LOW) {
        unsigned long holdDuration = currentTime - upButtonHoldStartTime;
        if (holdDuration > BUTTON_HOLD_DELAY_MS) {
            // Check if it's time for next repeat
            if (currentTime - upButtonLastRepeatTime >= BUTTON_REPEAT_INTERVAL_MS) {
                if (temperatureF < TEMP_MAX) {
                    setTargetTemperature(temperatureF + 1);
                    updateTemperatureDisplay();
                }
                upButtonLastRepeatTime = currentTime;
            }
        }
    }
    
    // Read down button state (P08)
    int currentDownState = pcf8575.read(DOWN_PIN);
    if (currentDownState != lastDownState) {
        if (currentDownState == LOW && lastDownState == HIGH) {
            // Down button pressed - start hold timer
            turnDisplayOn();  // Turn on display and reset activity timer
            downButtonHoldStartTime = currentTime;
            downButtonLastRepeatTime = currentTime;
            downButtonHeld = true;
            // Immediate decrement on first press
            if (temperatureF > TEMP_MIN) {
                setTargetTemperature(temperatureF - 1);
                updateTemperatureDisplay();
            }
            Serial.println("down pressed");
        } else if (currentDownState == HIGH && lastDownState == LOW) {
            // Down button released
            downButtonHeld = false;
            downButtonHoldStartTime = 0;
            downButtonLastRepeatTime = 0;
        }
        lastDownState = currentDownState;
    }
    
    // Handle continuous decrement while down button is held
    if (downButtonHeld && currentDownState == LOW) {
        unsigned long holdDuration = currentTime - downButtonHoldStartTime;
        if (holdDuration > BUTTON_HOLD_DELAY_MS) {
            // Check if it's time for next repeat
            if (currentTime - downButtonLastRepeatTime >= BUTTON_REPEAT_INTERVAL_MS) {
                if (temperatureF > TEMP_MIN) {
                    setTargetTemperature(temperatureF - 1);
                    updateTemperatureDisplay();
                }
                downButtonLastRepeatTime = currentTime;
            }
        }
    }
}

void read_sht40() {
     // Read SHT40 sensor periodically (every 60 seconds)
     static unsigned long lastSensorRead = 0;
     unsigned long currentTime = millis();
     if (lastSensorRead == 0 || (currentTime - lastSensorRead >= 60000)) {
         readSHT40();
         
        // Update only the NOW line and IP line on display
        display.fillRect(0, 36, SCREEN_WIDTH, 24, SSD1306_BLACK);
        display.setCursor(0, 36);
        display.setTextSize(1);
        display.setTextColor(SSD1306_WHITE);
        display.print("NOW: ");
         if (sht40Available) {
             display.print((int)currentTemperatureF);
             display.print("F  HUM: ");
             display.print((int)currentHumidity);
             display.print("%");
         } else {
             display.print("---F  HUM: ---%");
         }
        
        lastSensorRead = currentTime;
     }
}

void onMqttMessage(char* topic, byte* payload, unsigned int length) {
    if (!processMqtt(topic, payload, length)) {
        Serial.print("MQTT message ignored/invalid on topic ");
        Serial.println(topic);
    }
}

void publishMqttStatus() {
    JsonDocument doc;
    Serial.println("Publishing MQTT status update...");
    doc["temperature"] = currentTemperatureF;
    doc["humidity"] = currentHumidity;
    doc["setpoint"] = getTargetTemperature();
    doc["heat_mode"] = heatMode;
    doc["cold_mode"] = coldMode;
    doc["fan_state"] = fanState;  // Backward-compatible relay state field.
    doc["fan_mode"] = getFanModeString();
    doc["ip"] = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : WiFi.softAPIP().toString();

    String json;
    serializeJson(doc, json);
    if (mqttPublish(json.c_str(), ESP8266_MQTT_STATUS_TOPIC)){
        Serial.println("MQTT status published successfully");
    } else {
        Serial.println("Failed to publish MQTT status");
    }
    
}

void loop() {
    fan_heat_cold_control();
    up_down_control();
    temperature_control();  // Check temperature and control heat/cold relays
    handleWiFiConnection();  // Handle WiFi connection status and mode switching
    checkDisplayTimeout();   // Check if display should be turned off due to inactivity
    mqttLoop();

    // Send SSE updates every 5 seconds
    static unsigned long lastSSEUpdate = 0;
    static unsigned long lastMqttUpdate = 0;
    static unsigned long lastMqttReconnectAttempt = 0;
    static unsigned long lastDisplayUpdate = 0;
    static unsigned long lastModeDisplayUpdate = 0;
    #define MODE_DISPLAY_UPDATE_INTERVAL 1000  // 1 second

    unsigned long currentTime = millis();
    if (currentTime - lastSSEUpdate >= SSE_UPDATE_INTERVAL) {
        read_sht40();
        updateIpAddressDisplay();
        renderDisplay = true;
        sendSSEUpdate();
        lastSSEUpdate = currentTime;
    }

    if (WiFi.status() == WL_CONNECTED && getMqttBrokerIp().length() > 0 && getMqttClientId().length() > 0) {
        if (!mqttIsConnected() && (currentTime - lastMqttReconnectAttempt >= 10000)) {
            if (mqttConnect()) {
                mqttSubscribe(ESP8266_MQTT_ACTION_TOPIC);
            }
            lastMqttReconnectAttempt = currentTime;
        }

        if (mqttIsConnected() && (publishChanges || (currentTime - lastMqttUpdate >= MQTT_STATUS_INTERVAL_MS))) {
            publishMqttStatus();
            mqttBroadcastIpIfDue(false);
            lastMqttUpdate = currentTime;
            publishChanges = false;
        }
    }

    if (renderDisplay && (currentTime - lastDisplayUpdate >= DISPLAY_UPDATE_INTERVAL)) {
        display.display();
        renderDisplay = false;
        lastDisplayUpdate = currentTime;
    }

    if (renderModeDisplay && (currentTime - lastModeDisplayUpdate >= MODE_DISPLAY_UPDATE_INTERVAL)) {
        updateDisplay();
        renderModeDisplay = false;
        lastModeDisplayUpdate = currentTime;
    }
    
    // Small delay to prevent button bounce issues and reduce I2C traffic
    delay(10);
}
