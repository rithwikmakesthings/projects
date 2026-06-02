#include <Wire.h>
#include <Adafruit_PN532.h>
#include <Adafruit_NeoPixel.h>

// ==========================================
// --- GLOBAL FEATURE CONFIGURATION FLAGS ---
// ==========================================
const bool ENABLE_WIFI          = true;  
const bool ENABLE_GOOGLE_SHEETS = true;  
const bool ENABLE_SERIAL        = true;  

// --- ANIMATION BRIGHTNESS CONTROLS ---
// 0.00 = Original deep dynamic range (goes down to pure black)
// 0.50 = Dimmest parts will stay at 50% max brightness
// 0.80 = Highly compressed dynamic range (very subtle, shallow wave movement)
const float PACIFICA_GLOW_FLOOR = 0.25; 

const bool offlineSheets = (!ENABLE_WIFI || !ENABLE_GOOGLE_SHEETS); 

#if !offlineSheets
  #include <WiFi.h>
  #include "time.h"
  #include <HTTPClient.h>
  #include <NetworkClient.h>
#endif

// --- WI-FI CONFIGURATION ---
//Fill these in

const char* ssid     = "";     
const char* password = ""; 

// --- TIMEZONE CONFIGURATION ---
const char* time_zone = "AEST-10AEDT,M10.1.0,M4.1.0/3"; 
const char* ntpServer = "pool.ntp.org";

//Not secret (for now)
const char* googleScriptUrl = "https://script.google.com/macros/s/AKfycbzn92CBwwyFioMGMotaVybwOb-UPeaPKJTvrSUGC_2q9BOolE-atigVLafCJdGB-WsWVw/exec";

// --- PIN DEFINITIONS ---
#define I2C_SDA        8
#define I2C_SCL        9
#define PN532_IRQ     11
#define PN532_RESET   12

#define LED_PIN        6   
#define NUM_LEDS      13  
#define SWITCH_PIN     7   

const unsigned long debounceDelay = 75; 

// --- PRE-DEFINED TAG UIDS ---
const uint8_t TARGET_TAG_A[] = { 0x04, 0x51, 0xB7, 0xFA, 0x12, 0x72, 0x80 }; 
const uint8_t TARGET_TAG_B[] = { 0x04, 0xF3, 0xB0, 0xFA, 0x12, 0x72, 0x80 }; 
const uint8_t TARGET_TAG_C[] = { 0x04, 0xDD, 0xA0, 0xFA, 0x12, 0x72, 0x80 }; 

// --- OBJECT INITIALIZATION ---
Adafruit_PN532 nfc(PN532_IRQ, PN532_RESET, &Wire);
Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

// --- PROCESSOR INTER-CORE COMMUNICATION STRUCTURES ---
struct LedColorProfile {
  uint8_t r;
  uint8_t g;
  uint8_t b;
};

QueueHandle_t ledStateQueue = NULL;
QueueHandle_t serialLogQueue = NULL;

uint8_t activeR = 255;
uint8_t activeG = 255;
uint8_t activeB = 255;



void logMsg(String msg) {
  if (!ENABLE_SERIAL) return;
  String* msgPtr = new String(msg);
  if (serialLogQueue == NULL || xQueueSend(serialLogQueue, &msgPtr, 0) != pdPASS) {
    delete msgPtr; 
  }
}


// --- LIGHT ANIMATIONS ---
void setStripColor(uint8_t r, uint8_t g, uint8_t b) {
  for (int i = 0; i < NUM_LEDS; i++) {
    strip.setPixelColor(i, strip.Color(r, g, b));
  }
  strip.show();
}

void flashLEDs(uint8_t r, uint8_t g, uint8_t b, int count) {
  for (int i = 0; i < count; i++) {
    setStripColor(r, g, b);   
    delay(100);                
    setStripColor(0, 0, 0);   
    delay(100);                
  }
}

// Non-Blocking Dynamic Breathing Animation
void runBreathingAnimation() {
  float speedFactor = 0.002; 
  float val = (sin(millis() * speedFactor) + 1.0) / 2.0; 
  float brightnessModifier = 0.3 + (val * 0.7); 

  uint8_t rOut = activeR * brightnessModifier;
  uint8_t gOut = activeG * brightnessModifier;
  uint8_t bOut = activeB * brightnessModifier;

  for (int i = 0; i < NUM_LEDS; i++) {
    strip.setPixelColor(i, strip.Color(rOut, gOut, bOut));
  }
  strip.show();
}

// Optimized Pacifica Animation featuring a configurable brightness dynamic range clamp
void runPacificaAnimation() {
  unsigned long ms = millis();
  float wave1Speed = ms * 0.0015;  float wave1Scale = 0.5;
  float wave2Speed = ms * -0.0022; float wave2Scale = 0.8;
  float wave3Speed = ms * 0.0045;  float wave3Scale = 1.2;

  for (int i = 0; i < NUM_LEDS; i++) {
    float s1 = sin((i * wave1Scale) + wave1Speed);
    float s2 = sin((i * wave2Scale) + wave2Speed);
    float s3 = sin((i * wave3Scale) + wave3Speed);
    float combined = (s1 + s2 + s3 + 3.0) / 6.0;
    
    // Original wave shape math profile
    float waveWave = pow(combined, 2.0);

    // Apply linear compression: map raw 0.0->1.0 spectrum into GlowFloor->1.0 spectrum
    float brightnessModifier = PACIFICA_GLOW_FLOOR + (waveWave * (1.0f - PACIFICA_GLOW_FLOOR));

    uint8_t rOut = activeR * brightnessModifier;
    uint8_t gOut = activeG * brightnessModifier;
    uint8_t bOut = activeB * brightnessModifier;

    strip.setPixelColor(i, strip.Color(rOut, gOut, bOut));
  }
  strip.show();
}

bool compareUIDs(const uint8_t *scanned, uint8_t scannedLength, const uint8_t *target, uint8_t targetLength) {
  if (scannedLength != targetLength) return false;
  for (uint8_t i = 0; i < scannedLength; i++) {
    if (scanned[i] != target[i]) return false;
  }
  return true;
}

String getFormattedTimestamp() {
#if !offlineSheets
  if (ENABLE_WIFI) {
    struct tm timeinfo;
    if(getLocalTime(&timeinfo)){
      char timeStringBuff[50];
      strftime(timeStringBuff, sizeof(timeStringBuff), "%Y-%m-%d %H:%M:%S", &timeinfo);
      return String(timeStringBuff);
    }
  }
#endif
  return "OFFLINE_MODE"; 
}

String getTimestampStringRaw() {
#if !offlineSheets
  if (ENABLE_WIFI && WiFi.status() == WL_CONNECTED) {
    struct tm timeinfo;
    if(getLocalTime(&timeinfo)){
      char timeStringBuff[60];
      strftime(timeStringBuff, sizeof(timeStringBuff), "[%Y-%m-%d %H:%M:%S] ", &timeinfo);
      return String(timeStringBuff);
    }
  }
#endif
  return "[" + String(millis() / 1000) + "s since boot] ";
}

void sendTrayDashboard(bool a, bool b, bool c) {
  String ts = getTimestampStringRaw();
  String out = "\n===== TRAY STATUS DASHBOARD =====\n";
  out += ts + "Blue Tray:   " + (a ? "[STOWED AWAY]\n" : "[OUT IN USE]\n");
  out += ts + "Yellow Tray: " + (b ? "[STOWED AWAY]\n" : "[OUT IN USE]\n");
  out += ts + "Red Tray:    " + (c ? "[STOWED AWAY]\n" : "[OUT IN USE]\n");
  out += "==================================\n";
  logMsg(out);
}

void logEventToGoogleSheets(String trayName, String actionName, bool a, bool b, bool c) {
  if (offlineSheets || !ENABLE_GOOGLE_SHEETS) {
    String localLog = "📋 Local Log -> Tray: " + trayName + " | Action: " + actionName;
    logMsg(localLog);
    sendTrayDashboard(a, b, c);
    return;
  }

#if !offlineSheets
  if (!ENABLE_WIFI || WiFi.status() != WL_CONNECTED) {
    logMsg("🌐 Network Error: Wi-Fi offline, log skipped.");
    return;
  }

  HTTPClient http;
  http.begin(googleScriptUrl);
  http.addHeader("Content-Type", "application/json");

  String jsonPayload = "{\"timestamp\":\"" + getFormattedTimestamp() + 
                       "\",\"tray\":\"" + trayName + 
                       "\",\"action\":\"" + actionName + 
                       "\",\"duration_out_seconds\":0}";

  sendTrayDashboard(a, b, c);
  int httpResponseCode = http.POST(jsonPayload);
  
  if (httpResponseCode == HTTP_CODE_OK || httpResponseCode == 302) {
    logMsg("📡 Google Sheet spreadsheet updated successfully!");
  } else {
    logMsg("⚠️ Transaction delivery failed. HTTP Response Code: " + String(httpResponseCode));
  }
  http.end(); 
#endif
}

void checkAndScanTray(bool &a, bool &b, bool &c, char &currentTray) {
  uint8_t success;
  uint8_t uid[] = { 0, 0, 0, 0, 0, 0, 0 };  
  uint8_t uidLength;   
  LedColorProfile profile = {255, 255, 255};

  success = nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLength, 100);

  if (success) {
    if (compareUIDs(uid, uidLength, TARGET_TAG_A, sizeof(TARGET_TAG_A))) {
      logMsg("Blue Tray Stowed Away");
      profile = {40, 70, 255};
      a = true; currentTray = 'A';
      xQueueSend(ledStateQueue, &profile, 0);
      logEventToGoogleSheets("Blue", "stowed", a, b, c);
    } 
    else if (compareUIDs(uid, uidLength, TARGET_TAG_B, sizeof(TARGET_TAG_B))) {
      logMsg("Yellow Tray Stowed Away!");
      profile = {254, 198, 0};
      b = true; currentTray = 'B';
      xQueueSend(ledStateQueue, &profile, 0);
      logEventToGoogleSheets("Yellow", "stowed", a, b, c);
    } 
    else if (compareUIDs(uid, uidLength, TARGET_TAG_C, sizeof(TARGET_TAG_C))) { 
      logMsg("Red Tray Stowed Away!");
      profile = {255, 0, 0};
      c = true; currentTray = 'C';
      xQueueSend(ledStateQueue, &profile, 0);
      logEventToGoogleSheets("Red", "stowed", a, b, c);
    }
    else {
      String unreg = "❓ Unregistered tag read! UID Value: ";
      for (uint8_t i = 0; i < uidLength; i++) {
        unreg += "0x";
        if (uid[i] < 0x10) unreg += "0";
        unreg += String(uid[i], HEX);
        if (i < uidLength - 1) unreg += ", ";
      }
      logMsg(unreg);
      profile = {255, 255, 255};
      currentTray = 'U'; 
      xQueueSend(ledStateQueue, &profile, 0);
      logEventToGoogleSheets("Unknown", "stowed", a, b, c);
    }
  } 
  else {
    logMsg("⚠️ Switch closed, no RFID detected.");
    profile = {255, 255, 255};
    currentTray = 'U'; 
    xQueueSend(ledStateQueue, &profile, 0);
    logEventToGoogleSheets("EmptyObject", "stowed", a, b, c);
  }
}

void hardwareWorkerTask(void *pvParameters) {
  bool localTagAStowed = false;
  bool localTagBStowed = false;
  bool localTagCStowed = false;
  
  bool stableState = false;
  bool lastRawState = false;
  unsigned long localDebounceTime = 0;
  char localStowedTrayChar = ' ';

  pinMode(SWITCH_PIN, INPUT_PULLUP);
  Wire.begin(I2C_SDA, I2C_SCL);
  nfc.begin();

  uint32_t versiondata = nfc.getFirmwareVersion();
  if (!versiondata) {
    logMsg("⚠️ ERROR: PN532 chip not detected!");
    LedColorProfile errProfile = {255, 0, 0};
    xQueueSend(ledStateQueue, &errProfile, 0);
    while (1) vTaskDelay(pdMS_TO_TICKS(10));
  }
  nfc.SAMConfig();
  logMsg("System Ready.");

  stableState = (digitalRead(SWITCH_PIN) == LOW);
  lastRawState = stableState;
  if (stableState) {
    checkAndScanTray(localTagAStowed, localTagBStowed, localTagCStowed, localStowedTrayChar);
  }

  while (true) {
    bool currentRaw = (digitalRead(SWITCH_PIN) == LOW);
    if (currentRaw != lastRawState) {
      localDebounceTime = millis();
    }
    lastRawState = currentRaw;

    if ((millis() - localDebounceTime) > debounceDelay) {
      if (currentRaw != stableState) {
        stableState = currentRaw;
        if (stableState == true) {
          checkAndScanTray(localTagAStowed, localTagBStowed, localTagCStowed, localStowedTrayChar);
        } else {
          LedColorProfile resetProfile = {255, 255, 255};
          xQueueSend(ledStateQueue, &resetProfile, 0);

          if (localStowedTrayChar == 'A') {
            localTagAStowed = false;
            logEventToGoogleSheets("Blue", "removed", localTagAStowed, localTagBStowed, localTagCStowed);
          } else if (localStowedTrayChar == 'B') {
            localTagBStowed = false;
            logEventToGoogleSheets("Yellow", "removed", localTagAStowed, localTagBStowed, localTagCStowed);
          } else if (localStowedTrayChar == 'C') {
            localTagCStowed = false;
            logEventToGoogleSheets("Red", "removed", localTagAStowed, localTagBStowed, localTagCStowed);
          } else {
            logEventToGoogleSheets("Unknown", "removed", localTagAStowed, localTagBStowed, localTagCStowed);
          }
          localStowedTrayChar = ' ';
        }
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10)); 
  }
}

void setup(void) {
  if (ENABLE_SERIAL) {
    Serial.begin(115200);
    while (!Serial) delay(10);
    Serial.println("\n--- Program Booting ---");
  }

  ledStateQueue  = xQueueCreate(5, sizeof(LedColorProfile));
  serialLogQueue = xQueueCreate(20, sizeof(String*));

  strip.begin();
  strip.setBrightness(255); 
  
  activeR = 255; activeG = 255; activeB = 255;
  setStripColor(0, 0, 0); 
  strip.show();

  if (offlineSheets) {
    if (ENABLE_SERIAL) Serial.println("ℹ️ Offline Mode Enabled. Skipping Wi-Fi & NTP Setup.");
    flashLEDs(255, 165, 0, 2); 
  } 
  else {
#if !offlineSheets
    if (ENABLE_WIFI) {
      if (ENABLE_SERIAL) Serial.println("Connecting to Wi-Fi: " + String(ssid));
      WiFi.begin(ssid, password);
      unsigned long startWifiTime = millis();
      
      while ((millis() - startWifiTime < 5000) || (WiFi.status() != WL_CONNECTED && (millis() - startWifiTime) < 15000)) {
        runBreathingAnimation(); 
        yield();                                      
      }
      if (WiFi.status() == WL_CONNECTED) {
        if (ENABLE_SERIAL) Serial.println("\n✅ Wi-Fi Connected!");
        flashLEDs(0, 255, 0, 2); 
        configTzTime(time_zone, ntpServer);
        if (ENABLE_SERIAL) Serial.println("Synchronizing wall clock time...");
        unsigned long startTimeSync = millis();
        struct tm timeinfo;
        
        while(!getLocalTime(&timeinfo)){
          runBreathingAnimation(); 
          yield();
          if (millis() - startTimeSync > 10000) {
            if (ENABLE_SERIAL) Serial.println("\n⚠️ NTP Time Sync Timeout!");
            break;
          }
        }
        if (ENABLE_SERIAL) Serial.println("\n✅ Time successfully synchronized!");
      } else {
        if (ENABLE_SERIAL) Serial.println("\n❌ Wi-Fi Connection Failed!");
        flashLEDs(255, 0, 0, 4); 
      }
    }
#endif
  }

  xTaskCreatePinnedToCore(hardwareWorkerTask, "HW_Task", 8192, NULL, 1, NULL, 0);
}

void loop(void) {
  yield();

  LedColorProfile inboundColor;
  if (xQueueReceive(ledStateQueue, &inboundColor, 0) == pdPASS) {
    activeR = inboundColor.r;
    activeG = inboundColor.g;
    activeB = inboundColor.b;
  }

  runPacificaAnimation();

  String* serialLinePtr;
  if (xQueueReceive(serialLogQueue, &serialLinePtr, 0) == pdPASS) {
    if (ENABLE_SERIAL) {
      Serial.println(*serialLinePtr);
    }
    delete serialLinePtr; 
  }
}