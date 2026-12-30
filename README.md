# PiMSX

piMSX is a MSX1 emulator developed for the Raspberry Pi Pico (RP2040) using the Arduino IDE environment.
The project integrates support for the ILI9341 SPI display, game loading from SD card (with LittleFS fallback), PS/2 keyboard input, and dual-core real-time emulation with I2S or PWM audio output.

# 🚀 Features

**Emulation core**
- Z80 CPU emulator with callback-based memory and I/O access, INT/NMI handling.
- TMS9918 VDP: all four MSX1 video modes (Text, Graphics I, Graphics II, Multicolor), 32-sprite engine with per-scanline rendering and VBlank interrupts at NTSC timing (Z80 @ 3.579545 MHz, 262 scanlines, 59736 cycles/frame ≈ 60 Hz).
- AY-3-8910 (PSG): integer-only (Q10 fixed point) synthesis, hardware-accurate logarithmic volume LUT measured on a real chip, envelope shape counter model (as openMSX/MAME), LFSR noise generator. Joysticks are read through PSG ports A/B, exactly like on a real MSX.

**Cartridge loader**
- Flat ROMs up to 64 KB loaded entirely into RAM.
- ROMs larger than 64 KB supported via **Konami (8 KB), ASCII8 (8 KB) and ASCII16 (16 KB) mappers**, automatically detected from the ROM size, with dynamic bank switching in the $4000–$BFFF window and write interception.
- Cartridge INIT address detection from the "AB" header; ROMs ≤ 16 KB are mirrored across pages (some games rely on it).
- MSX slot system emulated via the PPI (port 0xA8): slot 0 = BIOS/BASIC ROM (flash), slot 1 = cartridge, slot 3 = RAM 32 KB. The BIOS boot scans the slots and launches the cartridge, exactly like real hardware.

**Audio**
- Two selectable outputs in `PiMSX_config.h`:
  - **I2S + MAX98357A** (default, 16-bit stereo)
  - **PWM on GPIO15 → 2-stage RC filter → PAM8403** (original PiMSX hardware, 11-bit resolution)
- **Audio-locked real time**: timing is no longer taken from `micros()` — the audio DMA (driven by the crystal) consumes the sample ring and paces the emulation. A guardrail fills the ring with current-state samples when the emulation lags behind (no clicks, no catch-up bursts), and a crystal-timed backup pacer keeps the emulation real-time even if the audio output fails to start.
- Sample rate 22050 Hz (31250/44100 also possible), DC-removal high-pass filter, ~46 ms ring buffer.

**Volume control**
- `VOLUME` entry in the main menu: adjust with joystick left/right (`< VOLUME 70% >`), 10 levels, 0 = mute, quadratic gain curve.
- Persisted in flash (EEPROM emulation with magic bytes + checksum) and restored at boot; saved automatically 1.5 s after the last change.

**Storage**
- MicroSD on a dedicated SPI bus (fast loading) **with automatic fallback to LittleFS** (Pico flash) when no SD card is present.
- Game browser with alphabetically sorted file list (up to 200 games), JPG preview for each game (with `noImage.jpg` fallback), on-screen arrows and credits.

**Input**
- PS/2 keyboard with two selectable layouts: `KB_LAYOUT_IT` (Italian symbolic mapping, Shift/AltGr handled automatically, default) or `KB_LAYOUT_US` (positional mapping to the MSX International matrix).
- Robust PS/2 driver: GPIO IRQ handler placed in RAM, triple-sampled inputs with majority vote, anti-glitch clock filter (immune to I2S/display noise), inter-bit timeout and parity/stop-bit verification — corrupted frames are discarded.
- Smart key handling: INSERT toggles insert/overwrite mode, physical Backspace sends the BS+SPACE+BS sequence the MSX BIOS expects (virtual keys pressed for 4 frames each).
- Dual joystick ports via GPIO (original PWM hardware) **or single joystick with software port switch** (I2S hardware): one physical joystick routed to MSX port 1 or 2 with a dedicated button, with on-screen "JOYSTICK ON PORT n" message drawn by the display core. Joystick inputs are debounced.

**Architecture & performance**
- Dual-core: core 0 runs the emulation + audio pacing, core 1 pushes the double-buffered frame to the ILI9341 via DMA SPI.
- Per-scanline VDP rendering, 4-bit packed frame buffer with LUT-based RGB565 expansion.
- Hot paths (Z80 step, PSG render, audio pacing) are placed in RAM (`.time_critical` sections) to avoid XIP flash cache misses.
- RP2040 overclocked to **300 MHz** (vreg 1.30 V), `clk_peri = clk_sys` for faster SPI.
- Serial diagnostics (`PROFILE_STATS`): fps, free CPU margin, audio ring fill, guardrail trips, dropped samples and PS/2 reception statistics every 300 frames.

# 📸 Gallery

| Menu | Game |
|------|------|
| ![Menu](images/01_menu.jpg) | ![Game](images/04_game.jpg) |

# 🛠️ Hardware Requirements

To build the project, you will need the following components:

 - Microcontroller: Raspberry Pi Pico (RP2040).
       <br/><img width="300" height="300" alt="pico" src="https://github.com/user-attachments/assets/57d94fe2-ba95-4041-8d19-b6f1106df1b2" />
     
 - Display: 2.8" ILI9341 SPI (320×240) with integrated SD reader.
       <br/><img width="640" height="200" alt="tft-display-2 8-spi" src="https://github.com/user-attachments/assets/6522d432-fa3d-4541-953e-193235030034" />

 - Audio (choose one, see `AUDIO_OUTPUT` in `PiMSX_config.h`):
    - **Option A — I2S (default)**: MAX98357A I2S DAC + amplifier board.
    - **Option B — PWM (original hardware)**:
        - Low‑pass filter (connected to a PWM GPIO).
        - PAM8403 amplifier (configured in mono mode).
              <br/><img width="300" height="225" alt="pam8403-1" src="https://github.com/user-attachments/assets/1a2d5370-dfe8-4518-98e7-7616ac8fd7c8" />

        - 3W / 4–8Ω speaker
              <br/><img width="300" height="300" alt="speaker" src="https://github.com/user-attachments/assets/8fcebdf6-4df0-4d92-b6e8-447f233d5c6f" />

 - Input:
    - PS/2 connector for a PC keyboard to use in Basic mode.
          <br/><img width="200" height="204" alt="0f380bbf3fce69dd9c6ff806902553cc" src="https://github.com/user-attachments/assets/071a68a5-559e-4113-a471-bac94645aa31" />

    - Joystick board(s) with 5‑way switch + 2 buttons:
        - **I2S build (default)**: 1 joystick (routed to MSX port 1 or 2 with the port-switch button on GP22).
        - **PWM build**: 2 joystick boards (Joystick 1 and 2).
          <br/><br/><img width="300" height="161" alt="COM-5WS-01" src="https://github.com/user-attachments/assets/ae02c59a-e821-4228-8e59-e08bd2625be7" />

# 🔌 Wiring

The Raspberry Pi Pico is the core of the system. Below are the detailed connections, divided by module.

## 1. ILI9341 Display & SD Card

The display and SD card use two separate SPI buses or dedicated pins to ensure maximum loading speed and video refresh rate.

| Component | Module Pin | Pico Pin (GPIO) | Note |
|----------|-------------|------------------|------|
| Display  | VCC         | VSYS             | Powered directly from Pico |
|          | GND         | GND              | |
|          | SDO (MISO)  | GP16             | |
|          | LED         | 3V3              | |
|          | SCK         | GP18             | |
|          | SDI (MOSI)  | GP19             | |
|          | DC          | GP21             | |
|          | RESET       | GP20             | |
|          | CS          | GP17             | |
| SD Card  | SD_CS       | GP13             | |
|          | SD_SCK      | GP10             | |
|          | SD_MOSI     | GP11             | |
|          | SD_MISO     | GP12             | |

## 2. Audio

The audio output is selected with `AUDIO_OUTPUT` in `PiMSX_config.h`. **The PS/2, reset and joystick wiring depend on this choice** — see sections 3 and 4.

### Option A — I2S + MAX98357A (default)

| MAX98357A | Pico Pin (GPIO) | Note |
|-----------|-----------------|------|
| BCLK      | GP26            | LRCLK/LRC is derived automatically (GP27) |
| DIN       | GP28            | |
| GAIN      | —               | Software gain set by `I2S_GAIN_Q8` (start low: the module is noisy) |
| VIN       | 3.3V or 5V      | GND shared with the Pico |

### Option B — PWM + PAM8403 (original hardware)

Audio is generated via PWM on pin GP15 (11-bit resolution, carrier ≈ 146 kHz @ 300 MHz).<br/>
The signal passes through a passive low‑pass filter before entering the PAM8403 amplifier.<br/>
**Audio Filter Schematic**<br/>
1. PWM signal (GP15) → 1.5kΩ resistor
2. From the other end of the resistor:
    - 22nF capacitor to GND
    - 10µF capacitor to PAM8403 input
    - alternatively I used a two-stage filter as shown below:
  
                       R1 = 3.3 kΩ          R2 = 1 kΩ
          IN_PWM ----[ R1 ]----o----[ R2 ]----o----> IN PAM8403
                        V1     |      Vout    |
                             [ C1 ]         [ C2 ]
                             15 nF          47 nF
                               |              |
                              GND            GND
      Note: This cascade configuration is effective for converting a PWM signal into a clean analog (PAM) voltage for the input of the PAM8403 amplifier, while attenuating the high frequencies of the PWM carrier.

3. PAM8403 must be powered from an external 5V supply with a common GND shared with the Pico.

## 3. PS/2 Keyboard & System Buttons

The PS/2 keyboard is powered at 3.3V directly from the Pico.
**The pins depend on the selected audio output** (`PiMSX_config.h`):

| Function | I2S build (default) | PWM build |
|----------|---------------------|-----------|
| PS2 DATA   | GP14 | GP27 |
| PS2 CLOCK  | GP15 | GP28 |
| REBOOT     | GP1  | GP26 |

## 4. Joysticks

Joysticks use internal pull‑up resistors.
Each button closes the contact to GND.

**PWM build (default `JOY_SINGLE_PORT_SWITCH = 0`)** — two physical joysticks:

| Joystick 2 GPIO | Function | Joystick 1 GPIO | Function |
|-----------------|----------|-----------------|----------|
| GP7             | UP       | GP2             | UP |
| GP8             | DOWN     | GP3             | DOWN |
| GP9             | LEFT     | GP4             | LEFT |
| GP1             | RIGHT    | GP5             | RIGHT |
| GP0             | FIRE     | GP6             | FIRE |

**I2S build (default `JOY_SINGLE_PORT_SWITCH = 1`)** — one physical joystick on the Joystick 1 pins (GP2–GP6), routed in software to MSX joystick port 1 or 2:

| Function | Pico Pin (GPIO) |
|----------|-----------------|
| UP / DOWN / LEFT / RIGHT / FIRE | GP2 / GP3 / GP4 / GP5 / GP6 |
| PORT SWITCH (toggle MSX port 1 ↔ 2) | GP22 |

The current port is shown on screen with the message "JOYSTICK ON PORT 1/2" at emulation start and after every switch. Games almost always read port 1, so port 1 is the default.

A directional board button is also mapped to REBOOT (see table in section 3).

# 📝 Technical Notes

- Power:<br/>
    Pico powered via USB.<br/>
    Display uses VSYS (5V required for SD reader).<br/>
    PS/2 keyboard must support 3.3V, otherwise use voltage dividers.<br/>
    Audio amplifier requires dedicated 5V to avoid noise (PWM build); the MAX98357A can be powered from 3.3V or 5V with common GND (I2S build).<br/>

- Audio:<br/>  
    PWM build: filter cutoff ≈ 4.8kHz (low but reduces ticks/noise).<br/>
    I2S build: no analog filter needed; digital gain is set with `I2S_GAIN_Q8` (256 = 1.0).<br/>
    Sample rate 22050 Hz; the audio ring (~46 ms) and all pacing thresholds are derived from `AUDIO_SAMPLE_RATE` and expressed in milliseconds in `PiMSX_config.h`.<br/>

- TFT_eSPI Configuration:<br/> 
    Replace User_Setup.h with:<br/>
        - Driver: ILI9341<br/>
        - SPI Frequency: 80MHz<br/>
        - DMA: Enabled<br/>

If you notice graphical glitches, reduce SPI frequency to 60MHz.

# 📂 Software Setup

The project is developed for Arduino IDE using the RP2040 core (Earle Philhower, arduino-pico).<br/> 

## Required Libraries

Make sure you have installed:<br/> 
    - TFT_eSPI (configured for ILI9341 on Pico)<br/> 
    - TJpg_Decoder (for game previews)<br/> 
    - SD and LittleFS (included in the arduino-pico core)<br/>
    - I2S and EEPROM (included in the arduino-pico core — no extra install needed)<br/>

## ⚙️ Configuration (`PiMSX_config.h`)

Main options — most hardware pin assignments change automatically with these settings:

| Option | Values (default in bold) | Description |
|--------|--------------------------|-------------|
| `AUDIO_OUTPUT` | **`AUDIO_OUT_I2S`**, `AUDIO_OUT_PWM` | I2S MAX98357A or PWM + PAM8403 |
| `KB_LAYOUT` | **`KB_LAYOUT_IT`**, `KB_LAYOUT_US` | Italian symbolic or US positional PS/2 mapping |
| `JOY_SINGLE_PORT_SWITCH` | auto (**1** with I2S, **0** with PWM), overridable | One joystick with software port switch, or two physical joysticks |
| `PICO_CLOCK_KHZ` | **300000** | System clock (vreg set to 1.30 V in the sketch) |
| `AUDIO_SAMPLE_RATE` | **22050** (31250/44100 possible) | PSG sample rate; pacing thresholds adapt automatically |
| `AUDIO_VOLUME_STEPS` / `AUDIO_VOLUME_DEFAULT` | **10** / **7** | Volume levels shown in the menu and level at first boot |
| `I2S_GAIN_Q8` / `PWM_GAIN_Q8` | **90** / **36** | Nominal digital gain for each output type |
| `PROFILE_STATS` | **1** / 0 | Serial diagnostics every 300 frames |

## SD Card Structure

The emulator looks for files inside the /piMSX directory.<br/>
Organize your SD card like this:<br/>

        PiMSX/
        ├─ games/
        │   ├─ 1942.rom
        │   ├─ 1942.jpg
        │   ├─ galaga.rom
        │   ├─ galaga.jpg
        │   └─ noImage.jpg
        
Images must be 200x150px jpg no progressive format.<br/>

## Using LittleFS Instead of a Physical SD Card

The loader tries the SD card first and falls back to LittleFS (Pico onboard flash) automatically — no configuration change needed: the same /piMSX folder structure is used on both filesystems.<br/>
To store games in flash, use the LittleFS Upload Tool for Arduino IDE, which uploads the contents of your local /data folder into the Pico’s flash filesystem.<br/>
Official documentation:<br/>
Arduino-Pico LittleFS guide:<br/>  
https://arduino-pico.readthedocs.io/en/latest/filesystems.html (arduino-pico.readthedocs.io in Bing)<br/>
LittleFS Upload Tool (arduino-littlefs-upload):<br/> 
https://github.com/earlephilhower/arduino-littlefs-upload (github.com in Bing)<br/>

# 🎮 Usage

1. **Startup**: On boot, the main menu appears with the piMSX logo.<br/>
2. **Navigation**: Use the joystick to move between options:<br/>
    **START BASIC**: Launches the standard BASIC interpreter.<br/>
    **GAMES BROWSER**: Opens the file browser to load a .rom from SD/LittleFS.<br/>
    **VOLUME**: Adjust the output volume with joystick left/right (10 levels, 0 = mute). The setting is saved in flash automatically.<br/>
3. **Game Browser**: Scroll through the sorted game list with the joystick; press Fire to load the selected .rom. Each game shows its JPG preview when available.<br/>
4. **In game**: with the I2S build, press the port-switch button (GP22) to route the joystick to MSX port 1 or 2; a message confirms the active port.<br/>
5. **REBOOT**: the dedicated button restarts the Pico and returns to the menu.<br/>

NB: Since MSX ROM BIOSes are still copyrighted, I can't provide the ROM_MSX.cpp file fully populated with the original ROM binary. Follow the instructions in the file to complete and compile it correctly. For example You can use cbios (opensource) to run games, but not to start in basic mode.

# 🧠 Architecture Notes

- **Core 0** runs the Z80 one scanline at a time (interrupts checked after every instruction), renders the current scanline on the VDP, advances the PSG and paces the emulation against the audio ring every 8 scanlines (~0.5 ms).
- **Core 1** waits for the double-buffered frame and pushes it to the ILI9341 via DMA SPI; it also draws on-screen overlay messages (e.g. joystick port switch).
- **Memory map**: $0000–$7FFF BIOS+BASIC ROM in flash (XIP, 32 KB), $8000–$FFFF RAM 32 KB; cartridge mapped in the $4000–$BFFF window (slot 1) with bank switching for mapped ROMs.
- **I/O map**: 0x98/0x99 TMS9918, 0xA0–0xA2 AY-3-8910, 0xA8 PPI primary slot register, 0xA9/0xAA/0xAB PPI keyboard ports.
- Timing is audio-locked: the sample ring is the real-time reference, so audio writes land at the right moment with scanline resolution and no drift (remainder-based accumulator).

# ⚡ Performance & Overclock

To achieve acceptable emulation speed, the Raspberry Pi Pico is pushed beyond its factory specifications.<br/>
In the ino file setup (clock configurable with `PICO_CLOCK_KHZ` in `PiMSX_config.h`):<br/>

              // --- Overclock a 300 MHz (vreg 1.30 V), stessa sequenza del Pi64 ---
              vreg_set_voltage(VREG_VOLTAGE_1_30);
              const bool clockOk = set_sys_clock_khz(PICO_CLOCK_KHZ, true);
              if (clockOk) {
                  clock_configure(
                      clk_peri, 0,
                      CLOCKS_CLK_PERI_CTRL_AUXSRC_VALUE_CLKSRC_PLL_SYS,
                      PICO_CLOCK_KHZ * 1000,
                      PICO_CLOCK_KHZ * 1000
                  );
              } else {
                  Serial.printf("WARNING: overclock %u kHz failed, running at default\n", (unsigned)PICO_CLOCK_KHZ);
              }
            
According to available documentation, 300MHz at 1.30V is generally achievable without special precautions.<br/>
This frequency allows:<br/>
    - SPI bus at 80MHz for the display<br/>
    - Real‑time processing of Z80 CPU cycles and audio<br/>
You may still notice slowdowns in some games, graphical glitches, or audio ticks due to timing desynchronization.<br/>
With `PROFILE_STATS` enabled, the serial monitor prints every ~5 s the achieved fps, the free CPU margin, the audio ring fill level and PS/2 keyboard statistics, so you can verify real-time operation.<br/>

# ⚠️ Disclaimer

This project is provided “as is”, for hobby and experimental use.<br/>
Overclock: May reduce microcontroller lifespan or cause thermal instability.<br/>
Hardware: The author is not responsible for damage to components (Pico, display, speaker), overheating, or malfunctions caused by incorrect wiring or use of the provided software.<br/>
Risks: Any hardware or software modification is performed at the user’s own risk. 

# 📜 License & Credits

**Author**: Ivan Vettori *ivanvddr*<br/>
**License**: GNU GPL v3.0<br/>
