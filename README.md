# Smart Table Tennis Bat

An instrumented table tennis bat that classifies strokes as they are played. An IMU in the handle feeds a sliding window to an on-device Edge Impulse model, which labels each stroke backhand, forehand or smash; counts appear on an OLED on the bat and stream over BLE to a Web Bluetooth dashboard.

No umpire, no phone app, and no network — inference runs on the microcontroller itself.

Developed over five iterations, each a working build. The version folders are kept as the design record rather than squashed into one.

**Gold Award — Ekspo Rekacipta UniMAP 2026**, exhibited as *Smart Table Tennis Bat* by a seven-member team.

![Certificate of achievement — Gold, Ekspo Rekacipta UniMAP 2026, for the invention of Smart Table Tennis Bat](docs/img/ereka-certificate.png)

📺 **[Presentation video](https://youtu.be/sFDZKIaMx9g)** — the competition submission, showing the bat in use.

<!-- TODO: a photo of the bat with the electronics mounted, and a short GIF of
     the OLED counting during a rally. -->

---

## Hardware

| Component | Part | Notes |
|---|---|---|
| Microcontroller | Arduino Nano 33 BLE Sense Rev2 | Runs the classifier on-device |
| IMU | Bosch BMI270 + BMM150 | On-board, via `Arduino_BMI270_BMM150` |
| Display | SSD1306 OLED, 128 × 32 | I²C address `0x3C` |
| Radio | BLE, on-board | `ArduinoBLE`, no separate module |

Wiring is I²C only — the IMU is on the board itself, and the OLED takes SDA, SCL, 3V3 and GND. There is no HC-05 and no serial Bluetooth module anywhere in this project.

---

## How it works

**Sampling.** The IMU is read on a fixed 20 ms tick — 50 Hz — into a sliding window sized by the Edge Impulse model (`EI_CLASSIFIER_DSP_INPUT_FRAME_SIZE`). The window advances by half its length each time, so consecutive windows overlap by 50% and a stroke landing on a window boundary is still seen whole by the next one.

**Gating before inference.** Two gates stand between a movement and a counted stroke. The window's peak acceleration magnitude must reach **1.3 g** before the classifier is run at all, which keeps idle handling and walking from burning inference cycles. The classifier's own confidence must then reach **0.60**, and the same label must come back on **two consecutive windows** before anything is counted. A `stroke_latched` flag holds until the signal drops back below the accel gate, so one swing produces one count rather than one per window.

**Smash detection is not left to the model alone.** A stroke the model calls backhand is promoted to a backhand smash if the window's peak reached **2.7 g**; forehand promotes at **2.5 g**. When the model does emit its own `smash` label, the direction of the previous stroke decides whether it is recorded as a backhand or forehand smash — the model knows a smash happened, but the peak-g rule and the direction history are what place it.

**Output.** Four counters (BH, FH, BHSm, FHSm) plus the last stroke render to the OLED every 300 ms. The same figures go out over BLE every 250 ms as a comma-separated string on a single characteristic. Every counted stroke also prints a CSV row over serial at 115200 — timestamp, all four counts, stroke type, peak g, the raw model label and its confidence — which is what makes the thresholds above tunable against real data instead of guessed.

**Resets.** Counters clear on a 30 second idle timeout, on `RESET` typed over serial, or on `RESET` written to the BLE characteristic from the browser.

### BLE interface

| | |
|---|---|
| Device name | `SmartTTBat` |
| Service UUID | `00001234-0000-1000-8000-00805f9b34fb` |
| Characteristic | `00001235-0000-1000-8000-00805f9b34fb` |
| Properties | Read, Notify, Write, WriteWithoutResponse |
| Payload | `BH=0,BHSm=0,FH=0,FHSm=0,Tot=0,Last=none` |

Write the ASCII string `RESET` to the characteristic to clear the counters remotely.

### Serial commands

| Command | Effect |
|---|---|
| `HELP` | List the commands |
| `STREAM1` | Raw IMU streaming for Edge Impulse data capture |
| `STREAM0` | Back to normal inference, OLED and BLE |
| `RESET` | Clear counters locally |

`STREAM1` suppresses inference, the OLED and BLE stats entirely and prints nothing but `ax,ay,az,gx,gy,gz` rows, so the Edge Impulse serial forwarder sees a clean stream. Close the Serial Monitor before running the forwarder — both cannot hold the port.

---

## Versions

Each folder is a complete sketch. The progression is additive.

| Version | Directory | What it added |
|---|---|---|
| v01 | `Version01_BTOOTH` | Edge Impulse inference, accel and confidence gating, label stability, peak-g smash promotion, OLED, BLE notify, CSV logging |
| v02 | `Version02_BTOOTH_WEB` | Cleanup pass — same function set as v01, comments and dead weight trimmed |
| v03 | `Version03_BTOOTH_WEBRESET` | 30 second idle auto-reset |
| v04 | `Version04_WEBRESET_SAMPLING` | Remote reset — the BLE characteristic became writable so the browser can send `RESET` |
| v05 | `Version05_FINAL_RESULT` | `STREAM1` / `STREAM0` live sampling mode for Edge Impulse data capture |

The folder names date from an earlier plan and are a version out of step with what each build actually changed — the table above is taken from the source, not the names.

---

## Building it

Arduino IDE, board **Arduino Nano 33 BLE Sense Rev2** (Arduino Mbed OS Nano boards).

**Libraries**

| Library | Supplies |
|---|---|
| `Arduino_BMI270_BMM150` | IMU |
| `Adafruit_SSD1306` + `Adafruit_GFX` | OLED |
| `ArduinoBLE` | BLE peripheral |
| `Table_Tennis_inferencing` | The Edge Impulse model, exported as an Arduino library |

`Table_Tennis_inferencing` is not on the library manager — it is the deployment ZIP from the Edge Impulse project, added through **Sketch → Include Library → Add .ZIP Library**.

<!-- TODO: export the Edge Impulse model and commit the ZIP, or link the
     public EI project. Without it nobody else can build this. -->

Open the sketch for the version you want and flash. The OLED shows `TT Bat Init...`, then `BLE OK / Ready...` once the IMU and radio are up; a hang on either is reported on the display rather than silently.

---

## Model

Trained in Edge Impulse on IMU data captured at 50 Hz over roughly 500 ms windows, labelled by hand through the web collection tool. Features are extracted by FFT — time domain to frequency domain — and the model is quantised to **INT8** to fit the microcontroller's memory budget.

Capture used six finer categories than the deployed model exposes: `BHdrive`, `BHsmash`, `FHdrive`, `FHloop`, `FHsmash`, and `zzz` for the idle state. These collapse to the four runtime labels `backhand`, `forehand`, `smash` and `idle`. Anything classified `idle` releases the stroke latch and counts nothing.

### Measured performance

| Stroke class | Precision | Recall | F1 |
|---|---|---|---|
| Forehand | 92.3% | 90.1% | 91.2% |
| Backhand | 88.7% | 86.9% | 87.8% |
| Smash | 84.5% | 82.0% | 83.2% |
| Idle | 96.4% | 98.1% | 97.2% |

Overall test accuracy **90.3%**. On-device inference latency averaged **21 ms** — well inside the 20 ms sample tick, so classification never becomes the bottleneck. Continuous runtime on a 3.7 V LiPo measured **45–50 minutes**.

Smash is the weakest class at 83.2% F1, and that is the honest justification for the peak-g promotion rule: the model alone confuses a smash with a hard drive often enough that acceleration is worth consulting as a second, independent signal.

---

## Limitations

Stated plainly.

- **The training data came from a single player.** One grip, one tempo, one style — so the model is specific to that motion signature. Wrist action, stroke speed and player build all vary in ways the dataset does not cover, and a multi-player dataset is what generalisation would require.
- **Battery life caps a session at roughly 45–50 minutes.** Continuous IMU sampling plus inference is the cost; longer sessions need power optimisation or a larger cell.
- **The 3D-printed enclosure is a prototype, not a product.** Repeated high-speed strokes put vibration and impact stress through it that printed plastic is not the right answer for.
- **Accuracy above is the model's test-set figure, not a rally count.** The CSV logging exists to measure end-to-end detection during real play — missed strokes, double counts, hard forehands wrongly promoted to smashes — and that count has not been taken.

---

## Credit

The concept comes from **[Smart Table Tennis Bat with Live Analytics](https://www.hackster.io/s4muela/smart-table-tennis-bat-with-live-analytics-360981)** by `s4muela` on Hackster — an instrumented bat classifying strokes with an on-device model is their idea, not mine.

What was built on top of it here:

- **Peak-g smash promotion.** A stroke the model calls backhand or forehand is reclassified as a smash above 2.7 g / 2.5 g, and a model-emitted `smash` label is attributed to a hand using the previous stroke's direction. Intensity and direction are treated as separate axes rather than asking one model to resolve both.
- **A gating chain before any count** — 1.3 g accel gate, 0.60 confidence floor, two-window label stability, and a latch that holds until the signal drops back under the gate. One swing, one count.
- **CSV instrumentation per stroke**, carrying peak g alongside the raw label and confidence, so every threshold above is tunable against recorded data.
- **`STREAM1` / `STREAM0` capture mode**, which turns the same firmware into the data-capture rig for retraining its own model.
- **Remote and idle resets** over the BLE characteristic and a 30 second timeout.

---

## Authors

The firmware and the mini project report are a two-person coursework project for **NMT21305 System Embedded Programming Tool**, Faculty of Electronic Engineering Technology, Universiti Malaysia Perlis (UniMAP).

- **Syed Muqriz bin Syed Mustapa Kamal** — <syeddmuqriz@gmail.com>
- **Afifah Nadhirah binti Selbini**

The Ekspo Rekacipta UniMAP 2026 exhibition entry that took the Gold Award was submitted by a seven-member team, which includes both of the above.

`docs/mini-project-report.pdf` is the full report — block diagram, flow chart, hardware architecture, dataset collection, model development, results and performance evaluation. Student ID numbers are redacted from the cover page.
