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

#include "TMS9918.h"

#define WRITE_SPR_PIXEL(x_)  do {                                    \
    const int _x = (x_);                                             \
    if ((unsigned)_x < (unsigned)SCREEN_WIDTH) {                     \
        const int _off = (line * SCREEN_WIDTH + _x) >> 1;            \
        if (_x & 1) buffer[_off] = (buffer[_off] & 0xF0) | color;   \
        else        buffer[_off] = (buffer[_off] & 0x0F) | (color << 4); \
    }                                                                 \
} while(0)

// ============================================================================
// SINGLETON
// ============================================================================

TMS9918* TMS9918::instance = nullptr;

// ============================================================================
// PALETTE MSX STANDARD (RGB888)
// ============================================================================

static const uint32_t MSX_PALETTE[16] = {
    0x000000, // 0: Transparent → Black
    0x000000, // 1: Black
    0x3EB849, // 2: Medium Green
    0x74D07D, // 3: Light Green
    0x5955E0, // 4: Dark Blue
    0x8076F1, // 5: Light Blue
    0xB95E51, // 6: Dark Red
    0x65DBEF, // 7: Cyan
    0xDB6559, // 8: Medium Red
    0xFF897D, // 9: Light Red
    0xCCC35E, // A: Dark Yellow
    0xDED087, // B: Light Yellow
    0x3AA241, // C: Dark Green
    0xB766B5, // D: Magenta
    0xCCCCCC, // E: Gray
    0xFFFFFF  // F: White
};

// ============================================================================
// COSTRUTTORE
// ============================================================================

TMS9918::TMS9918() {
    instance       = this;
    tft            = nullptr;
    displayOffsetY = OFFSET_Y_DEFAULT;
    dmaChannel     = -1;
    reset();
}

// ============================================================================
// INIZIALIZZAZIONE
// ============================================================================
void TMS9918::initPairLUT() {
    // Precomputa tutte le 1024 combinazioni possibili.
    // pairLUT[bits][fg][bg]:
    //   bit 1 = pixel sinistro  (0=bg, 1=fg)
    //   bit 0 = pixel destro
    //   output = (pixel_sx << 4) | pixel_dx
    for (int bits = 0; bits < 4; bits++)
        for (int f = 0; f < 16; f++)
            for (int b = 0; b < 16; b++)
                pairLUT[bits][f][b] =
                    (uint8_t)((((bits >> 1) & 1) ? f : b) << 4) |
                    (uint8_t)( ((bits      & 1)) ? f : b);
}

// ============================================================================
// BEGIN
// ============================================================================

void TMS9918::begin(TFT_eSPI* tftPtr) {
    tft = tftPtr;

    // Converti palette MSX RGB888 → RGB565
    for (int i = 0; i < 16; i++) {
        uint32_t rgb = MSX_PALETTE[i];
        uint8_t r = (rgb >> 16) & 0xFF;
        uint8_t g = (rgb >>  8) & 0xFF;
        uint8_t b =  rgb        & 0xFF;
        palette[i] = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
    }

    initPairLUT();  
    initLookupTable();

    dmaChannel = dma_claim_unused_channel(true);

    Serial.printf("TMS9918: OFFSET_X=%d OFFSET_Y=%d\n", OFFSET_X, displayOffsetY);
}

// ============================================================================
// RESET
// ============================================================================

void TMS9918::reset() {
    memset(vram,          0, sizeof(vram));
    memset(registers,     0, sizeof(registers));
    memset(frameBuffer[0], 0, BUFFER_SIZE);
    memset(frameBuffer[1], 0, BUFFER_SIZE);
    memset(pixelPairs,    0, sizeof(pixelPairs));

    statusRegister   = 0;
    addressRegister  = 0;
    addressLatch     = 0;
    firstByte        = true;
    readBuffer       = 0;

    currentMode      = MODE_GRAPHICS_I;
    vblank           = false;
    interruptFlag    = false;
    frameCount       = 0;
    currentScanline  = 0;

    renderBufferIdx  = 0;
    displayBufferIdx = 1;
    displayBusy      = false;
    frameReady       = false;
}

// ============================================================================
// CORE1 — DISPLAY TASK
// ============================================================================

void TMS9918::startDisplayCore() {
    multicore_launch_core1(core1Entry);
    delay(100);
    Serial.println("TMS9918: core1 display task avviato");
}

void TMS9918::core1Entry() {
    if (instance) instance->displayTask();
}

void TMS9918::displayTask() {
    Serial.println("[Core1] Display task running");

    while (true) {
        if (multicore_fifo_rvalid()) {
            uint32_t msg      = multicore_fifo_pop_blocking();
            uint8_t  bufferIdx = (uint8_t)(msg & 0xFF);

            displayBusy = true;
            updateDisplay(bufferIdx);
            serviceMessage();
            displayBusy = false;
            frameReady  = false;
        } else {
            serviceMessage();
            tight_loop_contents();
        }
    }
}

// ============================================================================
// MESSAGGI A SCHERMO (scritti da core0, disegnati da core1)
// ============================================================================

void TMS9918::postMessage(const char* text, uint32_t durationMs) {
    size_t i = 0;
    for (; text[i] && i < sizeof(msgText) - 1; i++) {
        msgText[i] = text[i];
    }
    msgText[i] = 0;
    msgDurationMs = durationMs;
    __sync_synchronize();          // testo visibile a core1 prima del nuovo numero di sequenza
    msgSeq = msgSeq + 1;
}

void TMS9918::serviceMessage() {
    const uint32_t seq = msgSeq;
    if (seq != msgShownSeq) {
        __sync_synchronize();
        char text[sizeof(msgText)];
        for (size_t i = 0; i < sizeof(text); i++) {
            text[i] = msgText[i];
        }
        text[sizeof(text) - 1] = 0;
        msgShownSeq = seq;
        drawMessage(text);
        msgUntilMs = millis() + msgDurationMs;
        msgVisible = true;
    } else if (msgVisible && (int32_t)(millis() - msgUntilMs) >= 0) {
        drawMessage(nullptr);      // cancella
        msgVisible = false;
    }
}

void TMS9918::drawMessage(const char* text) {
    // Fascia libera sotto l'immagine MSX (192 righe su 240)
    const int y0 = displayOffsetY + SCREEN_HEIGHT;
    const int h  = DISPLAY_HEIGHT - y0;
    if (h < 16) {
        return;                    // nessuno spazio libero: niente messaggio
    }
    tft->dmaWait();
    tft->fillRect(0, y0, DISPLAY_WIDTH, h, TFT_BLACK);
    if (text && text[0]) {
        tft->setTextColor(TFT_YELLOW, TFT_BLACK);
        tft->setTextSize(2);
        tft->setTextDatum(MC_DATUM);
        tft->drawString(text, DISPLAY_WIDTH / 2, y0 + h / 2);
        tft->setTextDatum(TL_DATUM);
        tft->setTextSize(1);
    }
}

// ============================================================================
// UPDATE DISPLAY
// ============================================================================

void TMS9918::clearBorders() {
    tft->fillRect(0,                     displayOffsetY,
                  OFFSET_X,             SCREEN_HEIGHT, TFT_BLACK);
    tft->fillRect(OFFSET_X + SCREEN_WIDTH, displayOffsetY,
                  OFFSET_X,             SCREEN_HEIGHT, TFT_BLACK);
}

void TMS9918::updateDisplay(uint8_t bufferIdx) {
    displayFrameCount++;
    uint8_t* src = frameBuffer[bufferIdx];
    static uint16_t rgbBuffer[SCREEN_WIDTH * BLOCK_HEIGHT];
    static bool bordersCleared = false;

    // Assicura che il DMA del frame precedente sia completato
    // PRIMA di acquisire il bus SPI
    tft->dmaWait();
    
    tft->startWrite();

    if (!bordersCleared) {
        clearBorders();
        bordersCleared = true;
    }

    for (int y = 0; y < SCREEN_HEIGHT; y += BLOCK_HEIGHT) {
        expand4to16Block(src, rgbBuffer, y, BLOCK_HEIGHT);
        tft->setAddrWindow(OFFSET_X, displayOffsetY + y, SCREEN_WIDTH, BLOCK_HEIGHT);
        tft->pushPixelsDMA(rgbBuffer, SCREEN_WIDTH * BLOCK_HEIGHT);
        tft->dmaWait();      // ← aspetta completamento di QUESTO blocco
                              //    prima di sovrascrivere rgbBuffer
    }

    tft->endWrite();
}

// ============================================================================
// LUT: ESPANSIONE 4-BIT → RGB565
// ============================================================================

void TMS9918::initLookupTable() {
    for (int i = 0; i < 256; i++) {
        uint8_t  p0 = (i >> 4) & 0x0F;
        uint8_t  p1 =  i       & 0x0F;
        uint16_t c0 = palette[p0];
        uint16_t c1 = palette[p1];
        pixelPairs[i] = ((uint32_t)c1 << 16) | c0;
    }
}

void TMS9918::expand4to16Block(uint8_t* src, uint16_t* dst, int y, int height) {
    for (int line = 0; line < height; line++) {
        uint32_t* dst32  = (uint32_t*)(dst + line * SCREEN_WIDTH);
        int       srcOff = ((y + line) * SCREEN_WIDTH) >> 1;

        for (int x = 0; x < SCREEN_WIDTH / 2; x++) {
            dst32[x] = pixelPairs[src[srcOff + x]];
        }
    }
}

void TMS9918::expand4to16(uint8_t* src, uint16_t* dst, int pixels) {
    uint32_t* dst32 = (uint32_t*)dst;
    for (int i = 0; i < pixels / 2; i++) {
        dst32[i] = pixelPairs[src[i]];
    }
}

// ============================================================================
// I/O INTERFACE Z80
// ============================================================================

void TMS9918::writeData(uint8_t value) {
    vram[addressRegister & 0x3FFF] = value;
    readBuffer = value;
    addressRegister = (addressRegister + 1) & 0x3FFF;
    firstByte = true;  // ← come il TypeScript: reset latch su ogni data access
}

void TMS9918::writeAddress(uint8_t value) {
    if (firstByte) {
        addressLatch = value;
        firstByte = false;
    } else {
        if (value & 0x80) {
            uint8_t reg    = value & 0x07;
            uint8_t oldVal = registers[reg];
            registers[reg] = addressLatch;

            if (reg <= 1) updateVideoMode();

            // --- FIX: aggiorna interruptFlag ogni volta che cambia il registro 1 ---
            if (reg == 1) {
                // interruptFlag = (IE bit) AND (VBlank flag attivo)
                interruptFlag = (registers[1] & 0x20) && (statusRegister & 0x80);
            }

            // Log solo R5/R6 (SAT/SPT): cambiano durante gameplay e sono critici
            if (reg == 5 || reg == 6) {
                Serial.printf("[VDP] R%d: 0x%02X → 0x%02X\n", reg, oldVal, addressLatch);
            }
        } else {
            addressRegister = ((value & 0x3F) << 8) | addressLatch;
            if (!(value & 0x40)) {
                // Modalità lettura VRAM: pre-fetch primo byte
                readBuffer      = vram[addressRegister & 0x3FFF];
                addressRegister = (addressRegister + 1) & 0x3FFF;
            }
        }
        firstByte = true;
    }
}

uint8_t TMS9918::readData() {
    uint8_t value = readBuffer;
    readBuffer = vram[addressRegister & 0x3FFF];
    addressRegister = (addressRegister + 1) & 0x3FFF;
    firstByte = true;  // ← stesso
    return value;
}

uint8_t TMS9918::readStatus() {
    uint8_t value = statusRegister;
    statusRegister = 0;
    interruptFlag = false;   // ← già presente
    firstByte = true;
    return value;
}

// ============================================================================
// VIDEO MODE
// ============================================================================

void TMS9918::updateVideoMode() {
    uint8_t m1 = (registers[1] >> 4) & 1;  // bit4 R1 — Text
    uint8_t m2 = (registers[1] >> 3) & 1;  // bit3 R1 — Multicolor
    uint8_t m3 = (registers[0] >> 1) & 1;  // bit1 R0 — Graphics II

    VideoMode prev = currentMode;

    if      ( m1 && !m2 && !m3) currentMode = MODE_TEXT;
    else if (!m1 && !m2 &&  m3) currentMode = MODE_GRAPHICS_II;  // M3 = GrII
    else if (!m1 &&  m2 && !m3) currentMode = MODE_MULTICOLOR;   // M2 = Multi
    else if (!m1 && !m2 && !m3) currentMode = MODE_GRAPHICS_I;
    else                        currentMode = MODE_GRAPHICS_I;   // combinazioni non standard

    if (currentMode != prev) {
        Serial.printf("[VDP] mode → %d (M1=%d M2=%d M3=%d)\n",
                      (int)currentMode, m1, m2, m3);
    }
}

// ============================================================================
// VBLANK E PUSH FRAME
// ============================================================================

void TMS9918::signalVBlank() {
    vblank         = true;
    firstByte      = true;
    statusRegister |= 0x80;
    // Aggiorna interruptFlag in base allo stato attuale di IE
    interruptFlag = (registers[1] & 0x20) && (statusRegister & 0x80);
}

void TMS9918::pushFrameToDisplay() {
    if (displayBusy || !multicore_fifo_wready()) return;

    static int pushCount = 0;
    if (++pushCount <= 5) {
        Serial.printf("pushFrame: busy=%d fifoReady=%d frameCount=%lu\n",
                      (int)displayBusy, 
                      (int)multicore_fifo_wready(),
                      frameCount);
    }

    displayBufferIdx = renderBufferIdx;
    renderBufferIdx  = 1 - renderBufferIdx;
    frameReady       = true;

    memset(frameBuffer[renderBufferIdx], 0, BUFFER_SIZE);
    multicore_fifo_push_blocking(displayBufferIdx);
}

// ============================================================================
// RENDERING PER SCANLINE
// ============================================================================

void TMS9918::renderScanline(int line) {
    if (line < 0 || line >= SCREEN_HEIGHT) return;
    currentScanline = line;
    uint8_t* buffer = frameBuffer[renderBufferIdx];

    // Schermo spento (BL bit R1): riempi con backdrop
    if (!(registers[1] & 0x40)) {
        uint8_t bg = registers[7] & 0x0F;
        uint8_t color = bg;
        for (int x = 0; x < SCREEN_WIDTH; x++) {
            WRITE_SPR_PIXEL(x);
        }
        return;
    }

    switch (currentMode) {
        case MODE_TEXT:        renderScanlineText(buffer, line);       break;
        case MODE_GRAPHICS_I:  renderScanlineGraphicsI(buffer, line);  break;
        case MODE_GRAPHICS_II: renderScanlineGraphicsII(buffer, line); break;
        case MODE_MULTICOLOR:  renderScanlineMulticolor(buffer, line); break;
    }

    // Sprite su tutti i modi tranne Text
    if (currentMode != MODE_TEXT) {
        renderSpriteLine(buffer, line, spriteCache, spriteCacheCount);
    }

    if (line == SCREEN_HEIGHT - 1) frameCount++;
}


void TMS9918::prepareSpriteList() {
    processSprites(spriteCache, spriteCacheCount);
}

// ============================================================================
// TEXT MODE
// ============================================================================

void TMS9918::renderScanlineText(uint8_t* buffer, int line) {
    uint16_t nameTable = getNameTableAddress();
    uint16_t patternTable = getPatternTableAddress();
    uint8_t fgColor = (registers[7] >> 4) & 0x0F;
    uint8_t bgColor = registers[7] & 0x0F;
    
    // Bordo sinistro (8 pixel)
    uint8_t color = bgColor;
    for (int x = 0; x < 8; x++) {
        WRITE_SPR_PIXEL(x);
    }
    
    int ty = line >> 3;
    int py = line & 7;
    
    for (int tx = 0; tx < 40; tx++) {
        uint8_t charIdx = vram[(nameTable + ty * 40 + tx) & 0x3FFF];
        uint8_t pattern = vram[(patternTable + (charIdx << 3) + py) & 0x3FFF];
        
        for (int px = 0; px < 6; px++) {
            color = (pattern & (0x80 >> px)) ? fgColor : bgColor;
            WRITE_SPR_PIXEL(8 + tx * 6 + px);
        }
    }
    
    // Bordo destro (8 pixel)
    color = bgColor;
    for (int x = 8 + 240; x < SCREEN_WIDTH; x++) {
        WRITE_SPR_PIXEL(x);
    }
}

// ============================================================================
// GRAPHICS MODE I
// ============================================================================

void TMS9918::renderScanlineGraphicsI(uint8_t* buffer, int line) {
    const uint16_t nameTable    = getNameTableAddress();
    const uint16_t patternTable = getPatternTableAddress();
    const uint16_t colorTable   = getColorTableAddress();
    const uint8_t  backdrop     = registers[7] & 0x0F;
    const int      ty           = line >> 3;   // line / 8
    const int      py           = line & 7;    // line % 8

    // Puntatore diretto alla prima coppia di pixel della riga
    // Ogni riga = 256 pixel = 128 byte nel buffer 4-bit packed
    uint8_t* out = buffer + ((line * SCREEN_WIDTH) >> 1);

    for (int tx = 0; tx < 32; tx++) {
        const uint8_t ch  = vram[(nameTable    + ty * 32 + tx)      & 0x3FFF];
        const uint8_t col = vram[(colorTable   + (ch >> 3))         & 0x3FFF];
        const uint8_t p   = vram[(patternTable + ch * 8 + py)       & 0x3FFF];

        // Colori effettivi: 0 → backdrop
        const uint8_t fg = ((col >> 4) & 0x0F) ? (col >> 4) & 0x0F : backdrop;
        const uint8_t bg = (col & 0x0F)         ? col & 0x0F         : backdrop;

        // Ogni tile = 8 pixel = 4 byte
        // LUT usa coppie di bit dal pattern byte (bit7-6, 5-4, 3-2, 1-0)
        uint8_t* t = out + tx * 4;
        t[0] = pairLUT[(p >> 6) & 3][fg][bg];  // pixel 0,1
        t[1] = pairLUT[(p >> 4) & 3][fg][bg];  // pixel 2,3
        t[2] = pairLUT[(p >> 2) & 3][fg][bg];  // pixel 4,5
        t[3] = pairLUT[(p >> 0) & 3][fg][bg];  // pixel 6,7
    }
}

// ============================================================================
// GRAPHICS MODE II (CORRETTO - basato su emulatore TS)
// ============================================================================

void TMS9918::renderScanlineGraphicsII(uint8_t* buffer, int line) {
    const uint16_t nameTable = getNameTableAddress();
    const uint16_t pgtBase   = (registers[4] & 0x04) << 11;
    const uint16_t ctBase    = (registers[3] & 0x80) << 6;
    const uint16_t pgtMask   = ((registers[4] & 0x03) << 8) | 0xFF;
    const uint16_t ctMask    = ((registers[3] & 0x7F) << 3) | 0x07;
    const uint8_t  backdrop  = registers[7] & 0x0F;
    const int      ty        = line >> 3;
    const int      py        = line & 7;

    uint8_t* out = buffer + ((line * SCREEN_WIDTH) >> 1);

    for (int tx = 0; tx < 32; tx++) {
        const uint16_t nameOff   = (uint16_t)(ty * 32 + tx);
        const uint8_t  ch        = vram[(nameTable + nameOff) & 0x3FFF];
        const uint16_t charIndex = (nameOff & 0x300) | ch;

        const uint8_t p   = vram[(pgtBase | ((charIndex & pgtMask) << 3) | py) & 0x3FFF];
        const uint8_t col = vram[(ctBase  | ((charIndex & ctMask)  << 3) | py) & 0x3FFF];

        const uint8_t fg = ((col >> 4) & 0x0F) ? (col >> 4) & 0x0F : backdrop;
        const uint8_t bg = (col & 0x0F)         ? col & 0x0F         : backdrop;

        uint8_t* t = out + tx * 4;
        t[0] = pairLUT[(p >> 6) & 3][fg][bg];
        t[1] = pairLUT[(p >> 4) & 3][fg][bg];
        t[2] = pairLUT[(p >> 2) & 3][fg][bg];
        t[3] = pairLUT[(p >> 0) & 3][fg][bg];
    }
}

// ============================================================================
// MULTICOLOR MODE
// ============================================================================

void TMS9918::renderScanlineMulticolor(uint8_t* buffer, int line) {
    const uint16_t nameTable    = getNameTableAddress();
    const uint16_t patternTable = getPatternTableAddress();
    const uint8_t  backdrop     = registers[7] & 0x0F;
    const int      ty           = line >> 3;
    const int      py           = line & 7;
    const int      patternY     = ((py >> 1) + ((ty & 3) << 1)) & 7;

    uint8_t* out = buffer + ((line * SCREEN_WIDTH) >> 1);

    for (int tx = 0; tx < 32; tx++) {
        const uint8_t ch = vram[(nameTable    + ty * 32 + tx) & 0x3FFF];
        const uint8_t p  = vram[(patternTable + ch * 8 + patternY) & 0x3FFF];

        const uint8_t c1 = ((p >> 4) & 0x0F) ? (p >> 4) & 0x0F : backdrop;
        const uint8_t c2 = (p & 0x0F)         ? p & 0x0F         : backdrop;

        // Metà sinistra (4 pixel) = colore c1 uniforme → (c1<<4)|c1
        // Metà destra  (4 pixel) = colore c2 uniforme → (c2<<4)|c2
        const uint8_t b1 = (c1 << 4) | c1;
        const uint8_t b2 = (c2 << 4) | c2;

        uint8_t* t = out + tx * 4;
        t[0] = b1;
        t[1] = b1;
        t[2] = b2;
        t[3] = b2;
    }
}

// ============================================================================
// SPRITE ENGINE
// ============================================================================

void TMS9918::processSprites(Sprite* sprites, int& spriteCount) {
    uint16_t attrTable = getSpriteAttributeTableAddress();
    spriteCount = 0;

    for (int i = 0; i < 32; i++) {
        uint8_t y = vram[(attrTable + i * 4) & 0x3FFF];

        // Terminatore: y=208 (0xD0) → fine lista sprite
        if (y == 0xD0) break;

        sprites[spriteCount].y       = y;
        sprites[spriteCount].x       = vram[(attrTable + i*4 + 1) & 0x3FFF];
        sprites[spriteCount].pattern = vram[(attrTable + i*4 + 2) & 0x3FFF];
        sprites[spriteCount].color   = vram[(attrTable + i*4 + 3) & 0x3FFF];
        spriteCount++;
        if (spriteCount >= 32) break;
    }
}

void TMS9918::renderSpriteLine(uint8_t* buffer, int line,
                               Sprite* sprites, int spriteCount) {
    uint16_t patternTable = getSpritePatternTableAddress();
    bool size16  = (registers[1] & 0x02) != 0;
    bool mag     = (registers[1] & 0x01) != 0;
    int  sprSize = size16 ? 16 : 8;
    int  pixSize = mag    ?  2 : 1;

    // 1) Raccolta: i primi 4 sprite che intersecano la riga (indice crescente).
    //    Il quinto imposta il flag 5S (bit 6) col suo numero e ferma la scansione.
    int sel[4]; int nSel = 0;
    for (int i = 0; i < spriteCount; i++) {
        Sprite& spr = sprites[i];
        int sprY = (int)spr.y + 1;
        if (spr.y > 0xD0) sprY -= 256;
        if (line < sprY || line >= sprY + sprSize * pixSize) continue;
        if (nSel >= 4) {
            if (!(statusRegister & 0x40))
                statusRegister = (statusRegister & 0xE0) | 0x40 | (uint8_t)i;
            break;
        }
        sel[nSel++] = i;
    }
    if (!nSel) return;

    // 2) Disegno in ORDINE INVERSO: lo sprite 0 (priorita' piu' alta) viene
    //    disegnato per ultimo e resta sopra. (Prima era il contrario: l'ultimo
    //    sprite vinceva.) 'occ' registra i pixel occupati per la COLLISIONE
    //    (flag C, bit 5): due sprite con pixel acceso sullo stesso punto, anche
    //    se di colore trasparente.
    uint8_t occ[SCREEN_WIDTH];
    memset(occ, 0, sizeof(occ));

    for (int k = nSel - 1; k >= 0; k--) {
        Sprite& spr = sprites[sel[k]];
        int sprY = (int)spr.y + 1;
        if (spr.y > 0xD0) sprY -= 256;

        uint8_t color = spr.color & 0x0F;
        bool earlyShift = (spr.color & 0x80) != 0;
        int  baseX      = (int)spr.x - (earlyShift ? 32 : 0);
        int relLine = line - sprY;
        int py      = relLine / pixSize;
        uint8_t patIdx = size16 ? (spr.pattern & 0xFC) : spr.pattern;

        int nHalf = size16 ? 2 : 1;
        for (int halfX = 0; halfX < nHalf; halfX++) {
            uint8_t patByte;
            if (size16) {
                int halfY = (py >= 8) ? 1 : 0;
                uint8_t actualPat = patIdx + halfY + halfX * 2;
                patByte = vram[(patternTable + (actualPat & 0xFF) * 8 + (py - halfY * 8)) & 0x3FFF];
            } else {
                patByte = vram[(patternTable + patIdx * 8 + py) & 0x3FFF];
            }
            int baseXQ = baseX + halfX * 8 * pixSize;
            for (int px = 0; px < 8; px++) {
                if (!(patByte & (0x80 >> px))) continue;
                for (int mx = 0; mx < pixSize; mx++) {
                    int sx = baseXQ + px * pixSize + mx;       // (non 'x' ne' '_x': nomi usati dalla macro)
                    if ((unsigned)sx >= (unsigned)SCREEN_WIDTH) continue;
                    if (occ[sx]) statusRegister |= 0x20;     // collisione
                    occ[sx] = 1;
                    if (color) { WRITE_SPR_PIXEL(sx); }
                }
            }
        }
    }
}

bool TMS9918::checkSpriteCollision() {
    return (statusRegister & 0x20) != 0;
}