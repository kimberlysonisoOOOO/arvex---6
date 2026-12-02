
#define ENABLE_USER_AUTH
#define ENABLE_DATABASE

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <FirebaseClient.h>
#include <DHT.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <Preferences.h>
#include <time.h>


#define API_KEY "AIzaSyA2asUvUStpwcfK0Sk710jhHSHvUcS1Cs4"
#define USER_EMAIL "gianarvexcerbas@gmail.com"
#define USER_PASSWORD "Giancerbas123"

#define DATABASE_URL "https://gian-8f559-default-rtdb.europe-west1.firebasedatabase.app"

#define DHT_PIN 4
#define DHT_TYPE DHT11

#define RELAY1_PIN 26
#define RELAY2_PIN 27

// Active LOW relay module
const int RELAY_ON = LOW;
const int RELAY_OFF = HIGH;

// =====================================================
// TIMING
// =====================================================

const unsigned long SAMPLE_INTERVAL = 10000;
const unsigned long WIFI_TIMEOUT = 20000;

const long GMT_OFFSET_SEC = 8L * 60L * 60L;
const int DAYLIGHT_OFFSET_SEC = 0;

// =====================================================
// OBJECTS
// =====================================================

DHT dht(DHT_PIN, DHT_TYPE);

WebServer server(80);
Preferences preferences;

// Separate SSL clients for concurrent Firebase tasks.
WiFiClientSecure sslClient;
WiFiClientSecure relay1SSLClient;
WiFiClientSecure relay2SSLClient;

using AsyncClient = AsyncClientClass;

AsyncClient aClient(sslClient);
AsyncClient relay1Client(relay1SSLClient);
AsyncClient relay2Client(relay2SSLClient);

UserAuth user_auth(API_KEY, USER_EMAIL, USER_PASSWORD);

FirebaseApp app;
RealtimeDatabase Database;

// =====================================================
// GLOBAL STATES
// =====================================================

bool relay1State = false;
bool relay2State = false;

bool firebaseStarted = false;
bool firebaseReadyMessageShown = false;
bool relayControlInitialized = false;
bool relayStreamsStarted = false;

bool wifiConfigured = false;

unsigned long lastSampleTime = 0;
unsigned long wifiConnectStart = 0;

String savedSSID;
String savedPassword;

// =====================================================
// WIFI MANAGER PAGE FALLBACK
// =====================================================

const char WIFI_FALLBACK[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Gian WiFi Manager</title>
<style>
*{box-sizing:border-box;margin:0;padding:0}
body{min-height:100vh;display:flex;align-items:center;justify-content:center;
padding:20px;font-family:Arial;background:#101419;color:white}
.container{width:100%;max-width:450px;background:#171c21;
border:1px solid #2a323a;padding:30px}
.logo{width:60px;height:60px;margin:0 auto 18px;display:flex;
align-items:center;justify-content:center;background:#4c9fff;
color:#101419;font-size:28px;font-weight:bold}
h1{text-align:center;font-size:25px;margin-bottom:8px}
.subtitle{text-align:center;color:#8995a1;font-size:14px;margin-bottom:28px}
label{display:block;margin-bottom:8px;color:#b7c1c9;font-size:14px}
input{width:100%;padding:13px;margin-bottom:18px;
border:1px solid #343e47;background:#0e1216;color:white}
button{width:100%;padding:14px;border:0;background:#4c9fff;
color:#07111c;font-weight:bold;font-size:15px;cursor:pointer}
.note{margin-top:20px;padding:13px;background:#1d252c;
color:#94a3b8;font-size:12px;line-height:1.6;text-align:center}
</style>
</head>
<body>
<div class="container">
<div class="logo">G</div>
<h1>Gian WiFi Manager</h1>
<p class="subtitle">Connect your ESP32 to your WiFi network</p>
<form method="POST" action="/save">
<label for="ssid">WiFi Name (SSID)</label>
<input id="ssid" name="ssid" type="text" placeholder="Enter WiFi name" required>
<label for="pass">WiFi Password</label>
<input id="pass" name="pass" type="password" placeholder="Enter WiFi password">
<button type="submit">SAVE WIFI SETTINGS</button>
</form>
<div class="note">
After saving, the ESP32 will restart and connect to your WiFi.
Open the IP address shown in Serial Monitor to access the dashboard.
</div>
</div>
</body>
</html>
)rawliteral";

// =====================================================
// RELAY HARDWARE FUNCTIONS
// =====================================================

void setRelay(int relay, bool turnOn) {
  if (relay == 1) {
    relay1State = turnOn;
    digitalWrite(RELAY1_PIN, turnOn ? RELAY_ON : RELAY_OFF);

    Serial.printf("[RELAY 1] %s\n", turnOn ? "ON" : "OFF");
  }
  else if (relay == 2) {
    relay2State = turnOn;
    digitalWrite(RELAY2_PIN, turnOn ? RELAY_ON : RELAY_OFF);

    Serial.printf("[RELAY 2] %s\n", turnOn ? "ON" : "OFF");
  }
}

// =====================================================
// FIREBASE RELAY STREAM CALLBACK - RELAY 1
// =====================================================

void processRelay1Stream(AsyncResult &aResult) {
  if (aResult.isError()) {
    Serial.println("[RELAY 1 STREAM] Firebase stream error.");
    return;
  }

  if (!aResult.available()) {
    return;
  }

  RealtimeDatabaseResult &stream =
    aResult.to<RealtimeDatabaseResult>();

  if (!stream.isStream()) {
    return;
  }

  String event = stream.event();
  String value = stream.to<String>();

  value.trim();

  Serial.printf(
    "[RELAY 1 STREAM] Event: %s | Value: %s\n",
    event.c_str(),
    value.c_str()
  );

  if (value == "true") {
    setRelay(1, true);
  }
  else if (value == "false") {
    setRelay(1, false);
  }
  else {
    Serial.println("[RELAY 1 STREAM] Ignored non-boolean value.");
  }
}

// =====================================================
// FIREBASE RELAY STREAM CALLBACK - RELAY 2
// =====================================================

void processRelay2Stream(AsyncResult &aResult) {
  if (aResult.isError()) {
    Serial.println("[RELAY 2 STREAM] Firebase stream error.");
    return;
  }

  if (!aResult.available()) {
    return;
  }

  RealtimeDatabaseResult &stream =
    aResult.to<RealtimeDatabaseResult>();

  if (!stream.isStream()) {
    return;
  }

  String event = stream.event();
  String value = stream.to<String>();

  value.trim();

  Serial.printf(
    "[RELAY 2 STREAM] Event: %s | Value: %s\n",
    event.c_str(),
    value.c_str()
  );

  if (value == "true") {
    setRelay(2, true);
  }
  else if (value == "false") {
    setRelay(2, false);
  }
  else {
    Serial.println("[RELAY 2 STREAM] Ignored non-boolean value.");
  }
}

// =====================================================
// AUTOMATIC FIREBASE RELAY NODE CREATION
// =====================================================

void initializeRelayNodes() {
  if (!app.ready()) {
    return;
  }

  Serial.println();
  Serial.println("[FIREBASE RELAY] Checking relay nodes...");

  // Create LED1 only if it does not exist.
  if (!Database.exists(aClient, "/Relay_Control/LED1")) {
    Serial.println("[FIREBASE RELAY] LED1 does not exist. Creating OFF node...");

    if (Database.set<bool>(aClient, "/Relay_Control/LED1", false)) {
      Serial.println("[FIREBASE RELAY] LED1 created successfully.");
    } else {
      Serial.println("[FIREBASE RELAY] Failed to create LED1.");
      return;
    }
  } else {
    Serial.println("[FIREBASE RELAY] LED1 already exists. Keeping its value.");
  }

  // Create LED2 only if it does not exist.
  if (!Database.exists(aClient, "/Relay_Control/LED2")) {
    Serial.println("[FIREBASE RELAY] LED2 does not exist. Creating OFF node...");

    if (Database.set<bool>(aClient, "/Relay_Control/LED2", false)) {
      Serial.println("[FIREBASE RELAY] LED2 created successfully.");
    } else {
      Serial.println("[FIREBASE RELAY] Failed to create LED2.");
      return;
    }
  } else {
    Serial.println("[FIREBASE RELAY] LED2 already exists. Keeping its value.");
  }

  relayControlInitialized = true;

  Serial.println("[FIREBASE RELAY] Relay nodes are ready.");
}

// =====================================================
// START FIREBASE RELAY STREAMS
// =====================================================

void startRelayStreams() {
  if (!app.ready() || !relayControlInitialized || relayStreamsStarted) {
    return;
  }

  Serial.println("[FIREBASE RELAY] Starting relay streams...");

  relay1SSLClient.setInsecure();
  relay2SSLClient.setInsecure();

  relay1Client.setSSEFilters(
    "get,put,patch,keep-alive,cancel,auth_revoked"
  );

  relay2Client.setSSEFilters(
    "get,put,patch,keep-alive,cancel,auth_revoked"
  );

  Database.get(
    relay1Client,
    "/Relay_Control/LED1",
    processRelay1Stream,
    true,
    "relay1Stream"
  );

  Database.get(
    relay2Client,
    "/Relay_Control/LED2",
    processRelay2Stream,
    true,
    "relay2Stream"
  );

  relayStreamsStarted = true;

  Serial.println("[FIREBASE RELAY] Relay 1 stream started.");
  Serial.println("[FIREBASE RELAY] Relay 2 stream started.");
}

// =====================================================
// LOCAL RELAY STATUS ENDPOINT
// =====================================================

void handleRelayStatus() {
  String json = "{\"LED1\":";
  json += relay1State ? "true" : "false";
  json += ",\"LED2\":";
  json += relay2State ? "true" : "false";
  json += "}";

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

// =====================================================
// LOCAL RELAY CONTROL ENDPOINT
// Also updates Firebase when available.
// =====================================================

void handleRelay() {
  if (!server.hasArg("relay") || !server.hasArg("state")) {
    server.send(
      400,
      "application/json",
      "{\"success\":false,\"message\":\"Missing relay or state\"}"
    );
    return;
  }

  int relay = server.arg("relay").toInt();

  String state = server.arg("state");
  state.toLowerCase();

  if ((relay != 1 && relay != 2) ||
      (state != "on" && state != "off")) {
    server.send(
      400,
      "application/json",
      "{\"success\":false,\"message\":\"Invalid relay or state\"}"
    );
    return;
  }

  bool turnOn = (state == "on");

  if (app.ready() && relayControlInitialized) {
    String path = relay == 1
      ? "/Relay_Control/LED1"
      : "/Relay_Control/LED2";

    if (!Database.set<bool>(aClient, path, turnOn)) {
      server.send(
        500,
        "application/json",
        "{\"success\":false,\"message\":\"Firebase update failed\"}"
      );
      return;
    }
  } else {
    // Local control fallback if Firebase is not ready.
    setRelay(relay, turnOn);
  }

  server.send(200, "application/json", "{\"success\":true}");

  Serial.printf(
    "[LOCAL RELAY] Relay %d command: %s\n",
    relay,
    turnOn ? "ON" : "OFF"
  );
}

// =====================================================
// FILE SERVER
// =====================================================

String contentType(String filename) {
  if (filename.endsWith(".html")) return "text/html";
  if (filename.endsWith(".css")) return "text/css";
  if (filename.endsWith(".js")) return "application/javascript";
  if (filename.endsWith(".json")) return "application/json";
  if (filename.endsWith(".png")) return "image/png";
  if (filename.endsWith(".jpg")) return "image/jpeg";
  if (filename.endsWith(".ico")) return "image/x-icon";

  return "text/plain";
}

void serveFile(String path) {
  if (!wifiConfigured || WiFi.status() != WL_CONNECTED) {
    if (LittleFS.exists("/wifi.html")) {
      File file = LittleFS.open("/wifi.html", "r");
      server.streamFile(file, "text/html");
      file.close();
    } else {
      server.send(200, "text/html", WIFI_FALLBACK);
    }

    return;
  }

  if (path == "/") {
    path = "/index.html";
  }

  if (!LittleFS.exists(path)) {
    server.send(404, "text/plain", "File not found: " + path);
    return;
  }

  File file = LittleFS.open(path, "r");
  server.streamFile(file, contentType(path));
  file.close();
}

void handleRoot() {
  serveFile("/");
}

void handleStaticFile() {
  serveFile(server.uri());
}

// =====================================================
// WIFI SAVE
// =====================================================

void handleSaveWiFi() {
  if (!server.hasArg("ssid")) {
    server.send(400, "text/plain", "WiFi SSID is required.");
    return;
  }

  String newSSID = server.arg("ssid");
  String newPassword = server.arg("pass");

  newSSID.trim();

  if (newSSID.length() == 0) {
    server.send(400, "text/plain", "WiFi SSID cannot be empty.");
    return;
  }

  preferences.begin("gian-wifi", false);
  preferences.putString("ssid", newSSID);
  preferences.putString("pass", newPassword);
  preferences.end();

  server.send(
    200,
    "text/html",
    "<!DOCTYPE html><html><head>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<style>body{font-family:Arial;background:#101419;color:white;"
    "text-align:center;padding:50px}h2{color:#4c9fff}</style>"
    "</head><body><h2>WiFi Settings Saved!</h2>"
    "<p>ESP32 is restarting. Connect your device to the same WiFi network.</p>"
    "</body></html>"
  );

  Serial.println("[WIFI MANAGER] New WiFi credentials saved.");

  delay(1500);
  ESP.restart();
}

// =====================================================
// LOAD WIFI CREDENTIALS
// =====================================================

void loadWiFiCredentials() {
  preferences.begin("gian-wifi", true);

  savedSSID = preferences.getString("ssid", "");
  savedPassword = preferences.getString("pass", "");

  preferences.end();

  wifiConfigured = savedSSID.length() > 0;
}

// =====================================================
// START WIFI
// =====================================================

void startWiFi() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.setAutoReconnect(true);

  WiFi.softAP("Gian esp");

  Serial.println("[WIFI MANAGER] Access Point started.");
  Serial.print("[WIFI MANAGER] Portal: http://");
  Serial.println(WiFi.softAPIP());

  loadWiFiCredentials();

  if (wifiConfigured) {
    Serial.print("[WIFI] Connecting to: ");
    Serial.println(savedSSID);

    WiFi.begin(
      savedSSID.c_str(),
      savedPassword.c_str()
    );

    wifiConnectStart = millis();
  } else {
    Serial.println("[WIFI] No saved WiFi.");
    Serial.println("[WIFI] Open http://192.168.4.1");
  }
}

// =====================================================
// CHECK WIFI AND INITIALIZE FIREBASE
// =====================================================

void checkWiFiConnection() {
  if (!wifiConfigured) {
    return;
  }

  if (WiFi.status() == WL_CONNECTED) {
    if (!firebaseStarted) {
      Serial.println("[WIFI] Connected successfully!");

      Serial.print("[WIFI] Dashboard IP: http://");
      Serial.println(WiFi.localIP());

      configTime(
        GMT_OFFSET_SEC,
        DAYLIGHT_OFFSET_SEC,
        "pool.ntp.org",
        "time.google.com",
        "time.nist.gov"
      );

      sslClient.setInsecure();
      relay1SSLClient.setInsecure();
      relay2SSLClient.setInsecure();

      Serial.println("[FIREBASE] Initializing...");

      initializeApp(
        aClient,
        app,
        getAuth(user_auth)
      );

      app.getApp<RealtimeDatabase>(Database);
      Database.url(DATABASE_URL);

      firebaseStarted = true;
    }

    return;
  }

  if (millis() - wifiConnectStart >= WIFI_TIMEOUT) {
    Serial.println("[WIFI] Could not connect.");
    Serial.println("[WIFI] WiFi Manager remains available.");

    wifiConfigured = false;
    WiFi.disconnect();
  }
}

// =====================================================
// GET CURRENT DATE AND TIME
// =====================================================

bool getCurrentDateTime(String &date, String &clock) {
  struct tm timeinfo;

  if (!getLocalTime(&timeinfo, 1000)) {
    return false;
  }

  char dateBuffer[16];
  char timeBuffer[16];

  strftime(
    dateBuffer,
    sizeof(dateBuffer),
    "%Y-%m-%d",
    &timeinfo
  );

  strftime(
    timeBuffer,
    sizeof(timeBuffer),
    "%H:%M:%S",
    &timeinfo
  );

  date = String(dateBuffer);
  clock = String(timeBuffer);

  return true;
}

// =====================================================
// FIREBASE SENSOR UPLOAD
// =====================================================

void uploadSensorReading() {
  if (!firebaseStarted || !app.ready() ||
      WiFi.status() != WL_CONNECTED) {
    return;
  }

  float temperature = dht.readTemperature();
  float humidity = dht.readHumidity();

  if (isnan(temperature) || isnan(humidity)) {
    Serial.println("[DHT11 ERROR] Failed to read sensor.");
    return;
  }

  String date;
  String clock;

  if (!getCurrentDateTime(date, clock)) {
    Serial.println("[TIME ERROR] No valid time. Reading not uploaded.");
    return;
  }

  String path = "/ESP32_Data/" + date + "/" + clock;

  String json =
    "{\"temperature\":" + String(temperature, 1) +
    ",\"humidity\":" + String(humidity, 1) + "}";

  Database.set<object_t>(
    aClient,
    path,
    object_t(json)
  );

  Serial.printf(
    "[%s %s] Temperature: %.1f C | Humidity: %.1f %%\n",
    date.c_str(),
    clock.c_str(),
    temperature,
    humidity
  );
}

// =====================================================
// WEB SERVER ROUTES
// =====================================================

void startWebServer() {
  server.on("/", HTTP_GET, handleRoot);

  server.on("/save", HTTP_POST, handleSaveWiFi);

  server.on("/relay-status", HTTP_GET, handleRelayStatus);
  server.on("/relay", HTTP_GET, handleRelay);

  server.on(
    "/index.html",
    HTTP_GET,
    []() {
      serveFile("/index.html");
    }
  );

  server.on(
    "/wifi.html",
    HTTP_GET,
    []() {
      serveFile("/wifi.html");
    }
  );

  server.on(
    "/style.css",
    HTTP_GET,
    []() {
      serveFile("/style.css");
    }
  );

  server.on(
    "/script.js",
    HTTP_GET,
    []() {
      serveFile("/script.js");
    }
  );

  server.onNotFound(handleStaticFile);

  server.begin();

  Serial.println("[WEB SERVER] Started on port 80.");
}

// =====================================================
// SETUP
// =====================================================

void setup() {
  Serial.begin(115200);
  delay(500);

  Serial.println();
  Serial.println("======================================");
  Serial.println(" GIAN ACTIVITY 6");
  Serial.println(" ESP32 DHT11 FIREBASE MONITOR");
  Serial.println(" FIREBASE RELAY CONTROL");
  Serial.println("======================================");

  // Initialize relay pins.
  pinMode(RELAY1_PIN, OUTPUT);
  pinMode(RELAY2_PIN, OUTPUT);

  setRelay(1, false);
  setRelay(2, false);

  Serial.println("[RELAY] Relay 1 and Relay 2 initialized OFF.");

  // Initialize DHT11.
  dht.begin();

  Serial.println("[DHT11] Sensor initialized.");

  // Initialize LittleFS.
  if (!LittleFS.begin(true)) {
    Serial.println("[LittleFS ERROR] Mount failed.");
  } else {
    Serial.println("[LittleFS] Mounted successfully.");
  }

  // Start WiFi and web server.
  startWiFi();
  startWebServer();

  Serial.println("[SYSTEM] Setup complete.");
}

// =====================================================
// MAIN LOOP
// =====================================================

void loop() {
  server.handleClient();

  checkWiFiConnection();

  if (firebaseStarted) {
    app.loop();

    if (app.ready()) {
      if (!firebaseReadyMessageShown) {
        Serial.println("[FIREBASE] Connected and ready.");
        firebaseReadyMessageShown = true;
      }

      // Automatically create relay nodes if missing.
      if (!relayControlInitialized) {
        initializeRelayNodes();
      }

      // Start the two Firebase relay streams once.
      if (relayControlInitialized && !relayStreamsStarted) {
        startRelayStreams();
      }

    } else {
      firebaseReadyMessageShown = false;
    }
  }

  // Upload sensor readings every 10 seconds.
  if (firebaseStarted &&
      app.ready() &&
      millis() - lastSampleTime >= SAMPLE_INTERVAL) {

    lastSampleTime = millis();

    uploadSensorReading();
  }

  delay(2);
}
