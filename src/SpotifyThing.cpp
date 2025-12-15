
#include <Arduino.h>
#include <M5Stack.h> // Core M5Stack Library
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include "esp_random.h"
#include <FS.h>
#include <SPI.h>

// --- FIX: Undefine macros for ArduinoJson conflicts ---
#ifdef swap
#undef swap
#endif
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

#include <ArduinoJson.h>
#include <Button2.h>
#include <WiFiManager.h>
#include <QRCode.h>

// ============================================================
// === CONFIGURATION ===
// ============================================================

#define SPOTIFY_REFRESH_RATE_MS 1000 
#define AP_NAME "SpotifySetup"
#define SLEEP_TIMEOUT_MS 300000 // 5 Minutes

// --- M5STACK PINS ---
// M5Stack Basic Buttons: A=39, B=38, C=37
#define PIN_PREV   39
#define PIN_PLAY   38
#define PIN_NEXT   37

// --- API ENDPOINTS ---
const char* SPOT_PLAYER = "https://api.spotify.com/v1/me/player";
const char* SPOT_NEXT   = "https://api.spotify.com/v1/me/player/next";
const char* SPOT_PREV   = "https://api.spotify.com/v1/me/player/previous";
const char* SPOT_PLAY   = "https://api.spotify.com/v1/me/player/play";
const char* SPOT_PAUSE  = "https://api.spotify.com/v1/me/player/pause";
const char* SPOT_VOLUME = "https://api.spotify.com/v1/me/player/volume";
const char* SPOT_SEEK   = "https://api.spotify.com/v1/me/player/seek";
const char* SPOT_LIB    = "https://api.spotify.com/v1/me/tracks"; 

// --- COLORS (Standard ILI9341) ---
#define C_BLACK   BLACK
#define C_WHITE   WHITE
#define C_RED     RED
#define C_GREEN   GREEN
#define C_BLUE    BLUE
#define C_CYAN    CYAN
#define C_MAGENTA MAGENTA
#define C_ORANGE  ORANGE
#define C_GREY    LIGHTGREY

// ============================================================
// === GLOBAL OBJECTS & VARIABLES ===
// ============================================================

Preferences prefs;
SemaphoreHandle_t dataMutex;
TaskHandle_t spotifyTaskHandle;

Button2 btnPrev, btnPlay, btnNext;

// Authentication
char accesstoken[512] = ""; 
char deviceId[40] = "";     
const char* authurl = "https://spotauth-36097512380.europe-west1.run.app/";
char urlbuffer[1024];  
char g_lastSpotifyDeviceID[64] = ""; 

// Data State
struct SpotifyState {
    char trackName[128];
    char artistName[128];
    char albumName[128];
    char deviceName[64];
    char trackID[64]; 
    bool isPlaying;
    int progressMS;
    int durationMS;
    int volumePercent;
    bool loggedIn;
};

SpotifyState sharedState;
bool newDataAvailable = false;

// Display Tracking
char lastTrackName[128] = ""; 
char lastDeviceName[64] = ""; 
int lastVolume = -1;          
bool lastIsPlaying = false; 
int lastBarWidth = -1; 

// Logic Control
// FIX: Added 'volatile' to thread-shared flags
volatile bool triggerNext = false;
volatile bool triggerPrev = false;
volatile bool triggerPlay = false;
volatile bool triggerLike = false;
volatile int  triggerVolumeChange = 0;
<<<<<<< HEAD
volatile bool triggerRefresh = false; // Triggers immediate API poll

unsigned long lastActivityTime = 0;
// FIX: Added 'volatile' because Core 0 reads this while Core 1 writes it
=======
volatile bool triggerRefresh = false; 

unsigned long lastActivityTime = 0;
>>>>>>> 5f475f5 (m5 port from original code)
volatile bool isSleeping = false; 

// Timers
unsigned long resetComboStartTime = 0;
bool isResetting = false;
int lastResetCountdown = -1;

unsigned long logoutStartTime = 0;
bool isLoggingOut = false;

unsigned long nextPressTime = 0;
unsigned long prevPressTime = 0;
unsigned long lastVolRepeat = 0;
unsigned long playPressTime = 0;
bool isSavingTrack = false;
unsigned long feedbackMessageClearTime = 0;
bool showFeedbackMessage = false;

// ============================================================
// === FORWARD DECLARATIONS ===
// ============================================================
void updateDisplay();
void showPopup(const char* text, uint16_t color);
void showQRCode(const char* data, const char* title, const char* footer);
void clearScreen();
bool wakeUp();
void configModeCallback(WiFiManager *myWiFiManager);
void connect_to_wifi();
void gen_random_hex(char* buffer, int numBytes);

boolean refreshAccessToken(char *targetBuffer, const char* baseurl);
boolean getSpotifyData();
void sendSpotifyCommand(const char* method, const char* endpoint);
void saveToLiked();
void setSpotifyVolume(int percent);
void spotifyTask(void * parameter);

// ============================================================
// === HELPER FUNCTIONS ===
// ============================================================

void showPopup(const char* text, uint16_t color) {
    int boxW = 260; int boxH = 80;
    int boxX = (320 - boxW) / 2;
    int boxY = (240 - boxH) / 2;
    
    M5.Lcd.fillRect(boxX, boxY, boxW, boxH, C_WHITE);
    M5.Lcd.drawRect(boxX, boxY, boxW, boxH, C_BLACK);
    
    M5.Lcd.setCursor(boxX + 20, boxY + 30); 
    M5.Lcd.setTextColor(color, C_WHITE);
    M5.Lcd.setTextSize(2);
    M5.Lcd.println(text);
}

void clearScreen() {
    M5.Lcd.fillScreen(C_BLACK);
    lastTrackName[0] = '\0';
    lastDeviceName[0] = '\0';
    lastVolume = -1;
    lastIsPlaying = !sharedState.isPlaying; 
    lastBarWidth = -1; 
}

void showQRCode(const char* data, const char* title, const char* footer) {
    M5.Lcd.fillScreen(C_BLACK);
    M5.Lcd.setCursor(0, 5);
    M5.Lcd.setTextColor(C_WHITE, C_BLACK);
    M5.Lcd.setTextSize(2);
    M5.Lcd.println(title);
    
    QRCode qrcode;
    uint8_t qrcodeData[qrcode_getBufferSize(5)]; 
    qrcode_initText(&qrcode, qrcodeData, 5, ECC_LOW, data);

    int scale = 4; 
    int border = 5;
    int startX = (320 - (qrcode.size * scale)) / 2;
    int startY = 40;

    M5.Lcd.fillRect(startX - border, startY - border, (qrcode.size * scale) + (border*2), (qrcode.size * scale) + (border*2), C_WHITE);

    for (uint8_t y = 0; y < qrcode.size; y++) {
        for (uint8_t x = 0; x < qrcode.size; x++) {
            if (qrcode_getModule(&qrcode, x, y)) {
                M5.Lcd.fillRect(startX + (x * scale), startY + (y * scale), scale, scale, C_BLACK);
            }
        }
    }
    
    M5.Lcd.setCursor(10, 200);
    M5.Lcd.setTextColor(C_GREEN, C_BLACK);
    M5.Lcd.setTextSize(1);
    M5.Lcd.println(footer);
}

void updateDisplay() {
    bool trackChanged = strcmp(sharedState.trackName, lastTrackName) != 0;

    if (trackChanged) {
        M5.Lcd.fillRect(0, 0, 320, 180, C_BLACK); 
        strlcpy(lastTrackName, sharedState.trackName, sizeof(lastTrackName));
        
        M5.Lcd.setTextWrap(true);

        // Track Title
        M5.Lcd.setCursor(10, 15);
        M5.Lcd.setTextColor(C_WHITE, C_BLACK);
        M5.Lcd.setTextSize(3); 
        M5.Lcd.println(sharedState.trackName);
        
        // Artist Name
        int yPos = M5.Lcd.getCursorY() + 5;
        if (yPos > 120) yPos = 120; 
        M5.Lcd.setCursor(10, yPos); 
        M5.Lcd.setTextColor(C_CYAN, C_BLACK);
        M5.Lcd.setTextSize(2);
        M5.Lcd.println(sharedState.artistName);
        
        // Album Name
        yPos = M5.Lcd.getCursorY() + 5;
        if (yPos > 150) yPos = 150;
        M5.Lcd.setCursor(10, yPos); 
        M5.Lcd.setTextColor(C_GREY, C_BLACK);
        M5.Lcd.setTextSize(2);
        M5.Lcd.println(sharedState.albumName);
        
        M5.Lcd.setTextWrap(false); 
    }
    
<<<<<<< HEAD
    // Progress Bar (Full width above status bar)
    // Y=276, Height=4
    int barWidth = map(sharedState.progressMS, 0, sharedState.durationMS, 0, 480);
    
    // Anti-Flicker Logic (Only draw if width changed)
    if (barWidth != lastBarWidth) {
        lastBarWidth = barWidth;
        // Draw Green part (Active)
        tft.fillRect(0, 276, barWidth, 4, C_GREEN);
        // Draw Grey part (Remaining)
        if (barWidth < 480) {
             tft.fillRect(barWidth, 276, 480 - barWidth, 4, C_GREY);
        }
    }
    
    // --- STATUS BAR (Y=280 to 320) ---
    bool deviceChanged = (strcmp(sharedState.deviceName, lastDeviceName) != 0);
    bool volumeChanged = (sharedState.volumePercent != lastVolume);
    bool playStateChanged = (sharedState.isPlaying != lastIsPlaying);

    // Only redraw status bar background if track changed to clean up
    if (trackChanged) tft.fillRect(0, 280, 480, 40, C_BLACK);

    // 1. Time (Always update)
    tft.setTextSize(2);
    tft.setCursor(10, 290);
    tft.setTextColor(C_WHITE, C_BLACK);
    int curMin = sharedState.progressMS / 60000;
    int curSec = (sharedState.progressMS / 1000) % 60;
    int totMin = sharedState.durationMS / 60000;
    int totSec = (sharedState.durationMS / 1000) % 60;
    tft.printf("%02d:%02d / %02d:%02d", curMin, curSec, totMin, totSec);

    // 2. Play/Pause Icon (Center) - Only if state changed
    if (playStateChanged || trackChanged) {
        lastIsPlaying = sharedState.isPlaying;
        // Clear icon area first
        tft.fillRect(220, 280, 40, 40, C_BLACK);

        if(sharedState.isPlaying) {
            // Playing -> Show Triangle (State)
            tft.fillTriangle(230, 288, 230, 304, 245, 296, C_GREEN);
        } else {
            // Paused -> Show Bars (State)
             tft.fillRect(230, 288, 5, 16, C_WHITE);
             tft.fillRect(240, 288, 5, 16, C_WHITE);
        }
    }

    // 3. Device/Vol (Right) - Only if value changed
    if (deviceChanged || volumeChanged || trackChanged) {
        // Update trackers
        strlcpy(lastDeviceName, sharedState.deviceName, sizeof(lastDeviceName));
        lastVolume = sharedState.volumePercent;

        // Clear right area
        tft.fillRect(280, 280, 200, 40, C_BLACK);
        
        // Viewport for Device Name (300, 290) Width 170
        tft.setViewport(300, 290, 170, 30);
        tft.setCursor(0, 5); // Relative to viewport
        tft.setTextSize(1); // Small Font for Device Info
        tft.setTextColor(C_WHITE, C_BLACK);
        tft.print(sharedState.deviceName);
        tft.print(" [");
        tft.print(sharedState.volumePercent);
        tft.print("%]");
        tft.resetViewport();
        tft.setTextSize(2); // Restore standard size
    }

#else
    // --- TEXT LAYOUT ---
    // Same logic applies
    if (trackChanged) {
        tft.fillRect(0, 0, 480, 200, C_BLACK); 
        strlcpy(lastTrackName, sharedState.trackName, sizeof(lastTrackName));
        
        tft.setTextWrap(true);

        // Track Title (Size 3)
        tft.setViewport(0, 0, 480, 90);
        tft.setCursor(20, 20);
        tft.setTextColor(C_WHITE, C_BLACK);
        tft.setTextSize(3); 
        tft.println(sharedState.trackName);
        tft.resetViewport();
        
        // Artist Name (Size 2)
        tft.setViewport(0, 90, 480, 70);
        tft.setCursor(20, 10); 
        tft.setTextColor(C_CYAN, C_BLACK);
        tft.setTextSize(2);
        tft.println(sharedState.artistName);
        tft.resetViewport();
        
        // Album Name (Size 2)
        tft.setViewport(0, 160, 480, 40);
        tft.setCursor(20, 0); 
        tft.setTextColor(C_WHITE, C_BLACK);
        tft.setTextSize(2);
        tft.println(sharedState.albumName);
        tft.resetViewport();
        
        tft.setTextWrap(false); 
    }
    
    // Progress Bar
=======
    // Progress Bar (Y=190, Height=6)
>>>>>>> 5f475f5 (m5 port from original code)
    if (sharedState.durationMS > 0) {
        int barWidth = map(sharedState.progressMS, 0, sharedState.durationMS, 0, 320);
        
<<<<<<< HEAD
        // Anti-Flicker for Text Layout
=======
>>>>>>> 5f475f5 (m5 port from original code)
        if (barWidth != lastBarWidth) {
            lastBarWidth = barWidth;
            M5.Lcd.fillRect(0, 190, barWidth, 6, C_GREEN); 
            if (barWidth < 320) {
                M5.Lcd.fillRect(barWidth, 190, 320 - barWidth, 6, C_GREY); 
            }
        }
    }
    
    // Status Bar
    M5.Lcd.setTextSize(2);
    M5.Lcd.setCursor(5, 205);
    M5.Lcd.setTextColor(C_WHITE, C_BLACK);
    int curMin = sharedState.progressMS / 60000;
    int curSec = (sharedState.progressMS / 1000) % 60;
    M5.Lcd.printf("%02d:%02d", curMin, curSec);

    bool playStateChanged = (sharedState.isPlaying != lastIsPlaying);
    
    // Play/Pause Icon
    if (playStateChanged || trackChanged) {
        lastIsPlaying = sharedState.isPlaying;
        
        M5.Lcd.fillRect(140, 200, 40, 30, C_BLACK);
        if(sharedState.isPlaying) {
             M5.Lcd.fillTriangle(150, 205, 150, 225, 170, 215, C_GREEN);
        } else {
             M5.Lcd.fillRect(150, 205, 6, 20, C_WHITE);
             M5.Lcd.fillRect(164, 205, 6, 20, C_WHITE);
        }
    }
    
    // Volume / Device
    if (strcmp(sharedState.deviceName, lastDeviceName) != 0 || sharedState.volumePercent != lastVolume || trackChanged) {
        strlcpy(lastDeviceName, sharedState.deviceName, sizeof(lastDeviceName));
        lastVolume = sharedState.volumePercent;
        
        M5.Lcd.fillRect(200, 200, 120, 30, C_BLACK); 
        
<<<<<<< HEAD
        // Viewport for Device (Text Layout)
        tft.setViewport(20, 270, 360, 20);
        tft.setCursor(0, 5); 
        tft.setTextSize(1);
        tft.setTextColor(C_WHITE, C_BLACK);
        tft.print(sharedState.deviceName);
        tft.print(" [Vol ");
        tft.print(sharedState.volumePercent);
        tft.print("%]");
        tft.resetViewport();
        tft.setTextSize(2);
=======
        M5.Lcd.setCursor(260, 205); 
        M5.Lcd.setTextSize(2);
        M5.Lcd.setTextColor(C_WHITE, C_BLACK);
        M5.Lcd.print(sharedState.volumePercent);
        M5.Lcd.print("%");
>>>>>>> 5f475f5 (m5 port from original code)
    }
}

// --- FIX: Updated WakeUp to handle redraw and force refresh ---
bool wakeUp() {
    lastActivityTime = millis();
    if (isSleeping) {
        isSleeping = false;
        M5.Lcd.setBrightness(255);
        clearScreen();
        
<<<<<<< HEAD
        // 1. Force the Main Loop to redraw current memory (Text AND Art)
        // This ensures the user sees something immediately from cache
=======
>>>>>>> 5f475f5 (m5 port from original code)
        if (xSemaphoreTake(dataMutex, 10) == pdTRUE) {
            newDataAvailable = true; 
            xSemaphoreGive(dataMutex);
        }
<<<<<<< HEAD

        // 2. Force the Background Task to fetch new data immediately
        triggerRefresh = true;

        Serial.println("WakeUp: Requesting immediate update...");
=======
        triggerRefresh = true;
>>>>>>> 5f475f5 (m5 port from original code)
        return true; 
    }
    return false; 
}

void gen_random_hex(char* buffer, int numBytes) {
  uint8_t rawBytes[numBytes];
  esp_fill_random(rawBytes, numBytes); 
  for (int i = 0; i < numBytes; i++) {
    sprintf(buffer + (i * 2), "%02x", rawBytes[i]);
  }
  buffer[numBytes * 2] = '\0';
}

// ============================================================
// === BUTTON CALLBACKS ===
// ============================================================
void onPrevClick(Button2& btn) { if (!wakeUp()) { Serial.println("BTN: PREV"); triggerPrev = true; } }
void onNextClick(Button2& btn) { if (!wakeUp()) { Serial.println("BTN: NEXT"); triggerNext = true; } }
void onPlayClick(Button2& btn) { 
    if (!wakeUp()) {
        if (!isSavingTrack) {
            Serial.println("BTN: PLAY");
            triggerPlay = true;
            if (xSemaphoreTake(dataMutex, 10) == pdTRUE) {
                sharedState.isPlaying = !sharedState.isPlaying;
                newDataAvailable = true;
                xSemaphoreGive(dataMutex);
            }
        }
        isSavingTrack = false; 
    }
}

// ============================================================
// === API IMPLEMENTATION ===
// ============================================================

boolean refreshAccessToken(char *targetBuffer, const char* baseurl) {
    WiFiClientSecure client;
    client.setInsecure(); 
    client.setHandshakeTimeout(30); 
    HTTPClient http;
    JsonDocument jsonDoc;
    strlcpy(urlbuffer, authurl, sizeof(urlbuffer));
    strlcat(urlbuffer, "refresh?deviceId=", sizeof(urlbuffer));
    strlcat(urlbuffer, deviceId, sizeof(urlbuffer)); 
    strlcat(urlbuffer, "&authKey=", sizeof(urlbuffer)); 
    strlcat(urlbuffer, AUTHKEY, sizeof(urlbuffer)); 
    
    Serial.printf("Polling Device ID: %s\n", deviceId);

    if (!http.begin(client, urlbuffer)) return false;
    
    int httpResponseCode = http.GET();
    boolean result = false;
    if (httpResponseCode == 200) {   
        DeserializationError error = deserializeJson(jsonDoc, http.getStream());
        if (!error) {
             const char *newToken = jsonDoc["access_token"];
             if (newToken) {
                strlcpy(targetBuffer, newToken, 512); 
                result = true;
             }
        }
    }
    http.end();
    return result;
}

boolean getSpotifyData() {
    if (WiFi.status() != WL_CONNECTED) return false;
    WiFiClientSecure client;
    client.setInsecure();
    client.setHandshakeTimeout(30);
    HTTPClient http;
    http.useHTTP10(true);

    if (!http.begin(client, SPOT_PLAYER)) return false;
    
    char auth[512];
    snprintf(auth, sizeof(auth), "Bearer %s", accesstoken);
    http.addHeader("Authorization", auth);

    int httpCode = http.GET();
    
    if (httpCode == 200) {
        Stream& responseStream = http.getStream();
        JsonDocument filter;
        filter["device"]["name"] = true;
        filter["device"]["id"] = true;
        filter["device"]["volume_percent"] = true;
        filter["is_playing"] = true;
        filter["progress_ms"] = true;
        filter["item"]["name"] = true;
        filter["item"]["album"]["name"] = true;
        filter["item"]["id"] = true;
        filter["item"]["artists"][0]["name"] = true;
        filter["item"]["duration_ms"] = true;

        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, responseStream, DeserializationOption::Filter(filter));

        if (!error) {
            const char* spDevId = doc["device"]["id"];
            if (spDevId && strlen(spDevId) > 0) {
                 if (strcmp(spDevId, g_lastSpotifyDeviceID) != 0) {
                      strlcpy(g_lastSpotifyDeviceID, spDevId, sizeof(g_lastSpotifyDeviceID));
                      prefs.putString("savedDevId", g_lastSpotifyDeviceID);
                 }
            }

            if (xSemaphoreTake(dataMutex, 100) == pdTRUE) {
                const char* tName = doc["item"]["name"];
                const char* aName = doc["item"]["artists"][0]["name"];
                const char* alName = doc["item"]["album"]["name"];
                const char* dName = doc["device"]["name"];
                const char* tId = doc["item"]["id"];
                
                if (tName) strlcpy(sharedState.trackName, tName, 64);
                if (aName) strlcpy(sharedState.artistName, aName, 64);
                if (alName) strlcpy(sharedState.albumName, alName, 64);
                if (dName) strlcpy(sharedState.deviceName, dName, 64);
                if (tId) strlcpy(sharedState.trackID, tId, 64);

                sharedState.progressMS = doc["progress_ms"];
                sharedState.durationMS = doc["item"]["duration_ms"];
                sharedState.isPlaying = doc["is_playing"];
                sharedState.volumePercent = doc["device"]["volume_percent"];
                
                newDataAvailable = true;
                xSemaphoreGive(dataMutex);
            }
            http.end();
            return true;
        }
    } else if (httpCode == 204) {
        if (xSemaphoreTake(dataMutex, 100) == pdTRUE) {
            strlcpy(sharedState.trackName, "No Active Device", 64);
            strlcpy(sharedState.artistName, "Tap Play to Wake", 64);
            sharedState.isPlaying = false;
            newDataAvailable = true;
            xSemaphoreGive(dataMutex);
        }
    } else if (httpCode == 401) {
        refreshAccessToken(accesstoken, authurl);
    }
    http.end();
    return false;
}

void setSpotifyVolume(int percent) {
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    char url[128];
    snprintf(url, sizeof(url), "%s?volume_percent=%d", SPOT_VOLUME, percent);
    http.begin(client, url);
    char auth[512];
    snprintf(auth, sizeof(auth), "Bearer %s", accesstoken);
    http.addHeader("Authorization", auth);
    http.addHeader("Content-Length", "0");
    int code = http.PUT("");
    if (code == 401) refreshAccessToken(accesstoken, authurl);
    http.end();
}

void sendSpotifyCommand(const char* method, const char* endpoint) {
    if (WiFi.status() != WL_CONNECTED) return;
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    
    // --- FIX: NO STRING OBJECTS ---
    char requestUrl[512];
    strlcpy(requestUrl, endpoint, sizeof(requestUrl));

    http.begin(client, requestUrl);
    char auth[512];
    snprintf(auth, sizeof(auth), "Bearer %s", accesstoken);
    http.addHeader("Authorization", auth);
    http.addHeader("Content-Length", "0");
    
    int httpCode = 0;
    if (strcmp(method, "POST") == 0) httpCode = http.POST("");
    else if (strcmp(method, "PUT") == 0) httpCode = http.PUT("");

    if (httpCode == 401) {
        if (refreshAccessToken(accesstoken, authurl)) {
            http.end(); 
            // Re-init with new token
            http.begin(client, requestUrl);
            snprintf(auth, sizeof(auth), "Bearer %s", accesstoken);
            http.addHeader("Authorization", auth);
            http.addHeader("Content-Length", "0");
            if (strcmp(method, "POST") == 0) httpCode = http.POST("");
            else if (strcmp(method, "PUT") == 0) httpCode = http.PUT("");
        }
    } else if ((httpCode == 404 || httpCode == 403) && strlen(g_lastSpotifyDeviceID) > 0) {
        // Retry with Device ID appended
        if (strchr(requestUrl, '?') == NULL) strlcat(requestUrl, "?device_id=", sizeof(requestUrl));
        else strlcat(requestUrl, "&device_id=", sizeof(requestUrl));
        strlcat(requestUrl, g_lastSpotifyDeviceID, sizeof(requestUrl));
        
        http.end();
        http.begin(client, requestUrl);
        snprintf(auth, sizeof(auth), "Bearer %s", accesstoken);
        http.addHeader("Authorization", auth);
        http.addHeader("Content-Length", "0");
        if (strcmp(method, "POST") == 0) httpCode = http.POST("");
        else if (strcmp(method, "PUT") == 0) httpCode = http.PUT("");
    }
    http.end();
}

void saveToLiked() {
    char tid[64];
    if (xSemaphoreTake(dataMutex, 100) == pdTRUE) {
        strlcpy(tid, sharedState.trackID, 64);
        xSemaphoreGive(dataMutex);
    }
    
    if (strlen(tid) < 5) return; 

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    
    // --- FIX: NO STRING OBJECTS ---
    char url[512];
    snprintf(url, sizeof(url), "%s?ids=%s", SPOT_LIB, tid);
    
    http.begin(client, url);
    char auth[512];
    snprintf(auth, sizeof(auth), "Bearer %s", accesstoken);
    http.addHeader("Authorization", auth);
    http.addHeader("Content-Length", "0"); 
    
    int httpCode = http.PUT("");
    if (httpCode == 200) {
        Serial.println("Saved to Liked Songs!");
    } else {
        Serial.printf("Save Error: %d\n", httpCode);
        if (httpCode == 401) refreshAccessToken(accesstoken, authurl);
    }
    http.end();
}

// ============================================================
// === SYSTEM & TASKS ===
// ============================================================

void configModeCallback(WiFiManager *myWiFiManager) {
    Serial.println("Status: Entered Config Mode");
    // --- FIX: NO STRING OBJECTS ---
    char qrData[128];
    snprintf(qrData, sizeof(qrData), "WIFI:S:%s;T:nopass;;", myWiFiManager->getConfigPortalSSID().c_str());
    showQRCode(qrData, "Setup WiFi", "Scan to Connect");
}

void connect_to_wifi() {
    M5.Lcd.fillScreen(C_BLACK);
    M5.Lcd.setCursor(10, 100);
    M5.Lcd.setTextColor(C_WHITE, C_BLACK); 
    M5.Lcd.setTextSize(2);
    M5.Lcd.println("Connecting WiFi...");

    WiFiManager wm;
    wm.setAPCallback(configModeCallback);
    if (!wm.autoConnect(AP_NAME)) {
        ESP.restart();
        delay(1000);
    }
    
    M5.Lcd.fillScreen(C_BLACK);
    M5.Lcd.setCursor(10, 100);
    M5.Lcd.println("WiFi Connected!");
    delay(1000);
}

void spotifyTask(void * parameter) {
    Serial.println("Status: Spotify Task Started (Core 0)");
    unsigned long lastUpdate = 0;
    bool forceUpdate = true;

    for(;;) {
        // 1. Handle Commands
        if (triggerNext) {
            sendSpotifyCommand("POST", SPOT_NEXT);
            triggerNext = false; forceUpdate = true;
            vTaskDelay(200 / portTICK_PERIOD_MS);
        }
        if (triggerPrev) {
            long estimatedProgress = sharedState.progressMS;
            if (sharedState.isPlaying) estimatedProgress += (millis() - lastUpdate);

            if (estimatedProgress > 10000) { 
                char seekUrl[128];
                snprintf(seekUrl, sizeof(seekUrl), "%s?position_ms=0", SPOT_SEEK);
                sendSpotifyCommand("PUT", seekUrl);
            } else {
                sendSpotifyCommand("POST", SPOT_PREV);
            }
            triggerPrev = false; forceUpdate = true;
            vTaskDelay(200 / portTICK_PERIOD_MS);
        }
        if (triggerPlay) {
            if (sharedState.isPlaying) sendSpotifyCommand("PUT", SPOT_PAUSE);
            else sendSpotifyCommand("PUT", SPOT_PLAY);
            triggerPlay = false; forceUpdate = true;
            vTaskDelay(200 / portTICK_PERIOD_MS);
        }
        if (triggerVolumeChange != 0) {
            int newVol = sharedState.volumePercent + triggerVolumeChange;
            if (newVol > 100) newVol = 100;
            if (newVol < 0) newVol = 0;
            setSpotifyVolume(newVol);
            triggerVolumeChange = 0;
        }
        if (triggerLike) {
            saveToLiked();
            triggerLike = false;
            vTaskDelay(500 / portTICK_PERIOD_MS);
        }

<<<<<<< HEAD
        // --- FIX: Check for Wake Up Trigger ---
=======
>>>>>>> 5f475f5 (m5 port from original code)
        if (triggerRefresh) {
            forceUpdate = true;
            triggerRefresh = false;
        }

        // 2. Poll Data
        unsigned long now = millis();
<<<<<<< HEAD
        // --- FIX: Only poll if forced (waking up) OR (not sleeping AND time has passed) ---
        // This stops polling while sleeping, but allows immediate update on wake
        if (forceUpdate || (!isSleeping && (now - lastUpdate > SPOTIFY_REFRESH_RATE_MS))) {
            // DEBUG: Log before call
            // Serial.println("DEBUG: Updating Data..."); 
            if (getSpotifyData()) {
                newDataAvailable = true;
                // Serial.println("DEBUG: Data Updated OK");
            } else {
                // Serial.println("DEBUG: Data Update Failed");
=======
        if (forceUpdate || (!isSleeping && (now - lastUpdate > SPOTIFY_REFRESH_RATE_MS))) {
            if (getSpotifyData()) {
                newDataAvailable = true;
>>>>>>> 5f475f5 (m5 port from original code)
            }
            lastUpdate = now;
            forceUpdate = false;
        }
        vTaskDelay(200 / portTICK_PERIOD_MS);
    }
}

// --- MAIN SETUP ---
void setup() {
    // M5Stack Initialization
    M5.begin();
    M5.Power.begin();
    M5.Speaker.mute(); 
    
    Serial.begin(115200);
    setCpuFrequencyMhz(240);

    M5.Lcd.fillScreen(C_BLACK);
    M5.Lcd.setCursor(10, 50);
    M5.Lcd.setTextColor(C_WHITE, C_BLACK);
    M5.Lcd.setTextSize(3);
    M5.Lcd.println("M5 Spotify");
    delay(500); 
    
    dataMutex = xSemaphoreCreateMutex();

    // Setup Buttons (Mapped to M5 Internal Pins)
    btnPrev.begin(PIN_PREV); btnPrev.setTapHandler(onPrevClick); btnPrev.setLongClickTime(500); 
    btnPlay.begin(PIN_PLAY); btnPlay.setTapHandler(onPlayClick); btnPlay.setLongClickTime(1000); 
    btnNext.begin(PIN_NEXT); btnNext.setTapHandler(onNextClick); btnNext.setLongClickTime(500);

    // Connect WiFi
    connect_to_wifi();
    WiFi.setSleep(false); 

    prefs.begin("spothing", false);

    if (prefs.isKey("savedDevId")) {
        // Avoid String object: Read directly into buffer if possible, 
        // but Preferences API returns String. We convert immediately.
        String s = prefs.getString("savedDevId");
        strlcpy(g_lastSpotifyDeviceID, s.c_str(), sizeof(g_lastSpotifyDeviceID));
    }

    if (!prefs.isKey("deviceId")) {
        gen_random_hex(deviceId, 16); 
        prefs.putString("deviceId", deviceId);
    } else {
        String s = prefs.getString("deviceId");
        strlcpy(deviceId, s.c_str(), sizeof(deviceId));
    }

    // Login Flow
    if (!prefs.getBool("loggedin", false)) {
<<<<<<< HEAD
        Serial.println("Status: Starting Login Flow");
        
=======
>>>>>>> 5f475f5 (m5 port from original code)
        char url[512];
        strcpy(url, authurl);
        strcat(url, "login?deviceId=");
        strcat(url, deviceId);
        
        showQRCode(url, "Scan to Login:", "Waiting for token...");
        
        int counter = 0;
        while (!refreshAccessToken(accesstoken, authurl)) {
            delay(5000);
            char footer[32];
            snprintf(footer, sizeof(footer), "Polling %d", counter++);
            showQRCode(url, "Scan to Login:", footer);
        }
        prefs.putBool("loggedin", true);
        clearScreen();
    } else {
        Serial.println("Status: Refreshing Token...");
        if (!refreshAccessToken(accesstoken, authurl)) {
             Serial.println("Status: Refresh Failed, requiring login.");
             prefs.putBool("loggedin", false);
             ESP.restart();
        }
    }

    // Start Background Task
    xTaskCreatePinnedToCore(spotifyTask, "SpotifyTask", 16384, NULL, 1, &spotifyTaskHandle, 0);
    
    lastActivityTime = millis();
}

// --- MAIN LOOP ---
void loop() {
    // IMPORTANT: Do NOT call M5.update() here.
    // It would conflict with Button2 reading the same pins.
    btnPrev.loop();
    btnPlay.loop();
    btnNext.loop();

    unsigned long now = millis();

<<<<<<< HEAD
    // 1. Sleep Logic
    // --- FIX: Reset sleep timer continuously while music is playing ---
    // This prevents sleep if you listen for > 5 mins without pressing buttons.
    // It also ensures that when you pause, the timer starts from that moment.
=======
    // Sleep Logic
>>>>>>> 5f475f5 (m5 port from original code)
    if (sharedState.isPlaying) {
        lastActivityTime = now;
    }

<<<<<<< HEAD
    // Standard Sleep Check
=======
>>>>>>> 5f475f5 (m5 port from original code)
    if (!isSleeping && (now - lastActivityTime > SLEEP_TIMEOUT_MS)) {
        isSleeping = true;
        M5.Lcd.setBrightness(0); 
        Serial.println("Entering Sleep Mode...");
    }

    // Reset/Logout Combo
    if (btnPrev.isPressed() && btnNext.isPressed()) {
        wakeUp();
        if (!isResetting) {
            resetComboStartTime = now;
            isResetting = true;
            lastResetCountdown = -1;
        } else {
            unsigned long heldTime = now - resetComboStartTime;
            int currentCountdown = (int)((20000 - heldTime)/1000);
            
            if (currentCountdown != lastResetCountdown) {
                lastResetCountdown = currentCountdown;
                
                if (heldTime > 2000 && heldTime < 10000) {
                    char buf[32];
                    snprintf(buf, sizeof(buf), "LOGOUT: %lu", (10000 - heldTime)/1000);
                    showPopup(buf, C_ORANGE);
                }
                else if (heldTime >= 10000 && heldTime < 20000) {
                    char buf[32];
                    snprintf(buf, sizeof(buf), "RESET: %lu", (20000 - heldTime)/1000);
                    showPopup(buf, C_RED); 
                }
                else if (heldTime >= 20000) {
                    showPopup("FACTORY RESET!", C_RED);
                    prefs.clear(); 
                    WiFiManager wm;
                    wm.resetSettings();
                    delay(2000);
                    ESP.restart();
                }
            }
        }
        return; 
    } else {
        if (isResetting) {
             unsigned long totalHold = now - resetComboStartTime;
             if (totalHold >= 10000 && totalHold < 20000) {
                showPopup("LOGGING OUT...", C_ORANGE);
                prefs.putBool("loggedin", false);
                delay(2000);
                ESP.restart();
             } else {
                 clearScreen(); 
                 if (xSemaphoreTake(dataMutex, 10) == pdTRUE) {
                    newDataAvailable = true;
                    xSemaphoreGive(dataMutex);
                 }
             }
        }
        isResetting = false;
    }

    // Like Track (Long Press Play)
    if (!isResetting && btnPlay.isPressed() && !btnPrev.isPressed() && !btnNext.isPressed()) {
        if (playPressTime == 0) playPressTime = now;
        
        if (!isSavingTrack && (now - playPressTime > 3000)) {
            isSavingTrack = true; 
            wakeUp();
            showPopup("SAVED TO LIKED", C_MAGENTA);
            showFeedbackMessage = true;
            feedbackMessageClearTime = now + 3000;
            triggerLike = true; 
        }
    } else {
        playPressTime = 0;
    }
    
    // Clear Feedback Message
    if (showFeedbackMessage && now > feedbackMessageClearTime) {
        showFeedbackMessage = false;
        clearScreen();
        if (xSemaphoreTake(dataMutex, 10) == pdTRUE) {
            newDataAvailable = true;
            xSemaphoreGive(dataMutex);
        }
    }

    // Volume Control
    if (!isResetting && !btnPlay.isPressed()) {
        // NEXT (Vol Up)
        if (btnNext.isPressed()) {
            if (nextPressTime == 0) nextPressTime = now;
            if (now - nextPressTime > 800) {
                if (now - lastVolRepeat > 500) {
                    triggerVolumeChange = 10;
                    lastVolRepeat = now;
                    wakeUp(); 
                }
            }
        } else { nextPressTime = 0; }

        // PREV (Vol Down)
        if (btnPrev.isPressed()) {
            if (prevPressTime == 0) prevPressTime = now;
            if (now - prevPressTime > 800) {
                if (now - lastVolRepeat > 500) {
                    triggerVolumeChange = -10;
                    lastVolRepeat = now;
                    wakeUp();
                }
            }
        } else { prevPressTime = 0; }
    }

    // Update Display
    if (xSemaphoreTake(dataMutex, 0) == pdTRUE) {
        if (newDataAvailable) {
            updateDisplay();
            newDataAvailable = false;
        }
        xSemaphoreGive(dataMutex);
    }
}
}
