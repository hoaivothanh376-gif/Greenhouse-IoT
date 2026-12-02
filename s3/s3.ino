/*
  ESP32-S3
  DHT11 + TH078 + TH118 + OLED 0.96" + 4 Relay + MQTT

  DHT11 DATA       -> GPIO 6
  TH078 DO         -> GPIO 3
  TH118 AO         -> GPIO 17
  OLED SDA         -> GPIO 20
  OLED SCL         -> GPIO 21
  Relay phun suong -> GPIO 40
  Relay quat       -> GPIO 39
  Relay den        -> GPIO 38
  Relay may bom    -> GPIO 37

  MQTT:
  Server           -> 10.49.151.33
  Port             -> 1883
  Username         -> user1
  Password         -> 123456
  Topic            -> lab/sensor
*/
#include <esp_wifi.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>

// ============================================================
// WIFI
// ============================================================

const char* DEFAULT_WIFI_SSID = "....";
const char* DEFAULT_WIFI_PASSWORD = "....";

String wifiSSID;
String wifiPassword;

String mqttServer = "10.49.151.33";
uint16_t mqttPort = 1883;
String mqttUsername = "....";
String mqttPassword = "....";
String deviceId = "greenhouse-esp32s3";

bool configAPMode = false;
WebServer configServer(80);

// ============================================================
// MQTT
// ============================================================

const char* MQTT_TOPIC = "lab/sensor";
const char* MQTT_CONTROL_TOPIC = "lab/control";
const char* MQTT_ACK_TOPIC = "lab/control/ack";
const char* MQTT_STATE_TOPIC = "lab/control/state";
const char* MQTT_GET_CONFIG_TOPIC = "lab/control/get";

// ============================================================
// KHAI BAO CHAN
// ============================================================

#define DHT_PIN 6
#define DHT_TYPE DHT11

#define LIGHT_SENSOR_PIN 3
#define SOIL_SENSOR_PIN 17

#define I2C_SDA 20
#define I2C_SCL 21
#define OLED_ADDR 0x3C

#define MIST_RELAY_PIN 40
#define FAN_RELAY_PIN 39
#define LIGHT_RELAY_PIN 38
#define PUMP_RELAY_PIN 37

#define RELAY_ON HIGH
#define RELAY_OFF LOW

#define SOIL_DRY_VALUE 4095
#define SOIL_WET_VALUE 1500

#define DHT_INTERVAL 2000UL
#define MQTT_INTERVAL 2000UL

// ============================================================
// KHOI TAO
// ============================================================

Adafruit_SSD1306 display(128, 64, &Wire, -1);
DHT dht(DHT_PIN, DHT_TYPE);

WiFiClient espClient;
PubSubClient mqttClient(espClient);
Preferences preferences;

struct ThresholdConfig {
  float humidityTarget = 65.0f;
  float humidityDeadband = 5.0f;
  float temperatureTarget = 30.0f;
  float temperatureDeadband = 5.0f;
  float soilTarget = 30.0f;
  float soilDeadband = 5.0f;
};

ThresholdConfig config;

bool mistIsOn = false;
bool fanIsOn = false;
bool pumpIsOn = false;

// Chế độ tự động/thủ công cho từng thiết bị
String mistMode = "auto";
String fanMode = "auto";
String pumpMode = "auto";
String lightMode = "auto";

bool manualMistState = false;
bool manualFanState = false;
bool manualPumpState = false;
bool manualLampState = false;

String lastAppliedConfigId = "";

float temperature = NAN;
float humidity = NAN;
int soilRaw = 0;
float soilHumidity = 0;
bool isDark = false;

unsigned long lastDHTRead = 0;
unsigned long lastMQTTPublish = 0;

// ============================================================
// DOC CAU HINH MANG TỪ BỘ NHỚ NVS
// ============================================================

void loadNetworkConfig() {
  preferences.begin("netcfg", true); // Mở với quyền đọc (readonly = true)

  wifiSSID = preferences.getString("ssid", DEFAULT_WIFI_SSID);
  wifiPassword = preferences.getString(
    "wifiPass",
    DEFAULT_WIFI_PASSWORD
  );

  mqttServer = preferences.getString(
    "mqttHost",
    "10.49.151.33"
  );

  mqttPort = preferences.getUShort("mqttPort", 1883);
  mqttUsername = preferences.getString("mqttUser", "user1");
  mqttPassword = preferences.getString("mqttPass", "123456");
  deviceId = preferences.getString(
    "deviceId",
    "greenhouse-esp32s3"
  );

  preferences.end();

  if (wifiSSID.isEmpty()) {
    wifiSSID = DEFAULT_WIFI_SSID;
  }

  if (mqttServer.isEmpty()) {
    mqttServer = "10.49.151.33";
  }

  if (mqttPort == 0) {
    mqttPort = 1883;
  }

  if (deviceId.isEmpty()) {
    deviceId = "greenhouse-esp32s3";
  }

  Serial.println();
  Serial.println("===== CAU HINH MANG THUC TE =====");

  Serial.print("Wi-Fi SSID: ");
  Serial.println(wifiSSID);

  Serial.print("MQTT Server: ");
  Serial.println(mqttServer);

  Serial.print("MQTT Port: ");
  Serial.println(mqttPort);

  Serial.print("MQTT Username: ");
  Serial.println(mqttUsername);
}

// ============================================================
// TRANG CAU HINH WEB
// ============================================================

String configPage() {
  String html = R"HTML(<!doctype html>
<html lang="vi">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Cấu hình ESP32-S3</title>
<style>
body {
  font:16px Arial;
  max-width:620px;
  margin:25px auto;
  padding:0 16px;
  background:#f1f5f9;
  color:#172033
}
form {
  background:white;
  padding:22px;
  border-radius:14px;
  box-shadow:0 4px 20px #0001
}
label {
  display:block;
  font-weight:bold;
  margin-top:14px
}
input {
  box-sizing:border-box;
  width:100%;
  padding:11px;
  margin-top:6px;
  border:1px solid #cbd5e1;
  border-radius:8px
}
button {
  margin-top:20px;
  padding:12px 18px;
  background:#155e75;
  color:white;
  border:0;
  border-radius:8px;
  font-weight:bold
}
small {
  color:#64748b
}
</style>
<h2>Thiết lập nhà kính IoT</h2>
<p>Nhập Wi-Fi và MQTT Broker. Để trống mật khẩu nếu muốn giữ mật khẩu đã lưu.</p>
<form method="POST" action="/save">
<label>Tên Wi-Fi (SSID)</label>
<input name="ssid" required value=")HTML";

  html += wifiSSID;

  html += R"HTML(">
<label>Mật khẩu Wi-Fi</label>
<input name="wifiPass" type="password"
placeholder="Để trống để giữ mật khẩu hiện tại">

<label>Địa chỉ MQTT Broker</label>
<input name="mqttHost" required value=")HTML";

  html += mqttServer;

  html += R"HTML(">
<label>Cổng MQTT TCP</label>
<input name="mqttPort" type="number" min="1" max="65535"
required value=")HTML";

  html += String(mqttPort);

  html += R"HTML(">
<label>MQTT username</label>
<input name="mqttUser" value=")HTML";

  html += mqttUsername;

  html += R"HTML(">
<label>Mật khẩu MQTT</label>
<input name="mqttPass" type="password"
placeholder="Để trống để giữ mật khẩu hiện tại">

<label>Device ID</label>
<input name="deviceId" required value=")HTML";

  html += deviceId;

  html += R"HTML(">
<button type="submit">Lưu cấu hình và khởi động lại</button>
</form>
<p>
<small>
Mạng hiện tại đang kết nối hoặc cố kết nối: <b>)HTML";
  html += wifiSSID;
  html += R"HTML(</b>.<br>
Khi cần đổi Wi-Fi, mở lại trang cấu hình này.
</small>
</p>
</html>)HTML";

  return html;
}

// ============================================================
// SERVER CAU HINH
// ============================================================

void startConfigServer() {
  configServer.on("/", HTTP_GET, []() {
    configServer.send(
      200,
      "text/html; charset=utf-8",
      configPage()
    );
  });

  configServer.on("/config", HTTP_GET, []() {
    configServer.send(
      200,
      "text/html; charset=utf-8",
      configPage()
    );
  });

  configServer.on("/save", HTTP_POST, []() {
    String newSSID = configServer.arg("ssid");
    String newWifiPass = configServer.arg("wifiPass");
    String newHost = configServer.arg("mqttHost");
    long newPort = configServer.arg("mqttPort").toInt();
    String newUser = configServer.arg("mqttUser");
    String newMqttPass = configServer.arg("mqttPass");
    String newDevice = configServer.arg("deviceId");

    if (
      newSSID.isEmpty() ||
      newHost.isEmpty() ||
      newPort < 1 ||
      newPort > 65535 ||
      newDevice.isEmpty()
    ) {
      configServer.send(
        400,
        "text/plain; charset=utf-8",
        "Cấu hình không hợp lệ. Hãy kiểm tra SSID, MQTT host, port và Device ID."
      );
      return;
    }

    // Mở bộ nhớ NVS với quyền ghi (readonly = false)
    preferences.begin("netcfg", false); 

    preferences.putString("ssid", newSSID);

    if (!newWifiPass.isEmpty()) {
      preferences.putString("wifiPass", newWifiPass);
    }

    preferences.putString("mqttHost", newHost);
    preferences.putUShort("mqttPort", (uint16_t)newPort);
    preferences.putString("mqttUser", newUser);

    if (!newMqttPass.isEmpty()) {
      preferences.putString("mqttPass", newMqttPass);
    }

    preferences.putString("deviceId", newDevice);

    preferences.end();

    configServer.send(
      200,
      "text/html; charset=utf-8",
      "<!doctype html><meta charset='utf-8'><h2>Đã lưu cấu hình</h2><p>ESP32-S3 sẽ khởi động lại và kết nối theo cấu hình mới.</p>"
    );

    delay(1200);
    ESP.restart();
  });

  configServer.onNotFound([]() {
    configServer.send(
      404,
      "text/plain; charset=utf-8",
      "Không tìm thấy trang. Mở /config"
    );
  });

  configServer.begin();
}

// ============================================================
// DOC WIFI CHANNEL
// ============================================================

uint8_t wifiChannel = 0;

void readWiFiChannel() {
  wifi_second_chan_t secondChannel;

  esp_err_t result = esp_wifi_get_channel(
    &wifiChannel,
    &secondChannel
  );

  if (result == ESP_OK) {
    Serial.println();
    Serial.println("===== WIFI CHANNEL =====");

    Serial.print("Wi-Fi SSID: ");
    Serial.println(WiFi.SSID());

    Serial.print("Wi-Fi Channel: ");
    Serial.println(wifiChannel);

    Serial.println("========================");
  } else {
    Serial.println("Khong doc duoc Wi-Fi Channel!");
  }
}

// ============================================================
// KET NOI WIFI
// ============================================================

void connectWiFi() {
  Serial.println();
  Serial.println("=================================");
  Serial.println("       KET NOI WIFI");
  Serial.println("=================================");

  Serial.print("Dang ket noi WiFi: ");
  Serial.println(wifiSSID);

  WiFi.mode(WIFI_STA);
  WiFi.begin(wifiSSID.c_str(), wifiPassword.c_str());

  unsigned long started = millis();
  Serial.print("ESP32-S3 MAC: ");
  Serial.println(WiFi.macAddress());
  while (
    WiFi.status() != WL_CONNECTED &&
    millis() - started < 20000UL
  ) {
    delay(500);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    configAPMode = false;

    Serial.println();
    Serial.println("WiFi da ket noi!");

    Serial.print("ESP32 IP: ");
    Serial.println(WiFi.localIP());

    readWiFiChannel();

    Serial.print("Trang cau hinh: http://");
    Serial.print(WiFi.localIP());
    Serial.println("/config");

    startConfigServer();
  } else {
    Serial.println();
    Serial.println("Khong ket noi duoc Wi-Fi. Bat Config Mode.");

    WiFi.disconnect(true);
    WiFi.mode(WIFI_AP);
    WiFi.softAP("Greenhouse-Setup", "iotsetup123");

    configAPMode = true;

    Serial.print("Ket noi Wi-Fi Greenhouse-Setup, mat khau iotsetup123; mo http://");
    Serial.println(WiFi.softAPIP());

    // Cập nhật hiển thị OLED thông báo Config Mode
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    
    // Dòng 1: Chế độ cấu hình
    display.setCursor(0, 0);
    display.print("Che do Cau hinh:");
    
    // Dòng 2: Tên WiFi phát ra
    display.setCursor(0, 15);
    display.print("WiFi: Greenhouse-Setup");
    
    // Dòng 3: Mật khẩu
    display.setCursor(0, 30);
    display.print("Pass: iotsetup123");
    
    // Dòng 4: Địa chỉ IP trang Web cấu hình
    display.setCursor(0, 45);
    display.print("Web: ");
    display.print(WiFi.softAPIP());
    
    display.display();

    startConfigServer();
  }
}

// ============================================================
// MQTT
// ============================================================

void publishConfigState(const String& status = "ok");

void handleMqttMessage(
  char* topicName,
  byte* payload,
  unsigned int length
);

void testMQTTConnection() {
  WiFiClient testClient;

  Serial.println();
  Serial.println("===== KIEM TRA TCP MQTT =====");

  Serial.print("Server: ");
  Serial.print(mqttServer);
  Serial.print(":");
  Serial.println(mqttPort);

  if (testClient.connect(mqttServer.c_str(), mqttPort)) {
    Serial.println("TCP OK - Ket noi duoc Broker");
    testClient.stop();
  } else {
    Serial.println("TCP FAIL - Khong ket noi duoc Broker");
  }
}

void connectMQTT() {
  while (
    !mqttClient.connected() &&
    !configAPMode &&
    WiFi.status() == WL_CONNECTED
  ) {
    configServer.handleClient();

    Serial.println();
    Serial.println("Dang ket noi MQTT...");

    String clientId = deviceId + "-";
    clientId += String((uint32_t)ESP.getEfuseMac(), HEX);

    Serial.print("Client ID: ");
    Serial.println(clientId);

    if (
      mqttClient.connect(
        clientId.c_str(),
        mqttUsername.c_str(),
        mqttPassword.c_str()
      )
    ) {
      Serial.println("MQTT da ket noi!");

      Serial.print("MQTT Server: ");
      Serial.println(mqttServer);

      Serial.print("MQTT Topic: ");
      Serial.println(MQTT_TOPIC);

      mqttClient.subscribe(MQTT_CONTROL_TOPIC, 1);
      mqttClient.subscribe(MQTT_GET_CONFIG_TOPIC, 1);

      publishConfigState();
    } else {
      Serial.print("MQTT loi, state = ");
      Serial.println(mqttClient.state());

      Serial.println("Thu lai sau 3 giay...");
      delay(3000);
    }
  }
}

// ============================================================
// GUI DU LIEU MQTT
// ============================================================

void publishSensorData() {
  if (isnan(temperature) || isnan(humidity)) {
    Serial.println("Khong gui MQTT: DHT11 dang loi");
    return;
  }

  String payload = "{";

  payload += "\"device\":\"" + deviceId + "\",";

  payload += "\"temp\":";
  payload += String(temperature, 1);

  payload += ",";
  payload += "\"hum\":";
  payload += String(humidity, 1);

  payload += ",";
  payload += "\"soil\":";
  payload += String(soilHumidity, 1);

  payload += ",";
  payload += "\"light\":";

  if (isDark) {
    payload += "0";
  } else {
    payload += "1";
  }

  payload += ",";
  payload += "\"mist\":";

  if (digitalRead(MIST_RELAY_PIN) == RELAY_ON) {
    payload += "1";
  } else {
    payload += "0";
  }

  payload += ",";
  payload += "\"fan\":";

  if (digitalRead(FAN_RELAY_PIN) == RELAY_ON) {
    payload += "1";
  } else {
    payload += "0";
  }

  payload += ",";
  payload += "\"lamp\":";

  if (digitalRead(LIGHT_RELAY_PIN) == RELAY_ON) {
    payload += "1";
  } else {
    payload += "0";
  }

  payload += ",";
  payload += "\"pump\":";

  if (digitalRead(PUMP_RELAY_PIN) == RELAY_ON) {
    payload += "1";
  } else {
    payload += "0";
  }

  payload += "}";

  Serial.println();
  Serial.println("===== MQTT PUBLISH =====");

  Serial.print("Topic: ");
  Serial.println(MQTT_TOPIC);

  Serial.print("Payload: ");
  Serial.println(payload);

  if (mqttClient.publish(MQTT_TOPIC, payload.c_str())) {
    Serial.println("Gui MQTT thanh cong!");
  } else {
    Serial.println("Gui MQTT that bai!");
  }
}

// ============================================================
// DOC TH118
// ============================================================

float readSoilSensor() {
  soilRaw = analogRead(SOIL_SENSOR_PIN);
  soilRaw = constrain(soilRaw, 0, 4095);

  float percent = map(
    soilRaw,
    SOIL_DRY_VALUE,
    SOIL_WET_VALUE,
    0,
    100
  );

  percent = constrain(percent, 0, 100);

  return percent;
}

// ============================================================
// DOC TH078
// ============================================================

void readLightSensor() {
  isDark = digitalRead(LIGHT_SENSOR_PIN);
}

// ============================================================
// DOC DHT11
// ============================================================

void readDHT() {
  float newHumidity = dht.readHumidity();
  float newTemperature = dht.readTemperature();

  if (isnan(newHumidity) || isnan(newTemperature)) {
    Serial.println("Loi doc DHT11");
    temperature = NAN;
    humidity = NAN;
  } else {
    temperature = newTemperature;
    humidity = newHumidity;
  }
}

// ============================================================
// KIEM TRA VA LUU CAU HINH
// ============================================================

void controlRelays();

bool validateConfig(const ThresholdConfig& c) {
  if (
    !isfinite(c.humidityTarget) ||
    !isfinite(c.humidityDeadband) ||
    !isfinite(c.temperatureTarget) ||
    !isfinite(c.temperatureDeadband) ||
    !isfinite(c.soilTarget) ||
    !isfinite(c.soilDeadband)
  ) {
    return false;
  }

  if (
    c.humidityTarget < 0 ||
    c.humidityTarget > 100 ||
    c.humidityDeadband < 0 ||
    c.humidityDeadband > 100
  ) {
    return false;
  }

  if (
    c.temperatureTarget < 0 ||
    c.temperatureTarget > 50 ||
    c.temperatureDeadband < 0 ||
    c.temperatureDeadband > 50
  ) {
    return false;
  }

  if (c.temperatureTarget + c.temperatureDeadband > 50) {
    return false;
  }

  if (
    c.soilTarget < 0 ||
    c.soilTarget > 100 ||
    c.soilDeadband < 0 ||
    c.soilDeadband > 100
  ) {
    return false;
  }

  return true;
}

bool saveConfig(const ThresholdConfig& c, const String& configId) {
  preferences.begin("greenhouse", false);

  preferences.putFloat("humTarget", c.humidityTarget);
  preferences.putFloat("humDead", c.humidityDeadband);
  preferences.putFloat("tempTarget", c.temperatureTarget);
  preferences.putFloat("tempDead", c.temperatureDeadband);
  preferences.putFloat("soilTarget", c.soilTarget);
  preferences.putFloat("soilDead", c.soilDeadband);
  preferences.putString("configId", configId);

  preferences.end();

  preferences.begin("greenhouse", true);

  bool ok =
    fabs(preferences.getFloat("humTarget", -999) - c.humidityTarget) < 0.01f &&
    fabs(preferences.getFloat("humDead", -999) - c.humidityDeadband) < 0.01f &&
    fabs(preferences.getFloat("tempTarget", -999) - c.temperatureTarget) < 0.01f &&
    fabs(preferences.getFloat("tempDead", -999) - c.temperatureDeadband) < 0.01f &&
    fabs(preferences.getFloat("soilTarget", -999) - c.soilTarget) < 0.01f &&
    fabs(preferences.getFloat("soilDead", -999) - c.soilDeadband) < 0.01f &&
    preferences.getString("configId", "") == configId;

  preferences.end();

  return ok;
}

void loadConfig() {
  preferences.begin("greenhouse", true);

  config.humidityTarget = preferences.getFloat("humTarget", 65.0f);
  config.humidityDeadband = preferences.getFloat("humDead", 5.0f);
  config.temperatureTarget = preferences.getFloat("tempTarget", 30.0f);
  config.temperatureDeadband = preferences.getFloat("tempDead", 5.0f);
  config.soilTarget = preferences.getFloat("soilTarget", 30.0f);
  config.soilDeadband = preferences.getFloat("soilDead", 5.0f);

  lastAppliedConfigId = preferences.getString("configId", "");

  preferences.end();

  if (!validateConfig(config)) {
    config = ThresholdConfig();
    Serial.println("Cau hinh luu khong hop le; dung cau hinh mac dinh.");
  }
}

void publishConfigState(const String& status) {
  DynamicJsonDocument doc(512);

  doc["status"] = status;
  doc["config_id"] = lastAppliedConfigId;
  
  doc["mist_mode"] = mistMode;
  doc["mist"] = (digitalRead(MIST_RELAY_PIN) == RELAY_ON);
  doc["fan_mode"] = fanMode;
  doc["fan"] = (digitalRead(FAN_RELAY_PIN) == RELAY_ON);
  doc["pump_mode"] = pumpMode;
  doc["pump"] = (digitalRead(PUMP_RELAY_PIN) == RELAY_ON);
  doc["light_mode"] = lightMode;
  doc["lamp"] = (digitalRead(LIGHT_RELAY_PIN) == RELAY_ON);

  JsonObject c = doc.createNestedObject("config");

  c["humidity_target"] = config.humidityTarget;
  c["humidity_deadband"] = config.humidityDeadband;
  c["temperature_target"] = config.temperatureTarget;
  c["temperature_deadband"] = config.temperatureDeadband;
  c["soil_target"] = config.soilTarget;
  c["soil_deadband"] = config.soilDeadband;

  String payload;
  serializeJson(doc, payload);

  bool published = mqttClient.publish(MQTT_STATE_TOPIC, payload.c_str(), true);
  Serial.print("MQTT state payload length: ");
  Serial.println(payload.length());
  if (!published) {
    Serial.println("LOI: Khong publish duoc lab/control/state. Kiem tra MQTT buffer/kết nối.");
  }
}

void publishConfigAck(
  const String& id,
  const char* status,
  const char* reason = ""
) {
  DynamicJsonDocument doc(512);

  doc["config_id"] = id;
  doc["status"] = status;

  if (reason && reason[0]) {
    doc["reason"] = reason;
  }

  String payload;
  serializeJson(doc, payload);

  mqttClient.publish(MQTT_ACK_TOPIC, payload.c_str(), false);
}

void handleMqttMessage(
  char* topicName,
  byte* payload,
  unsigned int length
) {
  String receivedTopic(topicName);
  String message;

  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  if (receivedTopic == MQTT_GET_CONFIG_TOPIC) {
    publishConfigState();
    return;
  }

  if (receivedTopic != MQTT_CONTROL_TOPIC) {
    return;
  }

  DynamicJsonDocument doc(512);
  DeserializationError err = deserializeJson(doc, message);

  if (err) {
    publishConfigAck("", "rejected", "invalid_json");
    return;
  }

  // --- THÊM XỬ LÝ LỆNH XÓA WI-FI ---
  if (doc.containsKey("action") && doc["action"] == "clear_wifi") {
    Serial.println("Nhận lệnh XÓA WI-FI từ Dashboard!");

    // Mở bộ nhớ NVS ở chế độ ghi và xóa cấu hình mạng
    preferences.begin("netcfg", false);
    preferences.remove("ssid");
    preferences.remove("wifiPass");
    preferences.end();

    // Phản hồi trạng thái ACK
    publishConfigAck("clear_wifi", "applied");
    
    Serial.println("Đã xóa SSID và Password. Đang chuyển sang chế độ AP...");
    delay(500);

    // Ngắt kết nối Wi-Fi hiện tại và bật chế độ AP
    WiFi.disconnect(true);
    WiFi.mode(WIFI_AP);
    WiFi.softAP("Greenhouse-Setup", "iotsetup123");
    configAPMode = true;

    // Cập nhật màn hình OLED thông báo AP Mode
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    
    display.setCursor(0, 0);
    display.print("DA XOA WIFI!");
    
    display.setCursor(0, 15);
    display.print("WiFi: Greenhouse-Setup");
    
    display.setCursor(0, 30);
    display.print("Pass: iotsetup123");
    
    display.setCursor(0, 45);
    display.print("Web: ");
    display.print(WiFi.softAPIP());
    
    display.display();
    return;
  }
  
  bool isActuatorCommand =
    doc.containsKey("mist_mode") || doc.containsKey("mist") ||
    doc.containsKey("fan_mode") || doc.containsKey("fan") ||
    doc.containsKey("pump_mode") || doc.containsKey("pump") ||
    doc.containsKey("light_mode") || doc.containsKey("lamp");

  if (isActuatorCommand) {
    if (doc.containsKey("mist_mode")) {
      String mode = doc["mist_mode"].as<String>();
      if (mode == "auto" || mode == "manual") mistMode = mode;
    }
    if (doc.containsKey("mist")) {
      manualMistState = (doc["mist"].as<int>() == 1);
      mistMode = "manual";
    }

    if (doc.containsKey("fan_mode")) {
      String mode = doc["fan_mode"].as<String>();
      if (mode == "auto" || mode == "manual") fanMode = mode;
    }
    if (doc.containsKey("fan")) {
      manualFanState = (doc["fan"].as<int>() == 1);
      fanMode = "manual";
    }

    if (doc.containsKey("pump_mode")) {
      String mode = doc["pump_mode"].as<String>();
      if (mode == "auto" || mode == "manual") pumpMode = mode;
    }
    if (doc.containsKey("pump")) {
      manualPumpState = (doc["pump"].as<int>() == 1);
      pumpMode = "manual";
    }

    if (doc.containsKey("light_mode")) {
      String mode = doc["light_mode"].as<String>();
      if (mode == "auto" || mode == "manual") lightMode = mode;
    }
    if (doc.containsKey("lamp")) {
      manualLampState = (doc["lamp"].as<int>() == 1);
      lightMode = "manual";
    }

    controlRelays();
    publishConfigState();
    return;
  }

  String id = doc["config_id"] | "";

  if (id.length() == 0) {
    publishConfigAck(id, "rejected", "missing_config_id");
    return;
  }

  if (id == lastAppliedConfigId) {
    publishConfigAck(id, "applied");
    publishConfigState();
    return;
  }

  ThresholdConfig candidate;

  candidate.humidityTarget = doc["humidity_target"] | NAN;
  candidate.humidityDeadband = doc["humidity_deadband"] | NAN;
  candidate.temperatureTarget = doc["temperature_target"] | NAN;
  candidate.temperatureDeadband = doc["temperature_deadband"] | NAN;
  candidate.soilTarget = doc["soil_target"] | NAN;
  candidate.soilDeadband = doc["soil_deadband"] | NAN;

  if (!validateConfig(candidate)) {
    publishConfigAck(id, "rejected", "invalid_value_or_deadband");
    return;
  }

  if (!saveConfig(candidate, id)) {
    publishConfigAck(id, "rejected", "persistence_failed");
    return;
  }

  config = candidate;
  lastAppliedConfigId = id;

  controlRelays();

  publishConfigAck(id, "applied");
  publishConfigState();

  Serial.println("Da ap dung va luu cau hinh moi.");
}

// ============================================================
// DIEU KHIEN RELAY
// ============================================================

void controlRelays() {
  if (mistMode == "manual") {
    mistIsOn = manualMistState;
  } else {
    if (!isnan(humidity)) {
      if (humidity < config.humidityTarget - config.humidityDeadband) {
        mistIsOn = true;
      } else if (humidity >= config.humidityTarget) {
        mistIsOn = false;
      }
    } else {
      mistIsOn = false;
    }
  }
  digitalWrite(MIST_RELAY_PIN, mistIsOn ? RELAY_ON : RELAY_OFF);

  if (fanMode == "manual") {
    fanIsOn = manualFanState;
  } else {
    if (!isnan(temperature)) {
      if (temperature > config.temperatureTarget + config.temperatureDeadband) {
        fanIsOn = true;
      } else if (temperature <= config.temperatureTarget) {
        fanIsOn = false;
      }
    } else {
      fanIsOn = false;
    }
  }
  digitalWrite(FAN_RELAY_PIN, fanIsOn ? RELAY_ON : RELAY_OFF);

  if (lightMode == "manual") {
    digitalWrite(LIGHT_RELAY_PIN, manualLampState ? RELAY_ON : RELAY_OFF);
  } else {
    digitalWrite(LIGHT_RELAY_PIN, isDark ? RELAY_ON : RELAY_OFF);
  }

  if (pumpMode == "manual") {
    pumpIsOn = manualPumpState;
  } else {
    if (soilHumidity < config.soilTarget - config.soilDeadband) {
      pumpIsOn = true;
    } else if (soilHumidity >= config.soilTarget) {
      pumpIsOn = false;
    }
  }
  digitalWrite(PUMP_RELAY_PIN, pumpIsOn ? RELAY_ON : RELAY_OFF);
}

// ============================================================
// HIEN THI OLED
// ============================================================

void drawOled() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  display.setCursor(0, 0);
  display.print("Nhiet do: ");

  if (isnan(temperature)) {
    display.print("Loi");
  } else {
    display.print(temperature, 1);
    display.print(" C");
  }

  display.setCursor(0, 15);
  display.print("Do am KK: ");

  if (isnan(humidity)) {
    display.print("Loi");
  } else {
    display.print(humidity, 0);
    display.print(" %");
  }

  display.setCursor(0, 30);
  display.print("Do am dat: ");
  display.print(soilHumidity, 0);
  display.print(" %");

  display.setCursor(0, 45);
  display.print("Anh sang: ");

  if (isDark) {
    display.print("TOI");
  } else {
    display.print("SANG");
  }

  display.display();
}

// ============================================================
// SETUP
// ============================================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  loadConfig();
  loadNetworkConfig();

  Serial.println();
  Serial.println("=================================");
  Serial.println("       ESP32-S3 SENSOR SYSTEM");
  Serial.println("=================================");

  analogReadResolution(12);
  Serial.println("ADC: 0 - 4095");

  Wire.begin(I2C_SDA, I2C_SCL);

  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println("Khong tim thay OLED!");

    while (true) {
      delay(1000);
    }
  }

  Serial.println("OLED OK");

  dht.begin();
  Serial.println("DHT11 DATA = GPIO6");
  Serial.println("DHT11 doc moi 10 giay");

  pinMode(LIGHT_SENSOR_PIN, INPUT);
  Serial.println("TH078 DO = GPIO17");

  pinMode(SOIL_SENSOR_PIN, INPUT);
  Serial.println("TH118 AO = GPIO3");

  pinMode(MIST_RELAY_PIN, OUTPUT);
  pinMode(FAN_RELAY_PIN, OUTPUT);
  pinMode(LIGHT_RELAY_PIN, OUTPUT);
  pinMode(PUMP_RELAY_PIN, OUTPUT);

  digitalWrite(MIST_RELAY_PIN, RELAY_OFF);
  digitalWrite(FAN_RELAY_PIN, RELAY_OFF);
  digitalWrite(LIGHT_RELAY_PIN, RELAY_OFF);
  digitalWrite(PUMP_RELAY_PIN, RELAY_OFF);

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(20, 20);
  display.print("ESP32-S3");
  display.setCursor(15, 35);
  display.print("Khoi dong...");
  display.display();

  delay(2000);

  readDHT();
  soilHumidity = readSoilSensor();
  readLightSensor();

  controlRelays();
  drawOled();

  // Ket noi Wi-Fi.
  connectWiFi();

  // Kiem tra TCP truoc khi ket noi MQTT.
  if (!configAPMode && WiFi.status() == WL_CONNECTED) {
    testMQTTConnection();
  }

  mqttClient.setBufferSize(512);
  mqttClient.setServer(mqttServer.c_str(), mqttPort);
  mqttClient.setCallback(handleMqttMessage);

  if (!configAPMode && WiFi.status() == WL_CONNECTED) {
    connectMQTT();
  }

  lastDHTRead = millis();
  lastMQTTPublish = millis();

  Serial.println();
  Serial.println("=================================");
  Serial.println("       HE THONG SAN SANG!");
  Serial.println("=================================");
}

// ============================================================
// LOOP
// ============================================================

void loop() {
  configServer.handleClient();

  // Kiem tra Wi-Fi.
  if (!configAPMode && WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi mat ket noi! Thu ket noi lai...");

    WiFi.disconnect();
    WiFi.begin(wifiSSID.c_str(), wifiPassword.c_str());

    unsigned long retryStarted = millis();

    while (
      WiFi.status() != WL_CONNECTED &&
      millis() - retryStarted < 10000UL
    ) {
      configServer.handleClient();
      delay(250);
    }

    if (WiFi.status() != WL_CONNECTED) {
      WiFi.mode(WIFI_AP);
      WiFi.softAP("Greenhouse-Setup", "iotsetup123");

      configAPMode = true;

      Serial.print("Config Mode: http://");
      Serial.println(WiFi.softAPIP());
    }
  }

  // Kiem tra MQTT.
  if (!configAPMode && WiFi.status() == WL_CONNECTED) {
    if (!mqttClient.connected()) {
      connectMQTT();
    }

    mqttClient.loop();
  }

  // Doc DHT11.
  if (millis() - lastDHTRead >= DHT_INTERVAL) {
    lastDHTRead = millis();

    readDHT();

    Serial.println(">>> DHT11 da doc du lieu moi");
  }

  soilHumidity = readSoilSensor();

  readLightSensor();

  controlRelays();

  if (!configAPMode) {
    drawOled();
  }

  // Gui MQTT.
  if (millis() - lastMQTTPublish >= MQTT_INTERVAL) {
    lastMQTTPublish = millis();

    if (
      !configAPMode &&
      WiFi.status() == WL_CONNECTED &&
      mqttClient.connected()
    ) {
      publishSensorData();
    }
  }

  // Hien thi du lieu tren Serial Monitor.
  Serial.println();
  Serial.println("--------------------------------");

  if (!isnan(temperature)) {
    Serial.print("Nhiet do: ");
    Serial.print(temperature, 1);
    Serial.println(" C");
  } else {
    Serial.println("Nhiet do: LOI");
  }

  if (!isnan(humidity)) {
    Serial.print("Do am KK: ");
    Serial.print(humidity, 0);
    Serial.println(" %");
  } else {
    Serial.println("Do am KK: LOI");
  }

  Serial.print("Do am dat: ");
  Serial.print(soilHumidity, 0);
  Serial.println(" %");

  Serial.print("Anh sang: ");

  if (isDark) {
    Serial.println("TOI");
  } else {
    Serial.println("SANG");
  }

  Serial.print("Phun suong: ");

  if (digitalRead(MIST_RELAY_PIN) == RELAY_ON) {
    Serial.println("ON");
  } else {
    Serial.println("OFF");
  }

  Serial.print("Quat: ");

  if (digitalRead(FAN_RELAY_PIN) == RELAY_ON) {
    Serial.println("ON");
  } else {
    Serial.println("OFF");
  }

  Serial.print("Den: ");

  if (digitalRead(LIGHT_RELAY_PIN) == RELAY_ON) {
    Serial.println("ON");
  } else {
    Serial.println("OFF");
  }

  Serial.print("May bom: ");

  if (digitalRead(PUMP_RELAY_PIN) == RELAY_ON) {
    Serial.println("ON");
  } else {
    Serial.println("OFF");
  }

  delay(1000);
}