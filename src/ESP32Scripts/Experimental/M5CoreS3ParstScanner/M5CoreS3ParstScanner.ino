/*
 * M5CoreS3 AI Parts Tracker Workbench (Live Viewfinder Version)
 * Displays a continuous camera preview on the LCD screen with a persistent text overlay.
 * Tapping the screen captures the current frame and uploads it to Gemini.
 */

#include "M5CoreS3.h"
#include "esp_camera.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include "base64.h"

// --- Configuration ---
const char* ssid     = "YOUR_WIFI_SSID_HERE";     
const char* password = "YOUR_WIFI_PASSWORD_HERE"; 
const char* apiKey   = "YOUR_API_KEY_HERE";
const char* host = "generativelanguage.googleapis.com";
const char* url  = "/v1beta/models/gemini-2.5-flash:generateContent?key=";

// Global flag to manage when to stop the viewfinder stream
bool processingScan = false;

void initCamera() {
    if (!CoreS3.Camera.begin()) {
        CoreS3.Display.clear();
        CoreS3.Display.drawString("Camera Init Fail", CoreS3.Display.width() / 2, CoreS3.Display.height() / 2);
        while (true) { delay(1000); }
    }
}

void showOverlayText(const char* text, uint16_t color) {
    CoreS3.Display.setTextColor(color);
    // Draw text with a slight background shadow effect to keep it highly visible over shifting camera pixels
    CoreS3.Display.drawString(text, (CoreS3.Display.width() / 2) + 2, (CoreS3.Display.height() - 30) + 2, &fonts::Font0); // Shadow
    CoreS3.Display.drawString(text, CoreS3.Display.width() / 2, CoreS3.Display.height() - 30);
}

void uploadAndAnalyze() {
    // Keep the current image frozen on the screen while processing
    CoreS3.Display.fillRect(0, 0, CoreS3.Display.width(), 40, BLACK); // Draw a clean status bar area at the top
    CoreS3.Display.setTextColor(GREEN);
    CoreS3.Display.drawString("Encoding JPG...", CoreS3.Display.width() / 2, 20);

    uint8_t *out_jpg   = NULL;
    size_t out_jpg_len = 0;
    
    // Compress the current live frame buffer snapshot to JPEG safely
    bool jpeg_converted = frame2jpg(CoreS3.Camera.fb, 15, &out_jpg, &out_jpg_len);

    if (!jpeg_converted || !out_jpg || out_jpg_len == 0) {
        CoreS3.Display.fillRect(0, 0, CoreS3.Display.width(), 40, BLACK);
        CoreS3.Display.drawString("JPG Encoding Fail", CoreS3.Display.width() / 2, 20);
        CoreS3.Camera.free();
        processingScan = false;
        return;
    }

    // Convert the clean binary array to a continuous Base64 text string
    String base64Image = base64::encode(out_jpg, out_jpg_len);
    
    Serial.print("\n[CAMERA DEBUG] Fresh JPEG Size: "); Serial.print(out_jpg_len); Serial.println(" bytes");
    Serial.print("[CAMERA DEBUG] Continuous Base64 Length: "); Serial.println(base64Image.length());

    // Free local pointers immediately to clear memory heap before starting JSON generation
    free(out_jpg);
    CoreS3.Camera.free();

    CoreS3.Display.fillRect(0, 0, CoreS3.Display.width(), 40, BLACK);
    CoreS3.Display.drawString("Uploading to Gemini...", CoreS3.Display.width() / 2, 20);
    
    WiFiClientSecure client;
    client.setInsecure(); // Skips explicit SSL handshake overhead for RAM conservation
    
    if (!client.connect(host, 443)) {
        CoreS3.Display.fillRect(0, 0, CoreS3.Display.width(), 40, BLACK);
        CoreS3.Display.drawString("API Conn Fail", CoreS3.Display.width() / 2, 20);
        processingScan = false;
        return;
    }

    // Allocate an 80KB memory arena for the complete payload structure
    DynamicJsonDocument doc(81920); 
    JsonArray contents = doc.createNestedArray("contents");
    JsonObject partsObj = contents.createNestedObject();
    JsonArray parts = partsObj.createNestedArray("parts");

    JsonObject textPrompt = parts.createNestedObject();
    textPrompt["text"] = "You are an AI parts tracker for an electronics workshop. "
                         "Please itemize the parts you see on my project tray, and tell me "
                         "how much of each component I have used. Format the output only as a clean "
                         "Markdown summary table with a Confidence Level and brief Notes column.";

    JsonObject inlineData = parts.createNestedObject();
    JsonObject dataDetails = inlineData.createNestedObject("inlineData");
    dataDetails["mimeType"] = "image/jpeg";
    dataDetails["data"] = base64Image;

    String jsonPayload;
    serializeJson(doc, jsonPayload);

    if (jsonPayload.length() == 0) {
        Serial.println("[ERROR] JSON Arena out of bounds! String truncated.");
        CoreS3.Display.drawString("JSON Buffer Error", CoreS3.Display.width() / 2, 20);
        processingScan = false;
        return;
    }
    
    client.print(String("POST ") + url + apiKey + " HTTP/1.1\r\n" +
                 "Host: " + host + "\r\n" +
                 "Content-Type: application/json\r\n" +
                 "Content-Length: " + jsonPayload.length() + "\r\n" +
                 "Connection: close\r\n\r\n" +
                 jsonPayload);

    CoreS3.Display.fillRect(0, 0, CoreS3.Display.width(), 40, BLACK);
    CoreS3.Display.drawString("Processing Table...", CoreS3.Display.width() / 2, 20);

    while (client.connected()) {
        String line = client.readStringUntil('\n');
        if (line == "\r") {
            break; 
        }
    }
    
    String response = client.readString();
    
    DynamicJsonDocument respDoc(16384);
    DeserializationError error = deserializeJson(respDoc, response);
    
    if (!error) {
        const char* textOutput = respDoc["candidates"][0]["content"]["parts"][0]["text"];
        if (textOutput) {
            Serial.println("\n--- GEMINI SCAN RESULTS ---");
            Serial.println(textOutput);
            Serial.println("---------------------------\n");
            CoreS3.Display.fillRect(0, 0, CoreS3.Display.width(), 40, BLACK);
            CoreS3.Display.drawString("Scan Done! See Serial", CoreS3.Display.width() / 2, 20);
            delay(5000); // Leave the success confirmation on screen for 5 seconds before returning to live view
        } else {
            CoreS3.Display.drawString("API Payload Error", CoreS3.Display.width() / 2, 20);
            Serial.println(response);
            delay(3000);
        }
    } else {
        CoreS3.Display.drawString("JSON Parse Error", CoreS3.Display.width() / 2, 20);
        Serial.println(response);
        delay(3000);
    }

    // Release the block flag to resume the viewfinder stream loop
    processingScan = false;
}

void setup() {
    auto cfg = M5.config();
    CoreS3.begin(cfg);
    Serial.begin(115200);
    
    CoreS3.Display.setTextColor(GREEN);
    CoreS3.Display.setTextDatum(middle_center);
    CoreS3.Display.setFont(&fonts::Orbitron_Light_24);
    CoreS3.Display.setTextSize(1);
    
    CoreS3.Display.drawString("WiFi connecting...", CoreS3.Display.width() / 2, CoreS3.Display.height() / 2);
    
    WiFi.begin(ssid, password);
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
    }
    
    initCamera();
    CoreS3.Display.clear();
}

void loop() {
    CoreS3.update();
    
    // If we aren't currently waiting for a network payload response, handle live preview streaming
    if (!processingScan) {
        if (CoreS3.Camera.get()) {
            // Push the direct, non-zoomed camera image stream array to the display hardware
            CoreS3.Display.pushImage(0, 0, CoreS3.Display.width(), CoreS3.Display.height(),
                                     (uint16_t *)CoreS3.Camera.fb->buf);
            
            // Re-render the guide text layout directly on top of the passing frame array
            showOverlayText("TAP SCREEN TO SCAN", GREEN);
            
            // Check touch state intersections while viewing the active frame
            if (CoreS3.Touch.getCount() > 0) {
                auto detail = CoreS3.Touch.getDetail(0);
                if (detail.wasPressed()) {
                    processingScan = true; // Set the flag to lock this frame state down immediately
                    uploadAndAnalyze();
                }
            }
            
            // Free the frame memory after updating the frame step
            CoreS3.Camera.free();
        }
    }
    delay(10); // Maintain a smooth frame update rate
}