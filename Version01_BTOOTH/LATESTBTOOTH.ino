/*
  Smart Table Tennis Bat - Nano 33 BLE Sense Rev2
  ------------------------------------------------
  EI labels: backhand, forehand, idle, smash

  Counters shown on OLED:
    BH   = backhand
    FH   = forehand
    BHSm = backhand smash
    FHSm = forehand smash

  Features:
    - Higher accel gate so small motion is ignored
    - Label stability: needs 2 same labels in a row before counting
    - Smash detection:
        * Normal BH/FH based on EI label
        * If peak g is high (>= BH_SMASH_G / FH_SMASH_G),
          that stroke is counted as smash (BHSm / FHSm).
        * If EI explicitly says "smash", we also count smash
          using last_direction (BH or FH).
    - "Last:" on OLED shows the last counted stroke type:
        BH, FH, BHSm, FHSm, or none.
    - BLE live analytics:
        BH=..,BHSm=..,FH=..,FHSm=..,Tot=..,Last=..
    - CSV logging over Serial
*/

#include <Wire.h>
#include <Arduino_BMI270_BMM150.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ArduinoBLE.h>
#include <Table_Tennis_inferencing.h>

// OLED
#define SCREEN_WIDTH  128
#define SCREEN_HEIGHT 32
#define OLED_RESET    -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// Sampling / window
#define SAMPLE_INTERVAL_MS 20   // 50 Hz

#define WINDOW_SIZE    EI_CLASSIFIER_DSP_INPUT_FRAME_SIZE
#define AXIS_COUNT     EI_CLASSIFIER_RAW_SAMPLES_PER_FRAME
#define WINDOW_SAMPLES (WINDOW_SIZE / AXIS_COUNT)
#define HOP_SAMPLES    ((WINDOW_SAMPLES + 1) / 2)

// Thresholds
static const float CONF_THRESH      = 0.60f;  // min confidence for stroke
static const float ACCEL_THRESH_G   = 1.3f;   // higher gate -> ignore small motion

// Smash thresholds in g (tune these)
static const float BH_SMASH_G       = 2.7f;   // strong BH => BH smash
static const float FH_SMASH_G       = 2.5f;   // slightly easier FH smash

// Idle label name (from EI)
static const char IDLE_LABEL[] = "idle";

// Buffers
static float window_buf[WINDOW_SIZE];
static float inference_buf[WINDOW_SIZE];

static size_t        current_samples       = 0;
static float         current_window_peak_g = 0.0f;
static unsigned long last_sample_ms        = 0;

// IMU data
float ax, ay, az;
float gx, gy, gz;

// Stroke counters
static uint32_t countBH   = 0;   // backhand
static uint32_t countFH   = 0;   // forehand
static uint32_t countBHSm = 0;   // backhand smash
static uint32_t countFHSm = 0;   // forehand smash

// Last direction for smash context: -1 none, 0 = BH, 1 = FH
static int last_direction = -1;

// Stroke latch (1 stroke per swing)
static bool stroke_latched = false;

// For "Last:" display: semantic codes
// -1 = none, 0 = BH, 1 = FH, 2 = BHSm, 3 = FHSm
static int last_stroke_type = -1;

// Label stability (reduce flicker & accidental counts)
static const int STABILITY_COUNT   = 2;  // needs 2 same labels in a row
static int       stable_counter    = 0;
static int       last_raw_label_ix = -1;

// OLED timing
static unsigned long last_oled_ms = 0;
static const unsigned long OLED_REFRESH_MS = 300;

// CSV logging
static bool csv_header_printed = false;

// -------- BLE setup --------
BLEService ttService("12345678-1234-5678-1234-56789ABCDEF0");
BLECharacteristic statsChar(
  "12345678-1234-5678-1234-56789ABCDEF1",
  BLERead | BLENotify,
  64
);
static unsigned long last_ble_ms = 0;
static const unsigned long BLE_UPDATE_MS = 250;

// EI callback
static int ei_get_data(size_t offset, size_t length, float *out_ptr) {
  memcpy(out_ptr, &inference_buf[offset], length * sizeof(float));
  return 0;
}

// ---------- Forward declarations ----------
void sample_and_fill_window();
void process_window_if_ready();
void run_inference(float *data);
bool is_idle_label(const char *label);
void update_oled();
void log_csv_header();
void log_csv_row(const char *strokeType, const char *eiLabel, float score);
void update_ble_stats();

// -------------------- SETUP --------------------
void setup() {
  Serial.begin(115200);
  delay(100);

  Serial.println("Smart Table Tennis Bat - Starting...");

  // OLED init
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("SSD1306 failed");
    for (;;) {}
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Smart TT Bat");
  display.println("Init IMU...");
  display.display();

  // IMU init
  if (!IMU.begin()) {
    Serial.println("IMU init failed");
    display.clearDisplay();
    display.setCursor(0, 0);
    display.println("IMU ERROR");
    display.display();
    for (;;) {}
  }

  Serial.print("WINDOW_SIZE = "); Serial.println(WINDOW_SIZE);
  Serial.print("AXIS_COUNT  = "); Serial.println(AXIS_COUNT);
  Serial.print("WINDOW_SAMPLES = "); Serial.println(WINDOW_SAMPLES);
  Serial.print("HOP_SAMPLES    = "); Serial.println(HOP_SAMPLES);

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("IMU OK");
  display.println("Init BLE...");
  display.display();

  // BLE init
  if (!BLE.begin()) {
    Serial.println("BLE init failed");
    display.clearDisplay();
    display.setCursor(0, 0);
    display.println("BLE ERROR");
    display.display();
    for (;;) {}
  }

  BLE.setLocalName("SmartTTBat");
  BLE.setDeviceName("SmartTTBat");
  BLE.setAdvertisedService(ttService);
  ttService.addCharacteristic(statsChar);
  BLE.addService(ttService);

  // Initial value for BLE characteristic
  const char *initStr = "BH=0,BHSm=0,FH=0,FHSm=0,Tot=0,Last=none";
  statsChar.writeValue((const unsigned char *)initStr, strlen(initStr));

  BLE.advertise();
  Serial.println("BLE advertising started...");

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("IMU OK");
  display.println("BLE OK");
  display.println("Ready...");
  display.display();

  last_sample_ms = millis();

  // Optional: print label order from EI
  Serial.println("EI labels:");
  for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
    Serial.print(i);
    Serial.print(": ");
    Serial.println(ei_classifier_inferencing_categories[i]);
  }

  // CSV header
  log_csv_header();
}

// -------------------- LOOP --------------------
void loop() {
  BLE.poll();  // handle BLE events

  sample_and_fill_window();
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
}

// ------------- Sampling & window -------------
void sample_and_fill_window() {
  unsigned long now = millis();
  if (now - last_sample_ms < SAMPLE_INTERVAL_MS) return;
  last_sample_ms += SAMPLE_INTERVAL_MS;

  bool haveAccel = IMU.accelerationAvailable();
  bool haveGyro  = IMU.gyroscopeAvailable();

  if (haveAccel) {
    IMU.readAcceleration(ax, ay, az);
  } else {
    ax = ay = az = 0.0f;
  }

  if (AXIS_COUNT >= 6 && haveGyro) {
    IMU.readGyroscope(gx, gy, gz);
  } else {
    gx = gy = gz = 0.0f;
  }

  // magnitude of acceleration in g
  float a_mag = sqrt(ax * ax + ay * ay + az * az);
  if (a_mag > current_window_peak_g) {
    current_window_peak_g = a_mag;
  }

  if (current_samples < WINDOW_SAMPLES) {
    size_t base = current_samples * AXIS_COUNT;
    if (AXIS_COUNT >= 1) window_buf[base + 0] = ax;
    if (AXIS_COUNT >= 2) window_buf[base + 1] = ay;
    if (AXIS_COUNT >= 3) window_buf[base + 2] = az;
    if (AXIS_COUNT >= 4) window_buf[base + 3] = gx;
    if (AXIS_COUNT >= 5) window_buf[base + 4] = gy;
    if (AXIS_COUNT >= 6) window_buf[base + 5] = gz;
    current_samples++;
  } else {
    current_samples = WINDOW_SAMPLES;
  }
}

void process_window_if_ready() {
  if (current_samples < WINDOW_SAMPLES) return;

  memcpy(inference_buf, window_buf, sizeof(float) * WINDOW_SIZE);

  // Only run classifier if there's enough motion (reduce noise)
  if (current_window_peak_g >= ACCEL_THRESH_G) {
    run_inference(inference_buf);
  } else {
    stroke_latched = false;
  }

  // Slide window by hop
  size_t hop_offset = HOP_SAMPLES * AXIS_COUNT;
  size_t keep_size  = WINDOW_SIZE - hop_offset;
  memmove(window_buf, window_buf + hop_offset, keep_size * sizeof(float));
  memset(window_buf + keep_size, 0, hop_offset * sizeof(float));

  current_samples = WINDOW_SAMPLES - HOP_SAMPLES;
  current_window_peak_g = 0.0f;
}

// ------------- Inference & counting -------------
void run_inference(float *data) {
  signal_t signal;
  int err = numpy::signal_from_buffer(data, WINDOW_SIZE, &signal);
  if (err != 0) {
    Serial.print("signal_from_buffer failed: ");
    Serial.println(err);
    return;
  }

  ei_impulse_result_t result = {0};
  EI_IMPULSE_ERROR ei_err = run_classifier(&signal, &result, false);
  if (ei_err != EI_IMPULSE_OK) {
    Serial.print("run_classifier error: ");
    Serial.println(ei_err);
    return;
  }

  int   best_ix    = -1;
  float best_score = 0.0f;

  for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
    float score = result.classification[i].value;
    if (score > best_score) {
      best_score = score;
      best_ix    = (int)i;
    }
  }

  if (best_ix < 0) {
    stroke_latched = false;
    return;
  }

  const char *best_label = result.classification[best_ix].label;

  Serial.print("Pred(raw): ");
  Serial.print(best_label);
  Serial.print(" (");
  Serial.print(best_score, 3);
  Serial.print("), peak g=");
  Serial.println(current_window_peak_g, 3);

  // Ignore idle windows completely (do not change Last or stability)
  if (is_idle_label(best_label)) {
    stroke_latched = false;
    return;
  }

  // Label stability: need STABILITY_COUNT same best_ix in a row
  if (last_raw_label_ix != best_ix) {
    last_raw_label_ix = best_ix;
    stable_counter    = 1;
    return;  // wait for next window
  } else {
    stable_counter++;
    if (stable_counter < STABILITY_COUNT) {
      return;  // still not stable enough
    }
  }

  // Now label is stable; require enough confidence
  if (best_score < CONF_THRESH) {
    // don't update or count, ignore noisy window
    return;
  }

  // ---------- COUNTING WITH G-BASED SMASH ----------
  if (!stroke_latched) {
    stroke_latched = true;

    bool isBH         = (strcmp(best_label, "backhand") == 0);
    bool isFH         = (strcmp(best_label, "forehand") == 0);
    bool isSmashLabel = (strcmp(best_label, "smash") == 0);

    bool bhStrong = current_window_peak_g >= BH_SMASH_G;
    bool fhStrong = current_window_peak_g >= FH_SMASH_G;

    const char *strokeTypeStr = "none";

    // Case 1: Backhand stroke
    if (isBH) {
      last_direction = 0; // BH
      if (bhStrong) {
        // Strong BH -> BH smash
        countBHSm++;
        last_stroke_type = 2;  // BHSm
        strokeTypeStr = "BHSm";
      } else {
        // Normal BH
        countBH++;
        last_stroke_type = 0;  // BH
        strokeTypeStr = "BH";
      }
    }
    // Case 2: Forehand stroke
    else if (isFH) {
      last_direction = 1; // FH
      if (fhStrong) {
        // Strong FH -> FH smash
        countFHSm++;
        last_stroke_type = 3;  // FHSm
        strokeTypeStr = "FHSm";
      } else {
        // Normal FH
        countFH++;
        last_stroke_type = 1;  // FH
        strokeTypeStr = "FH";
      }
    }
    // Case 3: EI explicitly says smash -> use last direction
    else if (isSmashLabel) {
      if (last_direction == 0) {
        countBHSm++;
        last_stroke_type = 2;  // BHSm
        strokeTypeStr = "BHSm";
      } else if (last_direction == 1) {
        countFHSm++;
        last_stroke_type = 3;  // FHSm
        strokeTypeStr = "FHSm";
      }
    }

    Serial.print("BH=");   Serial.print(countBH);
    Serial.print(" FH=");  Serial.print(countFH);
    Serial.print(" BHSm=");Serial.print(countBHSm);
    Serial.print(" FHSm=");Serial.println(countFHSm);

    // Log one CSV row for this stroke
    log_csv_row(strokeTypeStr, best_label, best_score);
  }
}

bool is_idle_label(const char *label) {
  if (strcmp(label, IDLE_LABEL) == 0) return true;
  return false;
}

// ------------- OLED UI -------------
void update_oled() {
  uint32_t total = countBH + countFH + countBHSm + countFHSm;

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  // Line 1: BH + BHSm
  display.setCursor(0, 0);
  display.print("BH:");
  display.print(countBH);
  display.print(" BHSm:");
  display.print(countBHSm);

  // Line 2: FH + FHSm
  display.setCursor(0, 8);
  display.print("FH:");
  display.print(countFH);
  display.print(" FHSm:");
  display.print(countFHSm);

  // Line 3: Last stroke type
  display.setCursor(0, 16);
  display.print("Last: ");
  if (last_stroke_type == 0)      display.print("BH");
  else if (last_stroke_type == 1) display.print("FH");
  else if (last_stroke_type == 2) display.print("BHSm");
  else if (last_stroke_type == 3) display.print("FHSm");
  else                            display.print("none");

  // Line 4: Total
  display.setCursor(0, 24);
  display.print("Tot:");
  display.print(total);

  display.display();
}

// ------------- CSV LOGGING -------------
void log_csv_header() {
  if (csv_header_printed) return;
  csv_header_printed = true;

  Serial.println("time_ms,BH,BHSm,FH,FHSm,last_stroke,peak_g,ei_label,confidence");
}

void log_csv_row(const char *strokeType, const char *eiLabel, float score) {
  unsigned long t = millis();
  float peakG = current_window_peak_g;

  Serial.print(t);           Serial.print(",");
  Serial.print(countBH);     Serial.print(",");
  Serial.print(countBHSm);   Serial.print(",");
  Serial.print(countFH);     Serial.print(",");
  Serial.print(countFHSm);   Serial.print(",");
  Serial.print(strokeType);  Serial.print(",");
  Serial.print(peakG, 3);    Serial.print(",");
  Serial.print(eiLabel);     Serial.print(",");
  Serial.println(score, 3);
}

// ------------- BLE STATS -------------
void update_ble_stats() {
  if (!BLE.connected()) return;  // only send if phone/central connected

  const char *lastStr = "none";
  if (last_stroke_type == 0)      lastStr = "BH";
  else if (last_stroke_type == 1) lastStr = "FH";
  else if (last_stroke_type == 2) lastStr = "BHSm";
  else if (last_stroke_type == 3) lastStr = "FHSm";

  uint32_t total = countBH + countFH + countBHSm + countFHSm;

  char buf[64];
  // BH, BHSm, FH, FHSm, Tot, Last
  snprintf(buf, sizeof(buf),
           "BH=%lu,BHSm=%lu,FH=%lu,FHSm=%lu,Tot=%lu,Last=%s",
           (unsigned long)countBH,
           (unsigned long)countBHSm,
           (unsigned long)countFH,
           (unsigned long)countFHSm,
           (unsigned long)total,
           lastStr);

  statsChar.writeValue((const unsigned char *)buf, strlen(buf));
}
