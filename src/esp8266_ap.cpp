#include "esp8266_ap.h"

// External thermostat variables (declared in thermostat.cpp)
extern float currentTemperatureF;
extern float currentHumidity;
extern bool heatMode;
extern bool coldMode;
extern bool fanState;
extern bool heatState;
extern bool coldState;
extern bool sht40Available;
extern bool renderModeDisplay;

// WiFi configuration
const char* ap_ssid = "Thermostat-Config";
const char* ap_password = "config1234";

// Configuration storage
Preferences prefs;
String sta_ssid = "";
String sta_password = "";
bool wifi_enabled = true;
String mqtt_broker_ip = "";
int mqtt_port = 1883;
String mqtt_client_id = "";
String mqtt_username = "";
String mqtt_password = "";

// Load configuration from Preferences
void loadConfig() {
    prefs.begin("config", true);  // Read-only mode
    sta_ssid = prefs.getString("ssid", "");
    sta_password = prefs.getString("pass", "");
    wifi_enabled = prefs.getBool("wifi_enabled", true);
    mqtt_broker_ip = prefs.getString("mqtt_broker_ip", "");
    mqtt_port = prefs.getInt("mqtt_port", 1883);
    mqtt_client_id = prefs.getString("mqtt_client_id", "");
    mqtt_username = prefs.getString("mqtt_username", "");
    mqtt_password = prefs.getString("mqtt_password", "");
    prefs.end();
    Serial.println("Configuration loaded from Preferences");
}

// Save configuration to Preferences
void saveConfig() {
    prefs.begin("config", false);  // Read-write mode
    prefs.putString("ssid", sta_ssid);
    prefs.putString("pass", sta_password);
    prefs.putBool("wifi_enabled", wifi_enabled);
    prefs.putString("mqtt_broker_ip", mqtt_broker_ip);
    prefs.putInt("mqtt_port", mqtt_port);
    prefs.putString("mqtt_client_id", mqtt_client_id);
    prefs.putString("mqtt_username", mqtt_username);
    prefs.putString("mqtt_password", mqtt_password);
    prefs.end();
    Serial.println("Configuration saved to Preferences");
}

// Web server instance
AsyncWebServer* server = nullptr;
AsyncEventSource* events = nullptr;
uint16_t serverPort = 80;
bool routesRegistered = false;
bool apModeActive = false;

// Initialize LittleFS
bool initLittleFS() {
    if (!LittleFS.begin()) {
        Serial.println("LittleFS Mount Failed");
        return false;
    }
    Serial.println("LittleFS Mounted Successfully");
    return true;
}

// Setup WiFi - tries to connect, falls back to AP mode
void setupWiFi() {
    // Load configuration first
    loadConfig();

    // If Wi-Fi STA is disabled, stay in AP mode only
    if (!wifi_enabled) {
        Serial.println("WiFi STA is disabled, starting AP mode");
        WiFi.mode(WIFI_AP);
        WiFi.softAP(ap_ssid);

        IPAddress IP = WiFi.softAPIP();
        Serial.print("AP IP address: ");
        Serial.println(IP);
        apModeActive = true;
        return;
    }

    // Try to connect to WiFi if credentials are provided
    if (sta_ssid.length() > 0) {
        Serial.print("Connecting to WiFi: ");
        Serial.println(sta_ssid);
        
        WiFi.mode(WIFI_STA);
        WiFi.begin(sta_ssid.c_str(), sta_password.c_str());
        
        // Wait for connection with timeout
        int attempts = 0;
        while (WiFi.status() != WL_CONNECTED && attempts < 20) {
            delay(500);
            Serial.print(".");
            attempts++;
        }
        Serial.println();
        
        if (WiFi.status() == WL_CONNECTED) {
            Serial.print("WiFi connected! IP address: ");
            Serial.println(WiFi.localIP());
            apModeActive = false;
            return;
        } else {
            Serial.println("WiFi connection failed, starting AP mode");
        }
    }
    
    // Fall back to AP mode
    Serial.println("Starting Access Point mode");
    WiFi.mode(WIFI_AP);
    WiFi.softAP(ap_ssid);
    
    IPAddress IP = WiFi.softAPIP();
    Serial.print("AP IP address: ");
    Serial.println(IP);
    apModeActive = true;
}

// Handle WiFi connection status and switch modes if needed
void handleWiFiConnection() {
    static unsigned long lastCheck = 0;
    unsigned long currentTime = millis();
    
    // Check every 30 seconds
    if (currentTime - lastCheck < 30000) {
        return;
    }
    lastCheck = currentTime;

    // If STA was disabled from settings while connected, switch to AP mode
    if (!wifi_enabled && !apModeActive) {
        Serial.println("WiFi STA disabled, switching to AP mode");
        stopWebServer();
        setupWiFi();
        startWebServer();
        return;
    }
    
    // If we're in STA mode and disconnected, switch to AP mode
    if (!apModeActive && WiFi.status() != WL_CONNECTED) {
        Serial.println("WiFi disconnected, switching to AP mode");
        stopWebServer();
        setupWiFi();
        startWebServer();
    }
    // If we're in AP mode and have credentials, try to connect
    else if (wifi_enabled && apModeActive && sta_ssid.length() > 0) {
        Serial.println("Attempting to connect to WiFi...");
        WiFi.mode(WIFI_STA);
        WiFi.begin(sta_ssid.c_str(), sta_password.c_str());
        
        int attempts = 0;
        while (WiFi.status() != WL_CONNECTED && attempts < 10) {
            delay(500);
            attempts++;
        }
        
        if (WiFi.status() == WL_CONNECTED) {
            Serial.print("WiFi connected! IP address: ");
            Serial.println(WiFi.localIP());
            apModeActive = false;
            stopWebServer();
            startWebServer();
        } else {
            // Revert to AP mode
            WiFi.mode(WIFI_AP);
            WiFi.softAP(ap_ssid);
            apModeActive = true;
        }
    }
}

void initWebServer(uint16_t port) {
    serverPort = port;
    
    // Initialize LittleFS
    if (!initLittleFS()) {
        Serial.println("Failed to initialize LittleFS");
        return;
    }
    
    // Stop server if it's running
    if (server != nullptr) {
        server->end();
        delete server;
        server = nullptr;
        routesRegistered = false;
    }
    
    // Clean up events if it exists
    if (events != nullptr) {
        delete events;
        events = nullptr;
    }
    
    // Create new server instance
    server = new AsyncWebServer(serverPort);

    // Register routes only once
    if (!routesRegistered) {
        // Serve static files from LittleFS
        server->on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
            if (LittleFS.exists("/main.html")) {
                request->send(LittleFS, "/main.html", "text/html");
            } else {
                request->send(404, "text/plain", "main.html not found");
            }
        });

        // Serve CSS file
        server->on("/style.css", HTTP_GET, [](AsyncWebServerRequest* request) {
            if (LittleFS.exists("/style.css")) {
                request->send(LittleFS, "/style.css", "text/css");
            } else {
                request->send(404, "text/plain", "style.css not found");
            }
        });

        // Serve monitor page
        server->on("/monitor", HTTP_GET, [](AsyncWebServerRequest* request) {
            if (LittleFS.exists("/monitor.html")) {
                request->send(LittleFS, "/monitor.html", "text/html");
            } else {
                request->send(404, "text/plain", "monitor.html not found");
            }
        });

        // Config endpoint - returns JSON with current configuration
        server->on("/config", HTTP_GET, [](AsyncWebServerRequest* request) {
            JsonDocument doc;
            doc["ssid"] = sta_ssid;
            doc["pass"] = sta_password;
            doc["wifi_enabled"] = wifi_enabled;
            doc["mqtt_broker_ip"] = mqtt_broker_ip;
            doc["mqtt_port"] = mqtt_port;
            doc["mqtt_client_id"] = mqtt_client_id;
            doc["mqtt_username"] = mqtt_username;
            doc["mqtt_password"] = mqtt_password;
            
            String json;
            serializeJson(doc, json);
            request->send(200, "application/json", json);
        });

        // Server-Sent Events endpoint for real-time monitoring
        events = new AsyncEventSource("/events");
        events->onConnect([](AsyncEventSourceClient *client) {
            // Don't store or check lastId - causes memory issues on ESP8266
            client->send("connected", NULL, millis(), 1000);
        });
        server->addHandler(events);

        // Set target temperature endpoint
        server->on("/settarget", HTTP_GET, [](AsyncWebServerRequest* request) {
            if (request->hasParam("temp")) {
                int newTemp = request->getParam("temp")->value().toInt();
                // Validate temperature range (20-100 based on TEMP_MIN and TEMP_MAX)
                if (newTemp >= 20 && newTemp <= 100) {
                    setTargetTemperature(newTemp);
                    renderModeDisplay = true;
                    request->send(200, "text/html", "ok");
                } else {
                    request->send(400, "text/html", "error");
                }
            } else {
                request->send(400, "text/html", "error");
            }
        });

        // Set fan mode endpoint
        server->on("/setfan", HTTP_GET, [](AsyncWebServerRequest* request) {
            if (request->hasParam("mode")) {
                String mode = request->getParam("mode")->value();
                mode.toLowerCase();

                if (mode == "on") {
                    setFanMode(0);
                } else if (mode == "off") {
                    setFanMode(1);
                } else if (mode == "auto") {
                    setFanMode(2);
                } else {
                    request->send(400, "text/html", "error");
                    return;
                }
                renderModeDisplay = true;
                request->send(200, "text/html", "ok");
            } else if (request->hasParam("state")) {
                // Backward compatibility with old boolean fan API.
                bool newState = (request->getParam("state")->value() == "1" || request->getParam("state")->value() == "true");
                setFanState(newState);  // Maps true->ON, false->OFF
                renderModeDisplay = true;
                request->send(200, "text/html", "ok");
            } else {
                request->send(400, "text/html", "error");
            }
        });

        // Set heat mode endpoint
        server->on("/setheat", HTTP_GET, [](AsyncWebServerRequest* request) {
            if (request->hasParam("state")) {
                bool newState = (request->getParam("state")->value() == "1" || request->getParam("state")->value() == "true");
                setHeatMode(newState);
                renderModeDisplay = true;
                request->send(200, "text/html", "ok");
            } else {
                request->send(400, "text/html", "error");
            }
        });

        // Set cold mode endpoint
        server->on("/setcold", HTTP_GET, [](AsyncWebServerRequest* request) {
            if (request->hasParam("state")) {
                bool newState = (request->getParam("state")->value() == "1" || request->getParam("state")->value() == "true");
                setColdMode(newState);
                renderModeDisplay = true;
                request->send(200, "text/html", "ok");
            } else {
                request->send(400, "text/html", "error");
            }
        });

        // Status endpoint - returns JSON with current system status
        server->on("/status", HTTP_GET, [](AsyncWebServerRequest* request) {
            JsonDocument doc;
            doc["wifi_mode"] = apModeActive ? "AP" : "STA";
            doc["ip_address"] = apModeActive ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
            doc["ssid"] = apModeActive ? String(ap_ssid) : WiFi.SSID();
            doc["rssi"] = WiFi.RSSI();
            doc["connected"] = !apModeActive;
            
            // Add thermostat status
            doc["temperature"] = currentTemperatureF;
            doc["humidity"] = currentHumidity;
            doc["setpoint"] = getTargetTemperature();
            doc["heat_mode"] = heatMode;
            doc["cold_mode"] = coldMode;
            doc["fan_state"] = fanState;  // Backward-compatible relay state field.
            doc["fan_mode"] = getFanModeString();
            doc["fan_relay"] = fanState;
            doc["heat_relay"] = heatState;
            doc["cold_relay"] = coldState;
            doc["sensor_available"] = sht40Available;
            
            String json;
            serializeJson(doc, json);
            request->send(200, "application/json", json);
        });

        // Settings endpoint - handles form submission (GET or POST)
        auto handleSettingsUpdate = [](AsyncWebServerRequest* request) {
            bool isPost = (request->method() == HTTP_POST);
            auto getValue = [request, isPost](const char* key) -> String {
                if (request->hasParam(key)) {
                    return request->getParam(key)->value();
                }
                if (isPost && request->hasParam(key, true)) {
                    return request->getParam(key, true)->value();
                }
                return "";
            };

            // Get all parameters
            String value = getValue("ssid");
            if (value.length() > 0) sta_ssid = value;
            value = getValue("pass");
            if (value.length() > 0) sta_password = value;
            value = getValue("wifi_enabled");
            if (value.length() > 0) wifi_enabled = (value == "1" || value == "true" || value == "on");
            value = getValue("mqtt_broker_ip");
            if (value.length() > 0) mqtt_broker_ip = value;
            value = getValue("mqtt_port");
            if (value.length() > 0) mqtt_port = value.toInt();
            value = getValue("mqtt_client_id");
            if (value.length() > 0) mqtt_client_id = value;
            value = getValue("mqtt_username");
            if (value.length() > 0) mqtt_username = value;
            value = getValue("mqtt_password");
            if (value.length() > 0) mqtt_password = value;
            
            Serial.println("Received settings:");
            Serial.println("  SSID: " + sta_ssid);
            Serial.println("  WiFi Enabled: " + String(wifi_enabled ? "true" : "false"));
            Serial.println("  MQTT Broker: " + mqtt_broker_ip);
            Serial.println("  MQTT Port: " + String(mqtt_port));
            Serial.println("  MQTT Client ID: " + mqtt_client_id);
            
            // Save to Preferences
            saveConfig();
            
            // Return success page
            String html = "<!DOCTYPE html><html><head><title>Settings Saved</title>";
            html += "<style>body{font-family:Arial;margin:40px;background:#f0f0f0;}";
            html += ".container{background:white;padding:20px;border-radius:10px;max-width:500px;}";
            html += "a{color:#4CAF50;text-decoration:none;}a:hover{text-decoration:underline;}</style></head><body>";
            html += "<div class='container'><h1>Settings Saved</h1>";
            html += "<p>Configuration saved successfully. Device will restart to apply changes.</p>";
            html += "<p><a href='/'>Back to Home</a></p>";
            html += "<p><a href='/restart'>Restart Now</a></p>";
            html += "</div></body></html>";
            request->send(200, "text/html", html);
        };
        server->on("/setting", HTTP_POST, handleSettingsUpdate);

        // Reset endpoint - clears all preferences
        server->on("/reset", HTTP_GET, [](AsyncWebServerRequest* request) {
            Serial.println("Resetting all preferences...");
            prefs.begin("config", false);
            prefs.clear();
            prefs.end();
            
            // Reset variables
            sta_ssid = "";
            sta_password = "";
            wifi_enabled = true;
            mqtt_broker_ip = "";
            mqtt_port = 1883;
            mqtt_client_id = "";
            mqtt_username = "";
            mqtt_password = "";
            
            String html = "<!DOCTYPE html><html><head><title>Settings Reset</title>";
            html += "<style>body{font-family:Arial;margin:40px;background:#f0f0f0;}";
            html += ".container{background:white;padding:20px;border-radius:10px;max-width:500px;}";
            html += "a{color:#4CAF50;text-decoration:none;}a:hover{text-decoration:underline;}</style></head><body>";
            html += "<div class='container'><h1>Settings Reset</h1>";
            html += "<p>All settings have been reset.</p>";
            html += "<p><a href='/restart'>Restart Now</a></p>";
            html += "</div></body></html>";
            request->send(200, "text/html", html);
        });

        // Restart endpoint
        server->on("/restart", HTTP_GET, [](AsyncWebServerRequest* request) {
            request->send(200, "text/html", "<h2>Restarting...</h2>");
            delay(1000);
            ESP.restart();
        });

        // Handle 404
        server->onNotFound([](AsyncWebServerRequest* request) {
            Serial.print("404 - Not found: ");
            Serial.println(request->url());
            request->send(404, "text/plain", "Not found");
        });
        
        routesRegistered = true;
        Serial.println("Web server routes registered");
    }
}

void startWebServer() {
    if (server != nullptr) {
        // Start server in either AP or STA mode
        server->begin();
        Serial.print("Web server started on port ");
        Serial.println(serverPort);
        
        if (apModeActive) {
            Serial.print("Access the portal at: http://");
            Serial.println(WiFi.softAPIP());
        } else {
            Serial.print("Access the portal at: http://");
            Serial.println(WiFi.localIP());
        }
    } else {
        Serial.println("Cannot start web server: server not initialized");
    }
}

void stopWebServer() {
    if (server != nullptr) {
        server->end();
        Serial.println("Web server stopped");
    }
    if (events != nullptr) {
        delete events;
        events = nullptr;
    }
}

// Send Server-Sent Event update with current thermostat status
void sendSSEUpdate() {
    if (events == nullptr) {
        return;
    }
    
    JsonDocument doc;
    doc["temperature"] = currentTemperatureF;
    doc["humidity"] = currentHumidity;
    doc["setpoint"] = getTargetTemperature();
    doc["heat_mode"] = heatMode;
    doc["cold_mode"] = coldMode;
    doc["fan_state"] = fanState;  // Backward-compatible relay state field.
    doc["fan_mode"] = getFanModeString();
    doc["fan_relay"] = fanState;
    doc["heat_relay"] = heatState;
    doc["cold_relay"] = coldState;
    doc["sensor_available"] = sht40Available;
    
    String json;
    serializeJson(doc, json);
    events->send(json.c_str(), "update", millis());
}

const String& getWifiSsid() {
    return sta_ssid;
}

const String& getWifiPassword() {
    return sta_password;
}

const String& getMqttBrokerIp() {
    return mqtt_broker_ip;
}

int getMqttPort() {
    return mqtt_port;
}

const String& getMqttClientId() {
    return mqtt_client_id;
}

const String& getMqttUsername() {
    return mqtt_username;
}

const String& getMqttPassword() {
    return mqtt_password;
}

