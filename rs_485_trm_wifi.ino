#include <ESP8266WiFi.h>
#include <WiFiManager.h>
#include <PubSubClient.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <SoftwareSerial.h>
#include <ModbusMaster.h>

// ====== ПИНЫ RS-485 ======
#define RS485_RX D2
#define RS485_TX D1
#define RS485_DE D6
#define RS485_RE D5

// ====== ЗНАЧЕНИЯ ПО УМОЛЧАНИЮ ======
char mqtt_server[40]   = "__mqtt__public__address__"; // 135.106.198.136
char mqtt_port[6]      = "1883";
char mqtt_topic[50]    = "home/trm/compressor/esp01/temperature";
char mqtt_user[32]     = "esp_user";      // <-- замените
char mqtt_password[32] = "NewStrongPass123";     // <-- замените
char poll_interval[8]  = "10";              // интервал опроса/публикации, сек
// ===================================

const int RESET_BUTTON_PIN = 0;

// Интервал попыток переподключения MQTT (мс)
const unsigned long MQTT_RETRY_INTERVAL = 5000;

WiFiClient espClient;
PubSubClient client(espClient);

SoftwareSerial rs485Serial(RS485_RX, RS485_TX);
ModbusMaster node;

bool shouldSaveConfig = false;

void preTransmission() {
  digitalWrite(RS485_RE, HIGH);
  digitalWrite(RS485_DE, HIGH);
}

void postTransmission() {
  digitalWrite(RS485_DE, LOW);
  digitalWrite(RS485_RE, LOW);
}

void saveConfigCallback() {
  Serial.println("Настройки сохранены пользователем");
  shouldSaveConfig = true;
}

void loadConfig() {
  if (LittleFS.begin()) {
    Serial.println("Файловая система подключена");
    if (LittleFS.exists("/config.json")) {
      File configFile = LittleFS.open("/config.json", "r");
      if (configFile) {
        size_t size = configFile.size();
        std::unique_ptr<char[]> buf(new char[size]);
        configFile.readBytes(buf.get(), size);

        DynamicJsonDocument doc(1024);
        DeserializationError error = deserializeJson(doc, buf.get());
        if (!error) {
          strcpy(mqtt_server,   doc["mqtt_server"]   | "__mqtt__public__address__"); // 135.106.198.136
          strcpy(mqtt_port,     doc["mqtt_port"]     | "1883");
          strcpy(mqtt_topic,    doc["mqtt_topic"]    | "home/trm/compressor/esp01/temperature");
          strcpy(mqtt_user,     doc["mqtt_user"]     | "esp_user");
          strcpy(mqtt_password, doc["mqtt_password"] | "NewStrongPass123");
          strcpy(poll_interval, doc["poll_interval"] | "10");
          Serial.println("Настройки загружены из файла");
        }
        configFile.close();
      }
    }
  } else {
    Serial.println("Не удалось подключить файловую систему");
  }
}

void saveConfig() {
  Serial.println("Сохранение настроек в файл...");
  DynamicJsonDocument doc(1024);
  doc["mqtt_server"]   = mqtt_server;
  doc["mqtt_port"]     = mqtt_port;
  doc["mqtt_topic"]    = mqtt_topic;
  doc["mqtt_user"]     = mqtt_user;
  doc["mqtt_password"] = mqtt_password;
  doc["poll_interval"] = poll_interval;

  File configFile = LittleFS.open("/config.json", "w");
  if (!configFile) {
    Serial.println("Не удалось открыть файл для записи");
    return;
  }
  serializeJson(doc, configFile);
  configFile.close();
  Serial.println("Настройки сохранены");
}

void reconnectMQTT() {
  if (client.connected()) return;
  Serial.print("Попытка подключения к MQTT...");
  if (client.connect("ESP8266Client", mqtt_user, mqtt_password)) {
    Serial.println(" подключен");
  } else {
    Serial.print(" ошибка, rc=");
    Serial.println(client.state());
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  // ====== БЛОК СБРОСА WI-FI ======
  pinMode(RESET_BUTTON_PIN, INPUT_PULLUP);
  if (digitalRead(RESET_BUTTON_PIN) == LOW) {
    Serial.println("Reset wifi");

    WiFiManager wifiManager;
    wifiManager.resetSettings();
    ESP.eraseConfig();
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);

    Serial.println("Wi-Fi config erased. Rebooting...");
    delay(2000);
    ESP.restart();
  }
  // ===============================

  // ====== ИНИЦИАЛИЗАЦИЯ RS-485 ======
  rs485Serial.begin(9600);
  pinMode(RS485_DE, OUTPUT);
  pinMode(RS485_RE, OUTPUT);
  digitalWrite(RS485_DE, LOW);
  digitalWrite(RS485_RE, LOW);

  node.begin(1, rs485Serial);
  node.preTransmission(preTransmission);
  node.postTransmission(postTransmission);
  // =================================

  loadConfig();

  WiFiManager wifiManager;
  wifiManager.setConfigPortalTimeout(180);
  wifiManager.setTimeout(300);

  WiFiManagerParameter custom_mqtt_server("server",   "MQTT Server",   mqtt_server,   40);
  WiFiManagerParameter custom_mqtt_port("port",       "MQTT Port",     mqtt_port,     6);
  WiFiManagerParameter custom_mqtt_topic("topic",     "MQTT Topic",    mqtt_topic,    50);
  WiFiManagerParameter custom_mqtt_user("user",       "MQTT User",     mqtt_user,     32);
  WiFiManagerParameter custom_mqtt_password("password","MQTT Password", mqtt_password, 32);
  WiFiManagerParameter custom_poll_interval("interval","Poll interval (sec)", poll_interval, 8);

  wifiManager.addParameter(&custom_mqtt_server);
  wifiManager.addParameter(&custom_mqtt_port);
  wifiManager.addParameter(&custom_mqtt_topic);
  wifiManager.addParameter(&custom_mqtt_user);
  wifiManager.addParameter(&custom_mqtt_password);
  wifiManager.addParameter(&custom_poll_interval);

  wifiManager.setSaveConfigCallback(saveConfigCallback);

  if (!wifiManager.autoConnect("ESP8266-Config")) {
    Serial.println("Не удалось подключиться и время вышло");
    delay(3000);
    ESP.restart();
  }

  if (shouldSaveConfig) {
    strcpy(mqtt_server,   custom_mqtt_server.getValue());
    strcpy(mqtt_port,     custom_mqtt_port.getValue());
    strcpy(mqtt_topic,    custom_mqtt_topic.getValue());
    strcpy(mqtt_user,     custom_mqtt_user.getValue());
    strcpy(mqtt_password, custom_mqtt_password.getValue());
    strcpy(poll_interval, custom_poll_interval.getValue());
    saveConfig();
  }

  Serial.println("Подключено к WiFi");
  Serial.print("Адрес MQTT сервера: ");
  Serial.println(mqtt_server);
  Serial.print("Пользователь MQTT: ");
  Serial.println(mqtt_user);
  Serial.print("Интервал опроса (сек): ");
  Serial.println(poll_interval);

  client.setServer(mqtt_server, atoi(mqtt_port));

  Serial.println("TRM202 Reader Start...");
}

void loop() {
  // ====== НЕБЛОКИРУЮЩЕЕ ПЕРЕПОДКЛЮЧЕНИЕ К MQTT ======
  static unsigned long lastMqttAttempt = 0;
  if (!client.connected()) {
    if (millis() - lastMqttAttempt >= MQTT_RETRY_INTERVAL) {
      lastMqttAttempt = millis();
      reconnectMQTT();
    }
  }
  // =================================================

  client.loop();

  // ====== ОПРОС MODBUS + ПУБЛИКАЦИЯ ======
  static unsigned long lastPoll = 0;

  // Пересчитываем интервал каждый раз — если поменяли через портал без перезагрузки,
  // новое значение применится (хотя на практике портал требует перезагрузки)
  unsigned long pollIntervalMs = (unsigned long)atoi(poll_interval) * 1000UL;
  if (pollIntervalMs < 1000UL) pollIntervalMs = 1000UL; // минимум 1 секунда

  if (millis() - lastPoll >= pollIntervalMs) {
    lastPoll = millis();

    uint8_t result = node.readHoldingRegisters(0x0001, 1);

    if (result == node.ku8MBSuccess) {
      uint16_t rawValue = node.getResponseBuffer(0);
      float temperature = rawValue / 10.0; // подстройте под dPt1 ТРМ202

      Serial.print("Temp: ");
      Serial.println(temperature);

      if (client.connected()) {
        String payload = String(temperature, 1);
        if (client.publish(mqtt_topic, payload.c_str())) {
          Serial.print("Отправлено в топик ");
          Serial.print(mqtt_topic);
          Serial.print(": ");
          Serial.println(payload);
        } else {
          Serial.println("Ошибка публикации в MQTT");
        }
      } else {
        Serial.println("MQTT не подключен — пропуск публикации");
      }
    } else {
      Serial.print("Modbus Error: 0x");
      Serial.println(result, HEX);
    }
  }
  // ======================================
}