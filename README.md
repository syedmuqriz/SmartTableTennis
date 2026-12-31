<p align="center">
  <img src="assets/hero.jpg" alt="Smart Table Tennis Bat: a bat that counts your strokes" width="100%" />
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Ekspo%20Rekacipta%20UniMAP%202026-Gold%20Award-d4a017" alt="Gold Award, Ekspo Rekacipta UniMAP 2026" />
  <img src="https://img.shields.io/badge/validation%20accuracy-88.0%25-2ea44f" alt="validation accuracy 88.0 percent" />
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Arduino-Nano%2033%20BLE%20Sense%20Rev2-00878f?logo=arduino&logoColor=white" alt="Arduino Nano 33 BLE Sense Rev2" />
  <img src="https://img.shields.io/badge/Edge%20Impulse-INT8%20model-3b47c2?logo=edgeimpulse&logoColor=white" alt="Edge Impulse INT8 model" />
  <img src="https://img.shields.io/badge/Bluetooth-Low%20Energy-0082fc?logo=bluetooth&logoColor=white" alt="Bluetooth Low Energy" />
  <img src="https://img.shields.io/badge/language-C%2B%2B-444444?logo=cplusplus&logoColor=white" alt="C++" />
  <img src="https://img.shields.io/badge/license-Apache%202.0-444444" alt="Apache 2.0 license" />
</p>

<div align="center">

<table aria-label="Main links">
<tr>
<td width="33%" align="center">
  <a href="https://youtu.be/sFDZKIaMx9g"><strong>Watch the video</strong></a><br />
  The bat in use
</td>
<td width="33%" align="center">
  <a href="https://studio.edgeimpulse.com/public/871144/live"><strong>Open the model</strong></a><br />
  Public Edge Impulse project
</td>
<td width="33%" align="center">
  <a href="#quick-start"><strong>Quick start</strong></a><br />
  Parts, libraries and upload
</td>
</tr>
</table>

</div>

# Smart Table Tennis Bat

A table tennis bat with a motion sensor and a small AI model in the handle. It recognises each stroke as backhand, forehand or smash, shows the counts on a screen on the bat, and sends them to a web dashboard over Bluetooth.

```text
swing -> motion sensor -> AI model -> checks -> count -> screen and Bluetooth
```

The model runs on the microcontroller itself. The bat needs no phone and no internet to count.

| Included | Count | What you get |
|---|---:|---|
| Firmware versions | 5 | Each folder is a complete sketch |
| Strokes | 3 | Backhand, forehand and smash, plus an idle class |
| Counters | 4 | Backhand, forehand, backhand smash and forehand smash |
| Sampling rate | 50 Hz | Acceleration and rotation on three axes |

## Gallery

<table aria-label="Gallery" width="100%">
<tr>
<td width="33%" align="center">
<a href="assets/photos/handle.jpg">
<img src="assets/photos/handle.jpg" width="270" alt="3D-printed handle with screen" /><br />
<strong>3D-printed handle</strong>
</a>
<br />Design by Samuel Alexander
</td>
<td width="33%" align="center">
<a href="assets/photos/oled.jpg">
<img src="assets/photos/oled.jpg" width="270" alt="Counts on the screen" /><br />
<strong>Counts on the bat</strong>
</a>
<br />Four counters and the last stroke
</td>
<td width="33%" align="center">
<a href="assets/photos/signal.jpg">
<img src="assets/photos/signal.jpg" width="270" alt="Forehand signal in Edge Impulse" /><br />
<strong>Forehand signal</strong>
</a>
<br />Motion data used for training
</td>
</tr>
<tr>
<td width="33%" align="center">
<a href="assets/photos/dashboard.jpg">
<img src="assets/photos/dashboard.jpg" width="270" alt="Live web dashboard" /><br />
<strong>Live dashboard</strong>
</a>
<br />Counts over Bluetooth
</td>
<td width="33%" align="center">
<a href="assets/photos/summary.jpg">
<img src="assets/photos/summary.jpg" width="270" alt="Session summary" /><br />
<strong>Session summary</strong>
</a>
<br />Stroke mix and timeline from a CSV
</td>
<td width="33%" align="center">
<a href="assets/photos/model.jpg">
<img src="assets/photos/model.jpg" width="270" alt="Model result in Edge Impulse" /><br />
<strong>Model result</strong>
</a>
<br />Confusion matrix in Edge Impulse
</td>
</tr>
</table>

## Quick Start

> [!IMPORTANT]
> The AI model is a separate library. Without `Table_Tennis_inferencing` the sketch does not compile.

You need an **Arduino Nano 33 BLE Sense Rev2**, an **SSD1306 OLED, 128 x 32** (I2C address `0x3C`) and the Arduino IDE.

1. Connect the OLED: `SDA` to `A4`, `SCL` to `A5`, `VCC` to `3.3V` and `GND` to `GND`. The motion sensor is already on the board.
2. In the Arduino IDE, install the board package **Arduino Mbed OS Nano Boards**.
3. Install the libraries `Arduino_BMI270_BMM150`, `Adafruit SSD1306`, `Adafruit GFX` and `ArduinoBLE`.
4. Open the [public Edge Impulse project](https://studio.edgeimpulse.com/public/871144/live), clone it, and build an **Arduino library** under **Deployment**.
5. Add the ZIP with **Sketch > Include Library > Add .ZIP Library**.
6. Open `Version05_FINAL_RESULT/IMPROVEMENT.ino` and upload it. The Arduino IDE asks to move the file into a folder with the same name. Accept it.

To build the handle too, print the two [STL files from the original project](https://github.com/SamuelAlexander/smart-table-tennis-bat-with-edge-impulse/tree/main/stl-files).

The screen shows `TT Bat Init...` and then `BLE OK` and `Ready...`. If it shows `IMU FAIL` or `BLE FAIL`, that part did not start.

<details>
<summary><strong>Serial commands (115200 baud, version 5)</strong></summary>

| Command | Effect |
|---|---|
| `HELP` | List the commands |
| `STREAM1` | Send only raw sensor data, to collect training data for Edge Impulse |
| `STREAM0` | Go back to normal counting |
| `RESET` | Set all counters to zero |

Close the Serial Monitor before you start the Edge Impulse forwarder. Both cannot use the port at the same time.

</details>

<details>
<summary><strong>Bluetooth interface</strong></summary>

| | |
|---|---|
| Device name | `SmartTTBat` |
| Service | `00001234-0000-1000-8000-00805f9b34fb` |
| Characteristic | `00001235-0000-1000-8000-00805f9b34fb` |
| Properties | Read, notify, write, write without response |
| Data | `BH=0,BHSm=0,FH=0,FHSm=0,Tot=0,Last=none` |

Write the text `RESET` to the characteristic to set the counters to zero (versions 4 and 5).

</details>

## How It Works

- **One second of movement at a time.** The sensor is read every 20 ms. The model looks at a window of 50 samples, and each new window overlaps the last one by half.
- **Small movements are ignored.** The model runs only if the peak acceleration is at least 1.3 g.
- **Two checks before a count.** The confidence must be at least 0.60, and two windows in a row must give the same label.
- **One swing, one count.** After a count, the bat waits until the movement stops before it counts again.
- **Force decides a smash.** A backhand with a peak of 2.7 g or more counts as a backhand smash. For a forehand the limit is 2.5 g. If the model itself says "smash", the last direction decides the side.
- **Automatic reset.** From version 3, the counters go back to zero after 30 seconds without a stroke.

Each counted stroke is also printed as a CSV row with its peak g, label and confidence, so the limits can be tuned with real data.

## Model Results

These figures are from the [public Edge Impulse project](https://studio.edgeimpulse.com/public/871144/live), for the INT8 model on the **validation set**:

| Class | Correct | F1 score |
|---|---:|---:|
| Backhand | 94.0% | 0.93 |
| Forehand | 85.7% | 0.83 |
| Idle | 89.1% | 0.88 |
| Smash | 81.4% | 0.85 |
| **All** | **88.0%** | **0.88** |

Smash is the class that the model misses most often. This is why the force of the swing is used as a second signal.

## Versions

| Version | Folder | What it added |
|---|---|---|
| 1 | `Version01_BTOOTH` | Model, checks, smash rule, screen, Bluetooth and CSV |
| 2 | `Version02_BTOOTH_WEB` | Cleaner code with the same functions |
| 3 | `Version03_BTOOTH_WEBRESET` | Automatic reset after 30 seconds |
| 4 | `Version04_WEBRESET_SAMPLING` | Reset from the browser over Bluetooth |
| 5 | `Version05_FINAL_RESULT` | Raw data mode to collect training data |

The folder names come from an earlier plan. The table shows what the code really does.

## What's Inside

```text
SmartTableTennis/
|-- Version01_BTOOTH/ ... Version05_FINAL_RESULT/   # five Arduino sketches
|-- docs/
|   `-- ereka-certificate.pdf     # Gold Award certificate
|-- assets/                       # pictures for this page
|-- LICENSE                       # Apache License 2.0
`-- NOTICE                        # authors and the original project
```

## Known Gaps

- The training data is about five minutes long and comes from one player. Other players may get lower accuracy.
- Nobody has counted the errors in a real rally yet, such as missed strokes or double counts.
- The Bluetooth connection has no pairing or password. Anyone near the bat can read the counts or reset them. No personal data is sent.
- The web dashboard is shown in the pictures, but its files are not in this repository.
- The 3D-printed handle is a prototype and is not made for long, hard use.

## Award

**Gold Award, Ekspo Rekacipta UniMAP 2026.** The exhibition entry was made by a team of seven people, who are named on the certificate.

<p align="center">
  <a href="docs/ereka-certificate.pdf"><img src="docs/img/ereka-certificate.png" alt="Gold Award certificate, Ekspo Rekacipta UniMAP 2026" width="60%" /></a>
</p>

## Credits

This project is based on [Smart Table Tennis Bat with Live Analytics](https://www.hackster.io/s4muela/smart-table-tennis-bat-with-live-analytics-360981) by Samuel Alexander ([code on GitHub](https://github.com/SamuelAlexander/smart-table-tennis-bat-with-edge-impulse)). The idea, the parts, the sliding window and the first limits for force and confidence come from that project. The handle is printed from [his STL files](https://github.com/SamuelAlexander/smart-table-tennis-bat-with-edge-impulse/tree/main/stl-files).

What is different here:

- a new model with four classes, trained with our own data
- the smash rule based on force and direction
- the two-window check and the lock that gives one count for each swing
- Bluetooth counts, the live dashboard and the session summary
- CSV output, the raw data mode, and the resets

The firmware is coursework by two students for **NMT21305 System Embedded Programming Tool**, Universiti Malaysia Perlis (UniMAP):

- **Syed Muqriz bin Syed Mustapa Kamal**
- **Afifah Nadhirah binti Selbini**

## License

[Apache License 2.0](LICENSE), the same license as the original project on GitHub. See [NOTICE](NOTICE). The certificate and the university logo are not part of this license.
