/*  Smart Table Tennis Bat – Nano 33 BLE Sense Rev2
    ------------------------------------------------
    - Edge Impulse inference for BH / FH / Smash
    - Accel gating + confidence gating
    - Smash via peak g threshold
    - OLED UI for live BH / FH / smash / total
    - BLE characteristic for Web Bluetooth dashboard
    - CSV print over Serial (stroke events)
    - IDLE AUTO-RESET + REMOTE RESET via BLE ("RESET")
    - EI LIVE SAMPLING MODE ON/OFF via Serial command:
        STREAM1 / STREAM0
*/

#include <Wire.h>
#include <Arduino_BMI270_BMM150.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ArduinoBLE.h>
#include <Table_Tennis_inferencing.h>

/************** OLED **************/
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 32
#define OLED_RESET    -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

/************** Sampling config **************/
#define SAMPLE_INTERVAL_MS 20  // 50Hz
#define WINDOW_SIZE   EI_CLASSIFIER_DSP_INPUT_FRAME_SIZE
#define AXIS_COUNT    EI_CLASSIFIER_RAW_SAMPLES_PER_FRAME
#define WINDOW_SAMPLES (WINDOW_SIZE / AXIS_COUNT)
#define HOP_SAMPLES   ((WINDOW_SAMPLES + 1) / 2)

/************** Thresholds **************/
// Reject tiny movements
static const float ACCEL_THRESH_G = 1.3f;
// Smash thresholds
static const float BH_SMASH_G     = 2.7f;
static const float FH_SMASH_G     = 2.5f;
// Min classifier confidence
static const float CONF_THRESH    = 0.60f;
// Idle label name
static const char IDLE_LABEL[] = "idle";

/************** Buffers **************/
static float window_buf[WINDOW_SIZE];
static float inference_buf[WINDOW_SIZE];
static size_t current_samples = 0;
static float  current_window_peak_g = 0.0f;
static unsigned long last_sample_ms = 0;

/************** IMU values **************/
float ax, ay, az;
float gx, gy, gz;

/************** Stroke counters **************/
static uint32_t countBH   = 0;
static uint32_t countFH   = 0;
static uint32_t countBHSm = 0;
static uint32_t countFHSm = 0;
static int last_direction = -1;

/************** UI Last stroke display **************/
static int last_stroke_type = -1;
// -1 none, 0 BH, 1 FH, 2 BHSm, 3 FHSm

/************** Latching & stability **************/
static bool  stroke_latched = false;
static int   last_raw_label_ix = -1;
static int   stable_counter = 0;
static const int STABILITY_COUNT = 2;

/************** CSV **************/
static bool csv_header_printed = false;

/************** OLED timing **************/
static unsigned long last_oled_ms = 0;
static const unsigned long OLED_REFRESH_MS = 300;

/************** BLE (Web Bluetooth safe UUIDs) **************/
BLEService ttService("00001234-0000-1000-8000-00805f9b34fb");

// NOTE: now includes write flags so browser can send commands (RESET)
BLECharacteristic statsChar(
  "00001235-0000-1000-8000-00805f9b34fb",
  BLERead | BLENotify | BLEWrite | BLEWriteWithoutResponse,
  64
);

static unsigned long last_ble_ms = 0;
static const unsigned long BLE_UPDATE_MS = 250;

/************** Idle auto-reset **************/
static unsigned long lastActivityMs = 0;
static const unsigned long IDLE_RESET_MS = 30000UL; // 30 seconds

/************** EI live sampling (Serial streaming) **************/
// STREAM1 -> ON, STREAM0 -> OFF
static bool EI_STREAM_MODE = false;
static bool EI_STREAM_HEADER_PRINTED = false;
// Buffer untuk command serial
static char cmdBuf[32];
static uint8_t cmdPos = 0;

/************** Forward declarations **************/
void sample_and_fill_window();
void process_window_if_ready();
void run_inference(float *data);
bool is_idle_label(const char *label);
void update_oled();
void log_csv_header();
void log_csv_row(const char *strokeType, const char *eiLabel, float score);
void update_ble_stats();
void resetCounters();
void handleBleCommand();
void handleSerialCommand();
void printHelp();

/***************************************************
 * SETUP
 ***************************************************/
void setup() {
  Serial.begin(115200);
  delay(200);

  // OLED init
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    for (;;) {}
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("TT Bat Init...");
  display.display();

  // IMU
  if (!IMU.begin()) {
    display.clearDisplay();
    display.setCursor(0, 0);
    display.println("IMU FAIL");
    display.display();
    for (;;) {}
  }

  // BLE init
  if (!BLE.begin()) {
    display.clearDisplay();
    display.setCursor(0, 0);
    display.println("BLE FAIL");
    display.display();
    for (;;) {}
  }
  BLE.setLocalName("SmartTTBat");
  BLE.setDeviceName("SmartTTBat");
  BLE.setAdvertisedService(ttService);
  ttService.addCharacteristic(statsChar);
  BLE.addService(ttService);

  const char *initStr = "BH=0,BHSm=0,FH=0,FHSm=0,Tot=0,Last=none";
  statsChar.writeValue((const unsigned char*)initStr, strlen(initStr));
  BLE.advertise();

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("BLE OK");
  display.println("Ready...");
  display.display();

  last_sample_ms  = millis();
  lastActivityMs  = millis();

  log_csv_header();

  Serial.println("Commands: HELP, STREAM1, STREAM0, RESET");
  Serial.print("AXIS_COUNT="); Serial.print(AXIS_COUNT);
  Serial.print(" WINDOW_SAMPLES="); Serial.println(WINDOW_SAMPLES);
}

/***************************************************
 * LOOP
 ***************************************************/
void loop() {
  BLE.poll();
  handleBleCommand();     // RESET from browser over BLE
  handleSerialCommand();  // STREAM1/STREAM0/RESET/HELP

  sample_and_fill_window();

  // Jika stream mode ON: hanya stream data raw, tak buat inference/UI/BLE stats
  if (EI_STREAM_MODE) {
    return;
  }

  process_window_if_ready();

  unsigned long now = millis();

  if (now - last_oled_ms >= OLED_REFRESH_MS) {
    last_oled_ms = now;
    update_oled();
  }
  if (now - last_ble_ms >= BLE_UPDATE_MS) {
    last_ble_ms = now;
    update_ble_stats();
  }

  // Idle auto-reset
  if ((now - lastActivityMs > IDLE_RESET_MS) &&
      (countBH || countFH || countBHSm || countFHSm)) {
    resetCounters();
    lastActivityMs = now;
    Serial.println("AUTO RESET (idle timeout)");
  }
}

/***************************************************
 * Handle Serial commands
 ***************************************************/
void handleSerialCommand() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;

    if (c == '\n') {
      cmdBuf[cmdPos] = '\0';
      cmdPos = 0;

      if (cmdBuf[0] == '\0') return;

      if (strcmp(cmdBuf, "HELP") == 0) {
        printHelp();
      }
      else if (strcmp(cmdBuf, "STREAM1") == 0) {
        EI_STREAM_MODE = true;
        EI_STREAM_HEADER_PRINTED = false;
        Serial.println("EI_STREAM_MODE = ON");
        Serial.println("NOTE: Close Serial Monitor before running forwarder.");
      }
      else if (strcmp(cmdBuf, "STREAM0") == 0) {
        EI_STREAM_MODE = false;
        Serial.println("EI_STREAM_MODE = OFF (normal inference)");
        log_csv_header();
      }
      else if (strcmp(cmdBuf, "RESET") == 0) {
        resetCounters();
        lastActivityMs = millis();
        Serial.println("LOCAL RESET");
      }
      else {
        Serial.print("Unknown cmd: ");
        Serial.println(cmdBuf);
        Serial.println("Type HELP");
      }
      return;
    }

    if (cmdPos < sizeof(cmdBuf) - 1) {
      cmdBuf[cmdPos++] = c;
    } else {
      // overflow, reset
      cmdPos = 0;
    }
  }
}

void printHelp() {
  Serial.println("=== Commands ===");
  Serial.println("HELP     - show this help");
  Serial.println("STREAM1  - enable raw sensor streaming for Edge Impulse");
  Serial.println("STREAM0  - disable streaming, back to inference+OLED+BLE");
  Serial.println("RESET    - reset counters locally");
  Serial.println("================");
}

/***************************************************
 * Handle BLE command from central (RESET)
 ***************************************************/
void handleBleCommand() {
  if (!BLE.connected()) return;
  if (!statsChar.written()) return;

  uint8_t buf[64];
  int len = statsChar.valueLength();
  if (len <= 0 || len >= (int)sizeof(buf)) return;

  statsChar.readValue(buf, len);
  buf[len] = '\0';
  const char *cmd = (const char*)buf;

  if (strcmp(cmd, "RESET") == 0) {
    resetCounters();
    lastActivityMs = millis();
    Serial.println("REMOTE RESET");
  }
}

/***************************************************
 * Sampling IMU @ 50Hz into sliding window
 ***************************************************/
void sample_and_fill_window() {
  unsigned long now = millis();
  if (now - last_sample_ms < SAMPLE_INTERVAL_MS) return;
  last_sample_ms += SAMPLE_INTERVAL_MS;

  bool haveA = IMU.accelerationAvailable();
  bool haveG = IMU.gyroscopeAvailable();

  if (haveA) { IMU.readAcceleration(ax, ay, az); }
  else { ax=ay=az=0; }

  if (AXIS_COUNT>=6 && haveG) { IMU.readGyroscope(gx, gy, gz); }
  else { gx=gy=gz=0; }

  // ===== EI LIVE SAMPLING: stream raw data every sample =====
  if (EI_STREAM_MODE) {
    if (!EI_STREAM_HEADER_PRINTED) {
      EI_STREAM_HEADER_PRINTED = true;
      if (AXIS_COUNT >= 6) Serial.println("ax,ay,az,gx,gy,gz");
      else Serial.println("ax,ay,az");
    }

    if (AXIS_COUNT >= 6) {
      Serial.print(ax); Serial.print(',');
      Serial.print(ay); Serial.print(',');
      Serial.print(az); Serial.print(',');
      Serial.print(gx); Serial.print(',');
      Serial.print(gy); Serial.print(',');
      Serial.println(gz);
    } else {
      Serial.print(ax); Serial.print(',');
      Serial.print(ay); Serial.print(',');
      Serial.println(az);
    }
    return; // keep Serial output clean during streaming
  }

  float amag = sqrt(ax*ax + ay*ay + az*az);
  if (amag > current_window_peak_g) current_window_peak_g = amag;

  if (current_samples < WINDOW_SAMPLES) {
    size_t base = current_samples * AXIS_COUNT;
    if (AXIS_COUNT>=1) window_buf[base+0] = ax;
    if (AXIS_COUNT>=2) window_buf[base+1] = ay;
    if (AXIS_COUNT>=3) window_buf[base+2] = az;
    if (AXIS_COUNT>=4) window_buf[base+3] = gx;
    if (AXIS_COUNT>=5) window_buf[base+4] = gy;
    if (AXIS_COUNT>=6) window_buf[base+5] = gz;
    current_samples++;
  }
}

/***************************************************
 * Sliding window + peak gating for inference
 ***************************************************/
void process_window_if_ready() {
  if (current_samples < WINDOW_SAMPLES) return;

  memcpy(inference_buf, window_buf, sizeof(float)*WINDOW_SIZE);

  if (current_window_peak_g >= ACCEL_THRESH_G)
    run_inference(inference_buf);
  else
    stroke_latched = false;

  size_t hop = HOP_SAMPLES * AXIS_COUNT;
  size_t keep = WINDOW_SIZE - hop;
  memmove(window_buf, window_buf+hop, keep*sizeof(float));
  memset(window_buf+keep, 0, hop*sizeof(float));
  current_samples = WINDOW_SAMPLES - HOP_SAMPLES;
  current_window_peak_g = 0;
}

/***************************************************
 * Edge Impulse inference + stroke classification
 ***************************************************/
void run_inference(float *data) {
  signal_t signal;
  if (numpy::signal_from_buffer(data, WINDOW_SIZE, &signal) != 0) return;

  ei_impulse_result_t result = {0};
  if (run_classifier(&signal, &result, false) != EI_IMPULSE_OK) return;

  int bix = -1;
  float bscore = 0;
  for (size_t i=0;i<EI_CLASSIFIER_LABEL_COUNT;i++){
    float s = result.classification[i].value;
    if (s>bscore){ bscore=s; bix=i; }
  }
  if (bix<0) { stroke_latched=false; return; }

  const char *lab = result.classification[bix].label;
  if (is_idle_label(lab)) {
    stroke_latched=false;
    return;
  }

  // Label stability (2 windows same label)
  if (last_raw_label_ix != bix) {
    last_raw_label_ix = bix;
    stable_counter = 1;
    return;
  } else {
    stable_counter++;
    if (stable_counter < STABILITY_COUNT) return;
  }

  if (bscore < CONF_THRESH) return;

  if (!stroke_latched) {
    stroke_latched = true;
    bool isBH = strcmp(lab,"backhand")==0;
    bool isFH = strcmp(lab,"forehand")==0;
    bool isSm = strcmp(lab,"smash")==0;
    bool bhStrong = current_window_peak_g >= BH_SMASH_G;
    bool fhStrong = current_window_peak_g >= FH_SMASH_G;

    const char *stype = "none";

    if (isBH) {
      last_direction = 0;
      if (bhStrong){ countBHSm++; last_stroke_type=2; stype="BHSm"; }
      else { countBH++; last_stroke_type=0; stype="BH"; }
    }
    else if (isFH) {
      last_direction = 1;
      if (fhStrong){ countFHSm++; last_stroke_type=3; stype="FHSm"; }
      else { countFH++; last_stroke_type=1; stype="FH"; }
    }
    else if (isSm) {
      if (last_direction==0){ countBHSm++; last_stroke_type=2; stype="BHSm"; }
      else if (last_direction==1){ countFHSm++; last_stroke_type=3; stype="FHSm"; }
    }

    lastActivityMs = millis();          // mark activity
    log_csv_row(stype, lab, bscore);    // log stroke
  }
}

bool is_idle_label(const char *l){ return strcmp(l,IDLE_LABEL)==0; }

/***************************************************
 * Reset counters & state (idle + remote)
 ***************************************************/
void resetCounters() {
  countBH   = 0;
  countFH   = 0;
  countBHSm = 0;
  countFHSm = 0;

  last_direction    = -1;
  last_stroke_type  = -1;
  stroke_latched    = false;
  last_raw_label_ix = -1;
  stable_counter    = 0;
  current_window_peak_g = 0;

  memset(window_buf,    0, sizeof(window_buf));
  memset(inference_buf, 0, sizeof(inference_buf));
  current_samples = 0;
}

/***************************************************
 * OLED display
 ***************************************************/
void update_oled() {
  uint32_t tot = countBH+countFH+countBHSm+countFHSm;
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  display.setCursor(0,0);
  display.print("BH:"); display.print(countBH);
  display.print(" BHSm:"); display.print(countBHSm);

  display.setCursor(0,8);
  display.print("FH:"); display.print(countFH);
  display.print(" FHSm:"); display.print(countFHSm);

  display.setCursor(0,16);
  display.print("Last:");
  if      (last_stroke_type==0) display.print("BH");
  else if (last_stroke_type==1) display.print("FH");
  else if (last_stroke_type==2) display.print("BHSm");
  else if (last_stroke_type==3) display.print("FHSm");
  else display.print("none");

  display.setCursor(0,24);
  display.print("Tot:"); display.print(tot);

  display.display();
}

/***************************************************
 * CSV Logging (stroke events)
 ***************************************************/
void log_csv_header() {
  if (!csv_header_printed) {
    csv_header_printed=true;
    Serial.println("time_ms,BH,BHSm,FH,FHSm,Last,peak_g,ei_label,conf");
  }
}

void log_csv_row(const char *stype, const char *lab, float sc) {
  unsigned long t=millis();
  Serial.print(t);Serial.print(",");
  Serial.print(countBH);Serial.print(",");
  Serial.print(countBHSm);Serial.print(",");
  Serial.print(countFH);Serial.print(",");
  Serial.print(countFHSm);Serial.print(",");
  Serial.print(stype);Serial.print(",");
  Serial.print(current_window_peak_g,3);Serial.print(",");
  Serial.print(lab);Serial.print(",");
  Serial.println(sc,3);
}

/***************************************************
 * BLE stats update to Web Dashboard
 ***************************************************/
void update_ble_stats() {
  if (!BLE.connected()) return;

  const char *ls="none";
  if (last_stroke_type==0) ls="BH";
  else if (last_stroke_type==1) ls="FH";
  else if (last_stroke_type==2) ls="BHSm";
  else if (last_stroke_type==3) ls="FHSm";

  uint32_t tot=countBH+countFH+countBHSm+countFHSm;
  char buf[64];
  snprintf(buf,sizeof(buf),
    "BH=%lu,BHSm=%lu,FH=%lu,FHSm=%lu,Tot=%lu,Last=%s",
    (unsigned long)countBH,
    (unsigned long)countBHSm,
    (unsigned long)countFH,
    (unsigned long)countFHSm,
    (unsigned long)tot,
    ls
  );
  statsChar.writeValue((const unsigned char*)buf, strlen(buf));
}
