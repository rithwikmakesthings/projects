# WorkshopWrapped — o1Bridge Submission

<p align="center">
  <img src="image2.jpg" alt="WorkshopWrapped secondary hero image" height="360" />
    <img src="image.png" alt="WorkshopWrapped hero image" height="360" />
</p>



**Presentation available at: [rithwikmakesthings.my.canva.site](https://rithwikmakesthings.my.canva.site/)**

**Hardware files are also viewable on GrabCAD:** [grabcad.com/library/workbench-wrapped-smart-modular-organizer-session-tracker-1](https://grabcad.com/library/workbench-wrapped-smart-modular-organizer-session-tracker-1)

**Presentation note:** The PDF export included with this submission is a static file and will not play embedded video or animations. For the full experience (video, animations, and embedded media), please view the live presentation at [rithwikmakesthings.my.canva.site](https://rithwikmakesthings.my.canva.site/). Evaluators: please use the live link to watch the video — the PDF is a snapshot only.

This repository is an ESP32-S3 based build scaffold for the **o1 Bridge** challenge.
It combines an NFC tray detector, NeoPixel status lighting, WiFi networking,
and Gemini analysis and insight generation via a simple Python CLI.

The core firmware lives in `src/ESP32Scripts/Main/WorkshopWrappedFlags/WorkshopWrappedFlags.ino`.

The Gemini code lives in `src/GeminiScripts/`.


---

## What this project does

- Reads RFID tray tags with a PN532 NFC module.
- Drives a NeoPixel strip for status lighting and animations.
- Logs tray actions to Google Sheets when WiFi is enabled.
- Uses a GeminiAPI instance or agent to access this spreadsheet file and generate Spotify Wrapped style Maker insights (or as I like to call them, Maker Flows)

---


## Where to edit firmware

The main sketch is:

- `src/ESP32Scripts/Main/WorkshopWrappedFlags/WorkshopWrappedFlags.ino`

This is where the NFC reader, button debouncing, LED animations, and Google
Sheets logging are implemented.

If you want to change the hardware behavior, edit this sketch and upload again.

---

## GeminiAPI Code

The main scripts are:

- `src/GeminiScripts/WorkbenchWrappedWeekly.py` — Python script for generating a weekly report.
- `src/GeminiScripts/WorkbenchWrappedYearly.py` — optional yearly summary script.

---


## About o1 Bridge

This project is part of the o1 Bridge hardware competition by **o1lab** and
**Arrayah**, held May 17–31, 2026. The emphasis is on small, fast hardware
iterations: get the device working, then add useful behavior.




