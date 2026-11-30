#ifndef SHOPPING_LIST_API_H
#define SHOPPING_LIST_API_H

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>

// Update this address if the Raspberry Pi receives a different Wi-Fi IP.
static const char* SHOPPING_WIFI_SSID = "indiana_jones";
static const char* SHOPPING_WIFI_PASSWORD = "i_love_potatoes_!!";
static const char* SHOPPING_API_BASE = "http://192.168.1.174:5000/api";

struct ApiItem {
  String id;
  String text;
};

inline void apiConnectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(SHOPPING_WIFI_SSID, SHOPPING_WIFI_PASSWORD);

  Serial.print("Connecting to WiFi");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("WiFi connected. ESP32 IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("WiFi connection failed.");
  }
}

inline bool apiEnsureWiFi() {
  if (WiFi.status() == WL_CONNECTED) return true;
  apiConnectWiFi();
  return WiFi.status() == WL_CONNECTED;
}

inline String apiReadJsonString(const String& json, int start, const String& key, int* endIndex) {
  String marker = "\"";
  marker += key;
  marker += "\":\"";
  int begin = json.indexOf(marker, start);
  if (begin < 0) return "";
  begin += marker.length();

  String result;
  bool escaped = false;
  for (int i = begin; i < json.length(); i++) {
    char c = json[i];
    if (escaped) {
      result += c;
      escaped = false;
    } else if (c == '\\') {
      escaped = true;
    } else if (c == '"') {
      if (endIndex) *endIndex = i + 1;
      return result;
    } else {
      result += c;
    }
  }
  return "";
}

inline int apiGetList(ApiItem* items, int maxItems) {
  if (!apiEnsureWiFi()) return -1;

  HTTPClient http;
  http.begin(String(SHOPPING_API_BASE) + "/list");
  http.setTimeout(8000);

  int status = http.GET();
  if (status != HTTP_CODE_OK) {
    Serial.print("GET list failed: ");
    Serial.println(status);
    http.end();
    return -1;
  }

  String json = http.getString();
  http.end();

  int cursor = json.indexOf("\"items\"");
  if (cursor < 0) return 0;

  int count = 0;
  while (count < maxItems) {
    int idEnd = -1;
    String id = apiReadJsonString(json, cursor, "id", &idEnd);
    if (id.length() == 0) break;

    int textEnd = -1;
    String text = apiReadJsonString(json, idEnd, "text", &textEnd);
    if (text.length() == 0) break;

    items[count].id = id;
    items[count].text = text;
    count++;
    cursor = textEnd;
  }

  return count;
}

inline String apiEscapeJson(const String& input) {
  String escaped;
  for (int i = 0; i < input.length(); i++) {
    char c = input[i];
    if (c == '"' || c == '\\') escaped += '\\';
    escaped += c;
  }
  return escaped;
}

inline bool apiAddItem(const String& text) {
  if (!apiEnsureWiFi()) return false;

  HTTPClient http;
  http.begin(String(SHOPPING_API_BASE) + "/list/add");
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(8000);

  String body = "{\"text\":\"" + apiEscapeJson(text) + "\"}";
  int status = http.POST(body);
  Serial.print("ADD response: ");
  Serial.println(status);
  http.end();

  return status == HTTP_CODE_CREATED;
}

inline bool apiRemoveItem(const String& id) {
  if (id.length() == 0 || !apiEnsureWiFi()) return false;

  HTTPClient http;
  http.begin(String(SHOPPING_API_BASE) + "/list/remove");
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(8000);

  String body = "{\"id\":\"" + apiEscapeJson(id) + "\"}";
  int status = http.POST(body);
  Serial.print("REMOVE response: ");
  Serial.println(status);
  http.end();

  return status == HTTP_CODE_OK;
}

#endif
