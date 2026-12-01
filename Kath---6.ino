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

// ============================================================
// FIREBASE CONFIGURATION
// ============================================================

#define API_KEY "AIzaSyD4fQBHqGxOXbtpXe-BxHpEON9iOalgi3Y"
#define USER_EMAIL "macebulankatherinejoy1@gmail.com"
#define USER_PASSWORD "cge12345678"
#define DATABASE_URL "https://kath-aca01-default-rtdb.firebaseio.com"

// ============================================================
// PIN CONFIGURATION
// ============================================================

#define DHT_PIN 4
#define DHT_TYPE DHT11

#define RELAY1_PIN 26
#define RELAY2_PIN 27

// Active-low relay module: LOW = ON, HIGH = OFF
#define RELAY_ON LOW
#define RELAY_OFF HIGH

const char* AP_SSID = "Katherine_WiFi_";

// ============================================================
// OBJECTS
// ============================================================

DHT dht(DHT_PIN, DHT_TYPE);

WebServer server(80);
Preferences preferences;

// Main Firebase client for sensor and status writes
WiFiClientSecure ssl_client;
using AsyncClient = AsyncClientClass;
AsyncClient aClient(ssl_client);

// Separate SSL clients for independent relay streams
WiFiClientSecure relay1_ssl_client;
WiFiClientSecure relay2_ssl_client;

AsyncClient relay1Client(relay1_ssl_client);
AsyncClient relay2Client(relay2_ssl_client);

UserAuth user_auth(API_KEY, USER_EMAIL, USER_PASSWORD);

FirebaseApp app;
RealtimeDatabase Database;

// ============================================================
// GLOBAL VARIABLES
// ============================================================

String savedSSID = "";
String savedPassword = "";

bool firebaseStarted = false;
bool relayStreamsStarted = false;
bool relayNodesInitialized = false;
bool timeConfigured = false;

bool relay1State = false;
bool relay2State = false;

unsigned long previousSensorMillis = 0;
const unsigned long SENSOR_INTERVAL = 10000;

// ============================================================
// FUNCTION DECLARATIONS
// ============================================================

void setRelay(int relayNumber, bool state);
void uploadRelayStatus(int relayNumber, bool state);
void startRelayStreams();

void relay1StreamCallback(AsyncResult &aResult);
void relay2StreamCallback(AsyncResult &aResult);

// ============================================================
// WIFI MANAGER FALLBACK PAGE
// ============================================================

const char WIFI_SETUP_PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>Katherine WiFi Manager</title>
<style>
*{box-sizing:border-box}
body{margin:0;padding:20px;font-family:Arial,sans-serif;background:linear-gradient(135deg,#f7f0ff,#eee2ff);color:#54208c}
.container{max-width:430px;margin:50px auto;background:white;padding:28px;border-radius:18px;box-shadow:0 10px 25px rgba(112,54,190,.15)}
h1{text-align:center;font-size:24px}
p{text-align:center;color:#8b5cc7}
label{display:block;margin-top:18px;font-weight:bold}
input{width:100%;padding:13px;margin-top:8px;border:2px solid #c4a5ff;border-radius:8px;font-size:15px}
button{width:100%;margin-top:25px;padding:14px;border:0;border-radius:9px;background:linear-gradient(135deg,#7c3aed,#a855f7);color:white;font-weight:bold;font-size:16px}
.note{font-size:13px;margin-top:20px}
</style>
</head>
<body>
<div class="container">
<h1>KATHERINE WIFI MANAGER</h1>
<p>Connect your ESP32 to your home WiFi.</p>
<form action="/save" method="POST">
<label>WiFi Name (SSID)</label>
<input type="text" name="ssid" required>
<label>WiFi Password</label>
<input type="password" name="pass">
<button type="submit">SAVE WIFI SETTINGS</button>
</form>
<p class="note">After saving, the ESP32 will restart and connect to your WiFi.</p>
</div>
</body>
</html>
)rawliteral";

// ============================================================
// MIME TYPE
// ============================================================

String getContentType(const String& filename) {
  if (filename.endsWith(".html")) return "text/html";
  if (filename.endsWith(".css")) return "text/css";
  if (filename.endsWith(".js")) return "application/javascript";
  if (filename.endsWith(".json")) return "application/json";
  if (filename.endsWith(".png")) return "image/png";
  if (filename.endsWith(".jpg") || filename.endsWith(".jpeg")) return "image/jpeg";
  if (filename.endsWith(".ico")) return "image/x-icon";
  return "text/plain";
}

// ============================================================
// SERVE LITTLEFS FILES
// ============================================================

void serveFile(String path) {
  if (path == "/") {
    if (WiFi.status() != WL_CONNECTED) {
      if (LittleFS.exists("/wifi.html")) {
        File file = LittleFS.open("/wifi.html", "r");
        server.streamFile(file, "text/html");
        file.close();
      } else {
        server.send_P(200, "text/html", WIFI_SETUP_PAGE);
      }
      return;
    }
    path = "/index.html";
  }

  if (path == "/wifi.html" && !LittleFS.exists("/wifi.html")) {
    server.send_P(200, "text/html", WIFI_SETUP_PAGE);
    return;
  }

  if (!LittleFS.exists(path)) {
    server.send(404, "text/plain", "File not found: " + path);
    return;
  }

  File file = LittleFS.open(path, "r");
  if (!file) {
    server.send(500, "text/plain", "Unable to open file.");
    return;
  }

  server.streamFile(file, getContentType(path));
  file.close();
}

// ============================================================
// LOAD SAVED WIFI
// ============================================================

void loadWiFiCredentials() {
  preferences.begin("kat-wifi", true);

  savedSSID = preferences.getString("ssid", "");
  savedPassword = preferences.getString("pass", "");

  preferences.end();

  Serial.println();
  Serial.println("[WIFI MANAGER] Reading saved credentials...");

  if (savedSSID.length() > 0) {
    Serial.println("[WIFI] Saved SSID found.");
    Serial.println("[WIFI] SSID: " + savedSSID);
  } else {
    Serial.println("[WIFI] No saved WiFi. Use the setup portal.");
  }
}

// ============================================================
// START WIFI ACCESS POINT
// ============================================================

void startWiFiAccessPoint() {
  WiFi.mode(WIFI_AP_STA);

  bool apStarted = WiFi.softAP(AP_SSID);

  if (apStarted) {
    Serial.println();
    Serial.println("[WIFI MANAGER] Setup Access Point started.");
    Serial.println("[WIFI MANAGER] Name: " + String(AP_SSID));
    Serial.println("[WIFI MANAGER] Password: OPEN");
    Serial.println("[WIFI MANAGER] Open: http://192.168.4.1");
  } else {
    Serial.println("[WIFI ERROR] Failed to start Access Point.");
  }
}

// ============================================================
// CONNECT TO HOME WIFI
// ============================================================

void connectToHomeWiFi() {
  if (savedSSID.length() == 0) return;

  Serial.println();
  Serial.println("[WIFI] Connecting to saved WiFi...");

  WiFi.begin(savedSSID.c_str(), savedPassword.c_str());

  unsigned long startAttempt = millis();

  while (WiFi.status() != WL_CONNECTED &&
         millis() - startAttempt < 20000) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("[WIFI] Connected successfully.");
    Serial.print("[WIFI] Home WiFi IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("[WIFI] Connection failed.");
    Serial.println("[WIFI] Open the setup portal at 192.168.4.1");
  }
}

// ============================================================
// SAVE WIFI SETTINGS
// ============================================================

void handleSaveWiFi() {
  String newSSID = server.arg("ssid");
  String newPassword = server.arg("pass");

  newSSID.trim();

  if (newSSID.length() == 0) {
    server.send(400, "text/plain", "WiFi SSID is required.");
    return;
  }

  preferences.begin("kat-wifi", false);
  preferences.putString("ssid", newSSID);
  preferences.putString("pass", newPassword);
  preferences.end();

  Serial.println();
  Serial.println("[WIFI MANAGER] New WiFi credentials saved.");
  Serial.println("[WIFI MANAGER] Restarting ESP32...");

  server.send(
    200,
    "text/html",
    "<html><body style='font-family:Arial;text-align:center;padding:40px;background:#f7f0ff;color:#54208c;'>"
    "<h2>WiFi Settings Saved!</h2><p>ESP32 is restarting.</p>"
    "<p>Please wait and check the Serial Monitor.</p></body></html>"
  );

  delay(1500);
  ESP.restart();
}

// ============================================================
// SET RELAY OUTPUT
// ============================================================

void setRelay(int relayNumber, bool state) {
  int pin;

  if (relayNumber == 1) {
    pin = RELAY1_PIN;
    relay1State = state;
  } else if (relayNumber == 2) {
    pin = RELAY2_PIN;
    relay2State = state;
  } else {
    return;
  }

  digitalWrite(pin, state ? RELAY_ON : RELAY_OFF);

  Serial.print("[RELAY] Relay ");
  Serial.print(relayNumber);
  Serial.print(" = ");
  Serial.println(state ? "ON" : "OFF");
}

// ============================================================
// WRITE ACTUAL RELAY STATE TO FIREBASE
// ============================================================

void uploadRelayStatus(int relayNumber, bool state) {
  if (!app.ready()) {
    Serial.println("[RELAY STATUS] Firebase is not ready.");
    return;
  }

  String path;

  if (relayNumber == 1) {
    path = "/Relay_Status/LED1";
  } else if (relayNumber == 2) {
    path = "/Relay_Status/LED2";
  } else {
    return;
  }

  Serial.print("[RELAY STATUS] Updating ");
  Serial.print(path);
  Serial.print(" = ");
  Serial.println(state ? "true" : "false");

  Database.set<bool>(aClient, path, state);
}

// ============================================================
// RELAY 1 FIREBASE STREAM CALLBACK
// ============================================================

void relay1StreamCallback(AsyncResult &aResult) {
  if (!aResult.isResult()) return;

  if (aResult.isError()) {
    Serial.print("[RELAY 1 STREAM ERROR] ");
    Serial.println(aResult.error().message());
    return;
  }

  if (!aResult.available()) return;

  RealtimeDatabaseResult &stream =
    aResult.to<RealtimeDatabaseResult>();

  if (!stream.isStream()) return;

  String eventType = stream.event();
  String rawValue = stream.to<String>();
  rawValue.trim();

  Serial.print("[RELAY 1 STREAM] Event: ");
  Serial.print(eventType);
  Serial.print(" | Value: ");
  Serial.println(rawValue);

  if (rawValue == "true") {
    setRelay(1, true);
    uploadRelayStatus(1, true);
  } else if (rawValue == "false") {
    setRelay(1, false);
    uploadRelayStatus(1, false);
  } else {
    Serial.println("[RELAY 1] Ignored non-boolean Firebase value.");
  }
}

// ============================================================
// RELAY 2 FIREBASE STREAM CALLBACK
// ============================================================

void relay2StreamCallback(AsyncResult &aResult) {
  if (!aResult.isResult()) return;

  if (aResult.isError()) {
    Serial.print("[RELAY 2 STREAM ERROR] ");
    Serial.println(aResult.error().message());
    return;
  }

  if (!aResult.available()) return;

  RealtimeDatabaseResult &stream =
    aResult.to<RealtimeDatabaseResult>();

  if (!stream.isStream()) return;

  String eventType = stream.event();
  String rawValue = stream.to<String>();
  rawValue.trim();

  Serial.print("[RELAY 2 STREAM] Event: ");
  Serial.print(eventType);
  Serial.print(" | Value: ");
  Serial.println(rawValue);

  if (rawValue == "true") {
    setRelay(2, true);
    uploadRelayStatus(2, true);
  } else if (rawValue == "false") {
    setRelay(2, false);
    uploadRelayStatus(2, false);
  } else {
    Serial.println("[RELAY 2] Ignored non-boolean Firebase value.");
  }
}

// ============================================================
// START FIREBASE RELAY STREAMS
// ============================================================

void startRelayStreams() {
  if (relayStreamsStarted) return;
  if (!app.ready() || WiFi.status() != WL_CONNECTED) return;

  Serial.println();
  Serial.println("[FIREBASE] Starting relay command streams...");

  // Automatically create the two command nodes as Boolean false values.
  // Note: this initializes both relays to OFF whenever the ESP32 starts.
  if (!relayNodesInitialized) {
    Serial.println("[FIREBASE] Creating/initializing relay command nodes...");

    Database.set<bool>(aClient, "/Relay_Control/LED1", false);
    Database.set<bool>(aClient, "/Relay_Control/LED2", false);

    relayNodesInitialized = true;
    Serial.println("[FIREBASE] Relay_Control/LED1 and LED2 initialized to false.");
  }

  relay1Client.setSSEFilters(
    "get,put,patch,keep-alive,cancel,auth_revoked"
  );

  relay2Client.setSSEFilters(
    "get,put,patch,keep-alive,cancel,auth_revoked"
  );

  Database.get(
    relay1Client,
    "/Relay_Control/LED1",
    relay1StreamCallback,
    true,
    "katherineRelay1Stream"
  );

  Database.get(
    relay2Client,
    "/Relay_Control/LED2",
    relay2StreamCallback,
    true,
    "katherineRelay2Stream"
  );

  relayStreamsStarted = true;

  Serial.println("[FIREBASE] Relay 1 stream requested.");
  Serial.println("[FIREBASE] Relay 2 stream requested.");

  // Publish initial hardware states to the status nodes.
  uploadRelayStatus(1, relay1State);
  uploadRelayStatus(2, relay2State);
}

// ============================================================
// LOCAL RELAY STATUS API (FOR LOCAL TESTING)
// ============================================================

void handleRelayStatus() {
  String json = "{\"LED1\":";
  json += relay1State ? "true" : "false";
  json += ",\"LED2\":";
  json += relay2State ? "true" : "false";
  json += "}";

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

// ============================================================
// LOCAL RELAY CONTROL API (KEPT FOR LOCAL TESTING)
// ============================================================

void handleRelayControl() {
  if (!server.hasArg("relay") || !server.hasArg("state")) {
    server.send(400, "application/json", "{\"success\":false}");
    return;
  }

  int relayNumber = server.arg("relay").toInt();
  String state = server.arg("state");
  state.toLowerCase();

  if ((relayNumber != 1 && relayNumber != 2) ||
      (state != "on" && state != "off")) {
    server.send(400, "application/json", "{\"success\":false}");
    return;
  }

  bool turnOn = (state == "on");
  setRelay(relayNumber, turnOn);
  uploadRelayStatus(relayNumber, turnOn);

  server.send(200, "application/json", "{\"success\":true}");
}

// ============================================================
// WEB SERVER ROUTES
// ============================================================

void setupWebServer() {
  server.on("/", HTTP_GET, []() {
    serveFile("/");
  });

  server.on("/index.html", HTTP_GET, []() {
    serveFile("/index.html");
  });

  server.on("/style.css", HTTP_GET, []() {
    serveFile("/style.css");
  });

  server.on("/script.js", HTTP_GET, []() {
    serveFile("/script.js");
  });

  server.on("/wifi.html", HTTP_GET, []() {
    serveFile("/wifi.html");
  });

  server.on("/save", HTTP_POST, handleSaveWiFi);

  server.on("/relay-status", HTTP_GET, handleRelayStatus);
  server.on("/relay", HTTP_GET, handleRelayControl);

  server.on("/generate_204", HTTP_GET, []() {
    serveFile("/");
  });

  server.on("/hotspot-detect.html", HTTP_GET, []() {
    serveFile("/");
  });

  server.on("/connecttest.txt", HTTP_GET, []() {
    serveFile("/");
  });

  server.onNotFound([]() {
    String path = server.uri();

    if (path.indexOf("..") >= 0) {
      server.send(400, "text/plain", "Invalid path.");
    } else {
      server.send(404, "text/plain", "Page not found.");
    }
  });

  server.begin();
  Serial.println("[WEB SERVER] Started on port 80.");
}

// ============================================================
// TIME CONFIGURATION - PHILIPPINES UTC+8
// ============================================================

void configureTime() {
  if (WiFi.status() != WL_CONNECTED || timeConfigured) return;

  Serial.println("[TIME] Configuring Philippine time...");

  configTime(
    8 * 3600,
    0,
    "pool.ntp.org",
    "time.nist.gov",
    "time.google.com"
  );

  timeConfigured = true;
}

// ============================================================
// GET CURRENT DATE AND TIME
// ============================================================

bool getCurrentDateTime(String &date, String &clock) {
  struct tm timeinfo;

  if (!getLocalTime(&timeinfo, 1000)) return false;

  char dateBuffer[16];
  char timeBuffer[16];

  strftime(dateBuffer, sizeof(dateBuffer), "%Y-%m-%d", &timeinfo);
  strftime(timeBuffer, sizeof(timeBuffer), "%H:%M:%S", &timeinfo);

  date = String(dateBuffer);
  clock = String(timeBuffer);

  return true;
}

// ============================================================
// FIREBASE INITIALIZATION
// ============================================================

void initializeFirebase() {
  if (firebaseStarted || WiFi.status() != WL_CONNECTED) return;

  Serial.println();
  Serial.println("[FIREBASE] Initializing Katherine Firebase...");

  ssl_client.setInsecure();
  relay1_ssl_client.setInsecure();
  relay2_ssl_client.setInsecure();

  initializeApp(
    aClient,
    app,
    getAuth(user_auth)
  );

  app.getApp<RealtimeDatabase>(Database);
  Database.url(DATABASE_URL);

  firebaseStarted = true;

  Serial.println("[FIREBASE] Initialization requested.");
}

// ============================================================
// UPLOAD SENSOR DATA
// ============================================================

void uploadSensorData(float temperature, float humidity) {
  if (WiFi.status() != WL_CONNECTED || !app.ready()) {
    Serial.println("[FIREBASE] Not ready. Sensor upload skipped.");
    return;
  }

  String date;
  String clock;

  if (!getCurrentDateTime(date, clock)) {
    Serial.println("[TIME] Waiting for valid Philippine time...");
    return;
  }

  String path = "/ESP32_Data/" + date + "/" + clock;

  String json = "{\"temperature\":";
  json += String(temperature, 2);
  json += ",\"humidity\":";
  json += String(humidity, 2);
  json += "}";

  Serial.println();
  Serial.println("[FIREBASE] Uploading sensor data...");
  Serial.println("[FIREBASE] Path: " + path);

  Database.set<object_t>(
    aClient,
    path,
    object_t(json)
  );

  Serial.println("[FIREBASE] Sensor upload request submitted.");
}

// ============================================================
// READ DHT11 AND UPLOAD
// ============================================================

void readSensor() {
  if (WiFi.status() != WL_CONNECTED) return;

  float humidity = dht.readHumidity();
  float temperature = dht.readTemperature();

  if (isnan(humidity) || isnan(temperature)) {
    Serial.println("[DHT11 ERROR] Failed to read sensor.");
    return;
  }

  Serial.println();
  Serial.println("================================");

  Serial.print("[DHT11] Temperature: ");
  Serial.print(temperature, 1);
  Serial.println(" °C");

  Serial.print("[DHT11] Humidity: ");
  Serial.print(humidity, 1);
  Serial.println(" %");

  Serial.println("================================");

  uploadSensorData(temperature, humidity);
}

// ============================================================
// SETUP
// ============================================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("======================================");
  Serial.println(" KATHERINE ACTIVITY 6");
  Serial.println(" ESP32 DHT11 FIREBASE MONITOR");
  Serial.println(" FIREBASE REMOTE RELAY CONTROL");
  Serial.println("======================================");

  // Initialize relay outputs to OFF.
  pinMode(RELAY1_PIN, OUTPUT);
  pinMode(RELAY2_PIN, OUTPUT);

  digitalWrite(RELAY1_PIN, RELAY_OFF);
  digitalWrite(RELAY2_PIN, RELAY_OFF);

  relay1State = false;
  relay2State = false;

  Serial.println("[RELAY] Relay 1 and Relay 2 initialized OFF.");

  // Initialize DHT11.
  dht.begin();
  Serial.println("[DHT11] Sensor initialized.");

  // Mount LittleFS.
  if (!LittleFS.begin(true)) {
    Serial.println("[LittleFS ERROR] Mount failed.");
  } else {
    Serial.println("[LittleFS] Mounted successfully.");
    Serial.println("[LittleFS] Expected files: index.html, style.css, script.js, wifi.html");
  }

  // WiFi credentials and AP.
  loadWiFiCredentials();
  startWiFiAccessPoint();
  connectToHomeWiFi();

  // Start web server.
  setupWebServer();

  // Start time and Firebase if WiFi is connected.
  if (WiFi.status() == WL_CONNECTED) {
    configureTime();
    initializeFirebase();
  } else {
    Serial.println("[WIFI] Waiting for WiFi setup.");
    Serial.println("[FIREBASE] Initialization postponed.");
  }

  Serial.println();
  Serial.println("[SYSTEM] Setup complete.");
  Serial.println("[SYSTEM] WiFi setup page: http://192.168.4.1");

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("[SYSTEM] Dashboard IP: http://");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("[SYSTEM] Connect to Katherine_WiFi_ first.");
  }

  Serial.println("======================================");
}

// ============================================================
// MAIN LOOP
// ============================================================

void loop() {
  server.handleClient();

  // Firebase authentication, sensor writes and stream tasks.
  if (firebaseStarted) {
    app.loop();
  }

  if (WiFi.status() == WL_CONNECTED) {
    configureTime();
    initializeFirebase();

    // Start remote relay listeners only after Firebase is ready.
    if (app.ready() && !relayStreamsStarted) {
      startRelayStreams();
    }

    // Read and upload sensor values every 10 seconds.
    if (millis() - previousSensorMillis >= SENSOR_INTERVAL) {
      previousSensorMillis = millis();
      readSensor();
    }
  }

  delay(2);
}
