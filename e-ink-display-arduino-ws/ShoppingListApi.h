#ifndef SHOPPING_LIST_API_H
#define SHOPPING_LIST_API_H

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ESPmDNS.h>

static const char* SHOPPING_WIFI_SSID = "Hudson";
static const char* SHOPPING_WIFI_PASSWORD = "12345678";

// The Pi is found by its hostname over mDNS (rpi4-0.local), so its IP can change.
// Leave off the ".local" suffix here.
static const char* SHOPPING_PI_HOSTNAME = "rpi4-0";
static const uint16_t SHOPPING_PI_PORT = 5001;
// Used only if the mDNS lookup fails (e.g. a hotspot that blocks multicast).
// Set to "" to disable the fallback.
static const char* SHOPPING_PI_FALLBACK_IP = "172.17.90.30";

struct ApiItem {
  String id;
  String text;
};

static IPAddress apiPiIp;        // 0.0.0.0 until resolved
static bool apiMdnsStarted = false;

inline void apiForgetPi() {
  apiPiIp = IPAddress();
}

inline bool apiResolvePi() {
  if ((uint32_t)apiPiIp != 0) return true;

  if (!apiMdnsStarted) {
    apiMdnsStarted = MDNS.begin("fridge-pad");
    if (!apiMdnsStarted) Serial.println("mDNS start failed.");
  }

  if (apiMdnsStarted) {
    Serial.print("Resolving ");
    Serial.print(SHOPPING_PI_HOSTNAME);
    Serial.println(".local ...");
    IPAddress ip = MDNS.queryHost(SHOPPING_PI_HOSTNAME, 3000);
    if ((uint32_t)ip != 0) {
      apiPiIp = ip;
      Serial.print("Pi found at ");
      Serial.println(apiPiIp);
      return true;
    }
    Serial.println("mDNS lookup failed.");
  }

  if (strlen(SHOPPING_PI_FALLBACK_IP) > 0 && apiPiIp.fromString(SHOPPING_PI_FALLBACK_IP)) {
    Serial.print("Using fallback Pi IP ");
    Serial.println(apiPiIp);
    return true;
  }

  return false;
}

// Builds e.g. "http://172.17.90.30:5001/api/list". Returns "" if the Pi can't be found.
inline String apiUrl(const char* path) {
  if (!apiResolvePi()) return "";
  return "http://" + apiPiIp.toString() + ":" + String(SHOPPING_PI_PORT) + "/api" + path;
}

// A negative HTTPClient status means the connection itself failed, so the
// Pi's address may have changed: look it up again on the next request.
inline void apiCheckConnection(int status) {
  if (status < 0) apiForgetPi();
}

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
    apiForgetPi();  // new network session: the Pi may have a new IP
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

  String url = apiUrl("/list");
  if (url.length() == 0) return -1;

  HTTPClient http;
  http.begin(url);
  http.setTimeout(8000);

  int status = http.GET();
  apiCheckConnection(status);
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

  String url = apiUrl("/list/add");
  if (url.length() == 0) return false;

  HTTPClient http;
  http.begin(url);
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(8000);

  String body = "{\"text\":\"" + apiEscapeJson(text) + "\"}";
  int status = http.POST(body);
  apiCheckConnection(status);
  Serial.print("ADD response: ");
  Serial.println(status);
  http.end();

  return status == HTTP_CODE_CREATED;
}

inline bool apiRemoveItem(const String& id) {
  if (id.length() == 0 || !apiEnsureWiFi()) return false;

  String url = apiUrl("/list/remove");
  if (url.length() == 0) return false;

  HTTPClient http;
  http.begin(url);
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(8000);

  String body = "{\"id\":\"" + apiEscapeJson(id) + "\"}";
  int status = http.POST(body);
  apiCheckConnection(status);
  Serial.print("REMOVE response: ");
  Serial.println(status);
  http.end();

  return status == HTTP_CODE_OK;
}

#endif
