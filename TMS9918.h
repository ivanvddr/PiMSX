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
 */

#ifndef TMS9918_H
#define TMS9918_H

#include <Arduino.h>
#include <TFT_eSPI.h>
#include "pico/multicore.h"
#include "hardware/dma.h"

// ============================================================================
// DIMENSIONI
// ============================================================================

#define SCREEN_WIDTH    256
#define SCREEN_HEIGHT   192
#define DISPLAY_WIDTH   320
#define DISPLAY_HEIGHT  240
#define OFFSET_X        ((DISPLAY_WIDTH - SCREEN_WIDTH) / 2)
#define OFFSET_Y_DEFAULT  0
#define BUFFER_SIZE     (SCREEN_WIDTH * SCREEN_HEIGHT / 2)
//#define BLOCK_HEIGHT    8
#define BLOCK_HEIGHT    48

// ============================================================================
// TIPI
// ============================================================================

enum VideoMode {
    MODE_TEXT        = 0,
    MODE_GRAPHICS_I  = 1,
    MODE_GRAPHICS_II = 2,
    MODE_MULTICOLOR  = 3
};

struct Sprite {
    uint8_t y;
    uint8_t x;
    uint8_t pattern;
    uint8_t color;
};

// ============================================================================
// CLASSE TMS9918
// ============================================================================

class TMS9918 {
public:
    TMS9918();

    // Inizializzazione
    void begin(TFT_eSPI* tft);
    void reset();

    // Offset verticale
    void setVerticalOffset(uint8_t offsetY) { displayOffsetY = offsetY; }

    // Avvia task display su core1
    void startDisplayCore();

    // Interfaccia I/O Z80
    void    writeData(uint8_t value);       // Port 0x98
    void    writeAddress(uint8_t value);    // Port 0x99
    uint8_t readData();                     // Port 0x98
    uint8_t readStatus();                   // Port 0x99

    // Rendering
    void renderFrame();
    void renderScanline(int line);
    void prepareSpriteList();
    
    // VBlank e sincronizzazione
    void signalVBlank();
    void pushFrameToDisplay();
    inline void clearVBlank() { vblank = false; }

    // Getters
    bool      getVBlank()         const { return vblank; }
    bool      getInterruptFlag()  const { return interruptFlag; }
    void      clearInterruptFlag()      { interruptFlag = false; }
    VideoMode getVideoMode()      const { return currentMode; }
    uint32_t  getFrameCount()     const { return frameCount; }
    bool      isDisplayBusy()     const { return displayBusy; }
    uint8_t*  getVRAM()                 { return vram; }
    uint8_t   getRegister(uint8_t reg) const { return (reg < 8) ? registers[reg] : 0; }
    
    inline bool isInterruptEnabled() const { return (registers[1] & 0x20) != 0; }
    inline uint8_t* getFrameBuffer() { return frameBuffer[renderBufferIdx]; }

    // Setter pixel 4-bit packed
    inline void setPixel4bit(uint8_t* buffer, int x, int y, uint8_t color) {
        if ((unsigned)x >= SCREEN_WIDTH || (unsigned)y >= SCREEN_HEIGHT) return;
        int offset = (y * SCREEN_WIDTH + x) >> 1;
        if (x & 1) {
            buffer[offset] = (buffer[offset] & 0xF0) | (color & 0x0F);
        } else {
            buffer[offset] = (buffer[offset] & 0x0F) | ((color & 0x0F) << 4);
        }
    }

    uint32_t getDisplayFrameCount() const { return displayFrameCount; }
    void resetDisplayFrameCount() { displayFrameCount = 0; }

    // Messaggio a schermo (es. "JOYSTICK ON PORT 1"), disegnato da core1 nella fascia
    // libera sotto l'immagine. Chiamabile da core0; il testo viene copiato.
    void postMessage(const char* text, uint32_t durationMs);

    inline void forceVBlank() {
        statusRegister |= 0x80;
        if (registers[1] & 0x20) {
            interruptFlag = true;
        }
    };

private:
    // Hardware state
    uint8_t  vram[16384];       // 16 KB VRAM
    uint8_t  registers[8];      // 8 registri VDP
    uint8_t  statusRegister;
    uint16_t addressRegister;
    uint8_t  addressLatch;
    bool     firstByte;
    uint8_t  readBuffer;

    VideoMode currentMode;
    bool      vblank;
    bool      interruptFlag;
    uint32_t  frameCount;
    int       currentScanline;

    Sprite  spriteCache[32];
    int     spriteCacheCount;

    // Dual frame buffer
    uint8_t  frameBuffer[2][BUFFER_SIZE] __attribute__((aligned(4)));
    volatile uint8_t renderBufferIdx;
    volatile uint8_t displayBufferIdx;
    volatile bool    displayBusy;
    volatile bool    frameReady;
    volatile uint32_t displayFrameCount=0;

    // Display
    TFT_eSPI* tft;
    uint8_t   displayOffsetY;
    uint16_t  palette[16];

    uint8_t pairLUT[4][16][16];
    void initPairLUT();   // chiamata da begin()

    // DMA
    int dmaChannel;

    // LUT espansione 4bit→RGB565
    uint32_t pixelPairs[256] __attribute__((aligned(1024)));

    // Indirizzi tabelle VRAM
    inline uint16_t getNameTableAddress()            const { return (registers[2] & 0x0F) << 10; }
    inline uint16_t getColorTableAddress()           const { return (registers[3] & 0xFF) << 6; }
    inline uint16_t getPatternTableAddress()         const { return (registers[4] & 0x07) << 11; }
    inline uint16_t getSpriteAttributeTableAddress() const { return (registers[5] & 0x7F) << 7; }
    inline uint16_t getSpritePatternTableAddress()   const { return (registers[6] & 0x07) << 11; }

    // Rendering
    void updateVideoMode();
    
    void renderTextMode(uint8_t* buffer);
    void renderGraphicsIMode(uint8_t* buffer);
    void renderGraphicsIIMode(uint8_t* buffer);
    void renderMulticolorMode(uint8_t* buffer);
    void renderSprites(uint8_t* buffer);

    void renderScanlineText(uint8_t* buffer, int line);
    void renderScanlineGraphicsI(uint8_t* buffer, int line);
    void renderScanlineGraphicsII(uint8_t* buffer, int line);
    void renderScanlineMulticolor(uint8_t* buffer, int line);

    // Sprite engine
    void processSprites(Sprite* sprites, int& spriteCount);
    void renderSpriteLine(uint8_t* buffer, int line, Sprite* sprites, int spriteCount);
    bool checkSpriteCollision();

    // Messaggio a schermo (scritto da core0, letto da core1)
    volatile char     msgText[32] = {0};
    volatile uint32_t msgDurationMs = 0;
    volatile uint32_t msgSeq = 0;
    uint32_t msgShownSeq = 0;      // solo core1
    uint32_t msgUntilMs = 0;       // solo core1
    bool     msgVisible = false;   // solo core1
    void serviceMessage();         // core1
    void drawMessage(const char* text);

    // Core1 display task
    static void core1Entry();
    void        displayTask();
    void        updateDisplay(uint8_t bufferIdx);
    void        clearBorders();

    // LUT helpers
    void initLookupTable();
    void expand4to16Block(uint8_t* src, uint16_t* dst, int y, int height);
    void expand4to16(uint8_t* src, uint16_t* dst, int pixels);

    // Singleton per core1
    static TMS9918* instance;
};

#endif // TMS9918_H