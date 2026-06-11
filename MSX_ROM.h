/*
 * MSX_ROM.h - Dichiarazione ROM MSX1 in flash
 *
 * La ROM deve essere fornita dall'utente per rispettare il copyright.
 * Il file MSX_ROM.cpp contiene l'array const con i byte della ROM.
 *
 * Come ottenere la ROM:
 *   1. Estrarre il BIOS dal proprio MSX fisico tramite dump seriale
 *   2. Usare il BIOS del progetto open-source C-BIOS (https://cbios.sourceforge.net)
 *      che è liberamente redistribuibile
 *
 * Layout memoria MSX1:
 *   0x0000-0x7FFF  BIOS + BASIC  (32KB totali)
 *     0x0000-0x3FFF  MSX BIOS      (16KB)
 *     0x4000-0x7FFF  MSX BASIC     (16KB)
 *
 * Come generare MSX_ROM.cpp da un file binario:
 *   xxd -i msx_bios.rom | sed 's/unsigned char/const uint8_t/; s/unsigned int/const uint32_t/' > MSX_ROM.cpp
 *
 *   oppure con Python:
 *   python3 -c "
 *   data = open('msx_bios.rom','rb').read()
 *   print('#include \"MSX_ROM.h\"')
 *   print('const uint8_t msxROM[] = {')
 *   print(','.join(f'0x{b:02X}' for b in data))
 *   print('};')
 *   print(f'const uint32_t MSX_ROM_SIZE = {len(data)};')
 *   " > MSX_ROM.cpp
 *
 * IMPORTANTE: l'array deve risiedere SOLO in flash (non copiato in RAM).
 * Su RP2040/Arduino-Pico, variabili const nel namespace globale
 * vengono automaticamente mantenute in flash (XIP).
 * Non usare PROGMEM (sintassi AVR) — non serve qui.
 *
 * Dimensioni attese:
 *   MSX_ROM_SIZE == 32768  (32KB: BIOS 16KB + BASIC 16KB)
 *
 * Se si usa solo C-BIOS (senza BASIC proprietario):
 *   - cbios_main_msx1.rom  = 32KB (slot 0 pagine 0+1)
 *   - C-BIOS non include BASIC completo ma avvia l'emulatore correttamente
 */

#ifndef MSX_ROM_H
#define MSX_ROM_H

#include <Arduino.h>

// Array ROM dichiarato in MSX_ROM.cpp (in flash, non RAM)
extern const uint8_t  msxROM[];
extern const uint32_t MSX_ROM_SIZE;

#endif // MSX_ROM_H
