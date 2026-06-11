/*
 * Questo file fa parte del progetto PiMSX.
 *
 * Copyright (C) 2026 Ivan Vettori
 *
 * Questo file è opera originale dell'autore e viene rilasciato
 * sotto licenza GNU General Public License v3.0.
 * Puoi ridistribuirlo e/o modificarlo secondo i termini della GPLv3.
 *
 * Questo programma è distribuito nella speranza che sia utile,
 * ma SENZA ALCUNA GARANZIA; senza neppure la garanzia implicita
 * di COMMERCIABILITÀ o IDONEITÀ PER UN PARTICOLARE SCOPO.
 * Vedi la licenza GPLv3 per maggiori dettagli.
 *
 * MSX1_Pico.ino - Emulatore MSX1 per Raspberry Pi Pico (RP2040)
 *
 * Hardware:
 *   - RP2040 @ 276 MHz (overclocked)
 *   - Display ILI9341 320x240 via SPI + TFT_eSPI (DMA)
 *   - Audio PWM su GPIO15 → filtro RC 2 stadi → PAM8403
 *   - Tastiera PS/2
 *   - Joystick FunduinoJoystick a 5 vie + 2 pulsanti (per browser)
 *   - SD card su SPI1 con ROM in /piMSX/games/
 *
 * Architettura:
 *   - Core0: browser ROM → caricamento → emulazione Z80 + TMS9918 rendering + AY-3-8910 audio
 *   - Core1: push frame buffer → ILI9341 via DMA SPI
 *
 * Memory map Z80:
 *   0x0000-0x7FFF  ROM (BIOS 32KB + BASIC 16KB)
 *   0x8000-0xFFFF  RAM (32KB)
 *   I/O:
 *     0x98 / 0x99  TMS9918 (data / control)
 *     0xA0 / 0xA1 / 0xA2  AY-3-8910
 *     0xAA         PPI 8255 porta A (keyboard row)
 *     0xA9         PPI 8255 porta B (keyboard column read)
 */

#include <Arduino.h>
#include <TFT_eSPI.h>
#include "pico/multicore.h"
#include "hardware/clocks.h"
#include "FunduinoJoystick.h"
#include "joystick_config.h"
#include "Z80.h"
#include "TMS9918.h"
#include "AY3891.h"
#include "PS2Keyboard.h"
#include "MSXKeyboard.h"
#include "MSX_ROM.h"          // Array const in flash con BIOS + BASIC
#include "Msxloader.h"
#include "MsxMenu.h"
#include "MsxGameBrowser.h"
#include "PiMsxLogo.h"

// ============================================================================
// CONFIGURAZIONE HARDWARE
// ============================================================================

// PS/2 keyboard pins
#define PS2_CLOCK_PIN 28
#define PS2_DATA_PIN 27

#define REBOOT_BUTTON_PIN 26

// ============================================================================
// OGGETTI GLOBALI
// ============================================================================

TFT_eSPI    tft;
TMS9918     vdp;
AY3891      psg;
Z80         cpu;
PS2Keyboard ps2(PS2_DATA_PIN, PS2_CLOCK_PIN);
MSXKeyboard msxKeyboard;
FunduinoJoystick* joystick1 = nullptr;
FunduinoJoystick* joystick2 = nullptr;

enum AppState {
    STATE_MENU,
    STATE_BASIC,
    STATE_GAME,
    STATE_BIOS
};

AppState currentState = STATE_MENU;

// RAM: 32KB (0x8000-0xFFFF)
// Dichiarata con ALIGN per accesso efficiente via DMA e LUT
static uint8_t ram[32768] __attribute__((aligned(4)));
//static uint8_t ram[65536] __attribute__((aligned(4)));

MsxMenu* menu = nullptr;
MSXLoader      loader(ram, sizeof(ram));
MsxGameBrowser* gameBrowser = nullptr;

void rebootPicoISR() {
    rp2040.restart();
}


void cleanupTFT() {
    Serial.println("Cleanup TFT...");
    
    tft.endWrite();
    
    uint32_t timeout = millis();
    while (tft.dmaBusy() && (millis() - timeout < 200)) {
        delay(1);
    }
    
    if (tft.dmaBusy()) {
        Serial.println("TFT DMA force stop!");
        // TFT_eSPI usa di default channel 0 e 1
        dma_channel_abort(0);
        dma_channel_abort(1);
    }
    
    tft.fillScreen(TFT_BLACK);
    delay(50); // aspetta che fillScreen finisca
    
    tft.setViewport(0, 0, 320, 240);
    tft.setTextDatum(TL_DATUM);
    
    Serial.println("TFT clean");
}

void resetAllDMA() {
    Serial.println("Reset DMA channels...");
    
    // Aspetta che il TFT finisca prima di toccare qualsiasi canale
    tft.dmaWait();
    tft.endWrite();
    
    // Non fare abort su tutti i canali: distrugge lo stato TFT_eSPI
    // Basta assicurarsi che non ci siano trasferimenti pendenti
    delay(20);
    
    Serial.println("DMA reset complete");
}

// ============================================================================
// SLOT / MEMORY MAP
// ============================================================================

// MSX usa un sistema a slot. Qui slot 0 = ROM, slot 3 = RAM, configurazione fissa.
// Registro PPI (0xA8): seleziona slot per ogni pagina da 16KB
// Default MSX1: pagina 0+1 = slot 0 (ROM), pagina 2+3 = slot 3 (RAM)
static uint8_t primarySlot = 0xF0;  // Pagine 0+1=ROM (00), pagine 2+3=RAM (11)

// ============================================================================
// CALLBACKS MEMORIA Z80
// ============================================================================

uint8_t memRead(uint16_t addr) {
    uint8_t page = addr >> 14;
    uint8_t slot = (primarySlot >> (page * 2)) & 0x03;
    uint16_t offset = addr & 0x3FFF;

    // Slot 1 = Cartuccia
    if (slot == 1) {
        if (loader.hasCartAt(addr))
            return loader.readCart(addr);
        else
            return 0xFF;   // area non mappata
    }

    switch (slot) {
        case 0:
            // BIOS / BASIC ROM
            return (addr < MSX_ROM_SIZE) ? msxROM[addr] : 0xFF;
        case 2:
            // Slot 2 non usato
            return 0xFF;
        case 3:
            // RAM (specchiata su 32KB)
            return ram[addr & 0x7FFF];
        default:
            return 0xFF;
    }
}
 
// ─────────────────────────────────────────────────────────────────
 
void memWrite(uint16_t addr, uint8_t value) {
    // Intercetta comandi mapper (solo se ROM con mapper e scrittura nelle porte)
    if (loader.hasMapper() && loader.interceptWrite(addr, value))
        return;

    uint8_t page = addr >> 14;
    uint8_t slot = (primarySlot >> (page * 2)) & 0x03;

    // Le scritture verso la cartuccia (slot 1) sono ignorate
    if (slot == 1)
        return;

    if (slot == 3)
        ram[addr & 0x7FFF] = value;
}

// ============================================================================
// CALLBACKS I/O Z80
// ============================================================================

uint8_t ioRead(uint8_t port) {
    switch (port) {
        case 0x98:
            return vdp.readData();

        case 0x99:
            return vdp.readStatus();

        case 0xA2:
            return psg.readData();

        case 0xA8:
            return primarySlot;

        case 0xA9:
            return msxKeyboard.readColumn();

        case 0xAA:
            return msxKeyboard.getPortC();

        case 0xAB:
            return 0xFF;

        default:
            return 0xFF;
    }
}

void ioWrite(uint8_t port, uint8_t value) {
    switch (port) {
        case 0x98:
            vdp.writeData(value);
            break;

        case 0x99:
            vdp.writeAddress(value);
            break;

        case 0xA0:
            psg.selectRegister(value);
            break;

        case 0xA1:
            psg.writeData(value);
            break;

        case 0xAA:
            msxKeyboard.writePortC(value);
            break;

        case 0xA8:
            primarySlot = value;
            break;

        case 0xAB:
            if (!(value & 0x80)) {
                uint8_t bit = (value >> 1) & 0x07;
                uint8_t set = value & 0x01;
                msxKeyboard.setPortCBit(bit, set);
            }
            break;

        default:
            break;
    }
}

// ============================================================================
// TIMING MSX1
// ============================================================================

// MSX1 NTSC: Z80 @ 3.579545 MHz, 60 Hz, 262 scanline/frame
// MSX1 PAL:  Z80 @ 3.546895 MHz, 50 Hz, 313 scanline/frame
// Usiamo NTSC per semplicità

#define CPU_CLOCK_HZ     3579545UL   // Hz
#define FRAME_RATE_HZ    60
#define SCANLINES_FRAME  262
#define ACTIVE_LINES     192
#define CYCLES_PER_FRAME (CPU_CLOCK_HZ / FRAME_RATE_HZ)  // ~59659 cicli/frame

// Cicli per scanline
#define CYCLES_PER_LINE  (CYCLES_PER_FRAME / SCANLINES_FRAME)  // ~228

// ============================================================================
// VARIABILI DI TIMING
// ============================================================================

static uint32_t frameCount = 0;
static uint32_t lastFrameUs = 0;
static uint32_t targetFrameUs = 1000000UL / FRAME_RATE_HZ;  // 16667 µs

// ============================================================================
// SETUP
// ============================================================================

void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.println("\n=== MSX1 Pico Emulator ===");

    // --- Overclock a 276 MHz ---
    if (!set_sys_clock_khz(276000, true)) {
        Serial.println("WARNING: overclock 276MHz failed, running at default");
    } else {
        Serial.printf("CPU clock: %lu Hz\n", clock_get_hz(clk_sys));
    }

    // Inizializza display
    tft.init();
    tft.initDMA();
    tft.setRotation(1); // 320x240

    tft.fillScreen(TFT_BLACK);

    // Inizializza joystick
    initJoysticks(&joystick1, &joystick2);
    
    // Usa il joystick attivo
    FunduinoJoystick* activeJoy = (joystick1 != nullptr) ? joystick1 : joystick2;
    
    if (activeJoy == nullptr) {
        Serial.println("Error: No joystick active!");
        tft.setTextColor(TFT_RED);
        tft.drawString("JOYSTICK ERROR!", 160, 120);
        while(1);
    }
    
    // Crea menu
    menu = new MsxMenu(&tft, activeJoy);
    
    //Imposta logo
    menu->setLogo(logoPiMSX, 143, 70);
    
    // Inizializza menu
    menu->begin();
    
    Serial.println("Setup completed!");

} 

void handleMenu() {
    MenuAction action = menu->update(); 
    
    switch (action) {
        case ACTION_START_BASIC:
            Serial.println("BASIC start...");
            currentState = STATE_BASIC;
            break;
            
        case ACTION_START_GAME:
            Serial.println("GAME menu start...");
            currentState = STATE_GAME;
            break;
        /*
        case ACTION_START_BIOS:
            Serial.println("BIOS menu start...");
            currentState = STATE_BIOS;
            break;
        */
        case ACTION_NONE:
        default:
            // Nessuna azione
            break;
    }
}



void handleGameBrowser() {
     // Crea browser solo una volta
    if (!gameBrowser) {
        // USA LOADER per init filesystem
        // Prova prima LittleFS, poi fallback su SD
        if (!loader.initFilesystem(FS_SD)) {
            Serial.println("No filesystem available!");
            tft.fillScreen(TFT_RED);
            tft.setTextColor(TFT_WHITE);
            tft.setTextSize(2);
            tft.setTextDatum(MC_DATUM);
            tft.drawString("NO FILESYSTEM!", 160, 120);
            delay(3000);
            currentState = STATE_MENU;
            menu->draw();
            return;
        }
        
        // Crea browser (passa il filesystem dal Loader)
        gameBrowser = new MsxGameBrowser(&tft, &loader, SD_CS);
        gameBrowser->setLogo(logoPiMSX_small, 61, 30);
        gameBrowser->setPath("/games");
        gameBrowser->setFileExt(".rom");
        
        if (!gameBrowser->begin(loader.getCurrentFilesystem())) {
            Serial.println("Browser init failed!");
            delete gameBrowser;
            gameBrowser = nullptr;
            currentState = STATE_MENU;
            menu->draw();
            return;
        }
        
        // Browser OK, libera menu
        delete menu;
        menu = nullptr;
        Serial.printf("Browser active (%s)\n", 
                     loader.getCurrentFilesystem() == FS_SD ? "SD" : "LittleFS");
    }
    
    // Usa joystick per navigare
    FunduinoJoystick* activeJoy = (joystick1 != nullptr) ? joystick1 : joystick2;
    uint8_t joyState = activeJoy->read();
    
    // Aggiorna browser
    bool gameSelected = gameBrowser->update(joyState);
    
    if (gameSelected) {
        Serial.println("Game selected!");

        // Browser salva il path nel Loader
        gameBrowser->getPrgSelected();
        
        // ========================================
        // STEP 1: Libera browser
        // ========================================
        delete gameBrowser;
        gameBrowser = nullptr;
        Serial.println("Browser destroyed");
                
        // ========================================
        // STEP 2: Reset hardware
        // ========================================
        resetAllDMA();
        cleanupTFT();
        delay(100);
        
               
        // ========================================
        // STEP 3: Carica gioco con Loader!
        // ========================================
        if (!loader.caricaROMSelezionata()) {
            Serial.println("Loading error!");
            tft.fillScreen(TFT_PURPLE);
            tft.setTextColor(TFT_RED);
            tft.setTextSize(2);
            tft.setTextDatum(MC_DATUM);
            tft.drawString("LOAD ERROR!", 160, 120);
            delay(3000);
            return;
        }

        loader.debugMapperStatus();

        MSXsetup();

        Serial.printf("primarySlot=0x%02X\n", primarySlot);
        Serial.printf("slot p0=%d p1=%d p2=%d p3=%d\n", primarySlot & 3, (primarySlot>>2)&3,(primarySlot>>4)&3, (primarySlot>>6)&3);
        // Verifica che la ROM sia visibile
        Serial.printf("ROM[0x4000]=0x%02X (atteso 0x41='A')\n", memRead(0x4000));
        Serial.printf("ROM[0x4001]=0x%02X (atteso 0x42='B')\n", memRead(0x4001));
        
        /*
        Serial.println("=== Cartridge Header Debug ===");
        for (uint16_t addr = 0x4000; addr < 0x4010; addr++) {
            uint8_t val = loader.readCart(addr);  // Legge direttamente dal buffer
            Serial.printf("$%04X: 0x%02X %c\n", addr, val, (val >= 32 && val < 127) ? val : '.');
        } */

      // Verifica header
      uint8_t h1 = loader.readCart(0x4000);
      uint8_t h2 = loader.readCart(0x4001);
      uint8_t initLo = loader.readCart(0x4002);
      uint8_t initHi = loader.readCart(0x4003);
      uint16_t init = initLo | (initHi << 8);

      Serial.printf("Header: 0x%02X%02X INIT=$%04X\n", h1, h2, init);
      Serial.println("==============================");


      // Reset Z80 — il PC parte da 0x0000 (BIOS)
      // Il BIOS MSX esegue il proprio boot, poi scansiona gli slot:
      //   - Cerca il magic "AB" a 0x4000 (slot 1) e a 0x8000 (slot 2)
      //   - Se lo trova, salta all'indirizzo INIT dell'header ROM
      //   - Se INIT == 0 o 0xFFFF, salta direttamente a 0x8000 o 0x4000
      //
      // Il Loader ha già messo la ROM (o il primo banco) a partire da 0x8000,
      // quindi il BIOS troverà il magic "AB" a 0x8000 e avvierà la cartuccia.
      //cpu.reset();   // PC = 0x0000

        Serial.println("Z80 reset, avvio BIOS MSX...");
        Serial.printf("ROM: %s  mapper: %d  banchi: %d\n",
                      loader.getROMName(), (int)loader.getMapper(), loader.getNumBanchi());
               
        Serial.println("Game started!");
        
        MSXloop();
    }
    
    delay(10);
    yield();

}

void loop() {

      switch (currentState) {
        case STATE_MENU:
            handleMenu();
            break;
            
        case STATE_BASIC:
            handleBasic();
            break;
            
        case STATE_GAME:
            handleGameBrowser();
            break;

        case STATE_BIOS:
            break;
      } 

}

void handleBasic() {
  SPI1.end();
  delay(100);
  resetAllDMA();
  cleanupTFT();
  delay(100);
  MSXsetup();
  MSXloop();
}

void MSXsetup() {
    // Ferma core1 se già in esecuzione
    multicore_reset_core1();
    delay(10);

    memset(ram, 0xFF, sizeof(ram));
    Serial.printf("RAM: %d bytes @ 0x8000-0xFFFF\n", sizeof(ram));

    Serial.printf("ROM: %d bytes in flash\n", MSX_ROM_SIZE);
    if (MSX_ROM_SIZE < 32768) {
        Serial.println("WARNING: ROM < 32KB, emulazione potrebbe non funzionare");
    }

    Serial.println("Init display...");
    tft.init();
    tft.initDMA();
    tft.setRotation(1);
    tft.setSwapBytes(true);
    tft.fillScreen(TFT_BLACK);

    Serial.println("Init TMS9918...");
    vdp.reset();
    vdp.begin(&tft);
    vdp.setVerticalOffset(0);
    Serial.println("VDP display forced ON");

    Serial.println("Init AY-3-8910...");
    psg.begin();

    Serial.println("Init PS/2 keyboard...");
    ps2.begin();
    delay(200);
    while (ps2.available()) ps2.read();
    msxKeyboard.begin(&ps2);

    // setup reset button
    pinMode(REBOOT_BUTTON_PIN, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(REBOOT_BUTTON_PIN), 
                    rebootPicoISR, 
                    FALLING);  // trigger su pressione (LOW)

    Serial.println("Init Z80...");
    cpu.begin(memRead, memWrite, ioRead, ioWrite);
    cpu.reset();

    Serial.println("Starting core1 display task...");
    vdp.startDisplayCore();

    Serial.println("MSX1 running!\n");
    lastFrameUs = micros();
}



// ============================================================================
// LOOP PRINCIPALE (Core0)
// ============================================================================

void MSXloop() {

    static const uint32_t TARGET_US = 16667;  // 60 fps
    static uint32_t lastFrameUs = micros();

    while (true) {
        // JOYSTICK (invariato)
        uint8_t joy1 = joystick1 ? joystick1->readDebounced() : 0xFF;
        uint8_t joy2 = joystick2 ? joystick2->readDebounced() : 0xFF;
        psg.setPortA(joy1);
        psg.setPortB(joy2);

        vdp.prepareSpriteList();

        // DISPLAY ATTIVO (192 linee)
        for (int line = 0; line < ACTIVE_LINES; line++) {
            int cyclesRun = 0;
            while (cyclesRun < CYCLES_PER_LINE) {
                cyclesRun += cpu.step();
                // verifica interrupt dopo ogni istruzione
                if (vdp.getInterruptFlag() && cpu.IFF1) {
                    cpu.triggerINT(0xFF);
                    vdp.clearInterruptFlag();
                }
            }
            vdp.renderScanline(line);
        }

        // VBLANK
        vdp.signalVBlank();

        // BLANKING (linee rimanenti)
        for (int line = 0; line < (SCANLINES_FRAME - ACTIVE_LINES); line++) {
            int cyclesRun = 0;
            while (cyclesRun < CYCLES_PER_LINE) {
                cyclesRun += cpu.step();
                // --- stessa verifica anche durante il blanking ---
                if (vdp.getInterruptFlag() && cpu.IFF1) {
                    cpu.triggerINT(0xFF);
                }
            }
        }

        vdp.pushFrameToDisplay();
        msxKeyboard.update();
        psg.update();

        // THROTTLE con audio
        const uint32_t frameEnd = lastFrameUs + TARGET_US;
        while ((int32_t)(micros() - frameEnd) < 0) {
            psg.update();
        }
        lastFrameUs = frameEnd;
    }
}