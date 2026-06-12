/*
 * MSX_ROM.cpp - Placeholder ROM MSX1
 *
 * SOSTITUIRE QUESTO FILE con la ROM reale.
 *
 * Opzione 1 — C-BIOS (open source, raccomandato):
 *   Scarica da: https://cbios.sourceforge.net/
 *   File: cbios_main_msx1.rom (32768 byte)
 *   Genera con:
 *     python3 rom2cpp.py cbios_main_msx1.rom > MSX_ROM.cpp
 *
 * Opzione 2 — ROM proprietaria MSX:
 *   Usa solo su hardware di tua proprietà.
 *   Stessa procedura di conversione.
 *
 * Script rom2cpp.py:
 * ─────────────────────────────────────────────
 * import sys
 * data = open(sys.argv[1],'rb').read()
 * print('#include "MSX_ROM.h"')
 * print('const uint8_t msxROM[] = {')
 * rows = [data[i:i+16] for i in range(0, len(data), 16)]
 * for row in rows:
 *     print('  ' + ', '.join(f'0x{b:02X}' for b in row) + ',')
 * print('};')
 * print(f'const uint32_t MSX_ROM_SIZE = {len(data)};')
 * ─────────────────────────────────────────────
 *
 * Questo stub contiene uno scheletro minimo che esegue un loop
 * infinito a 0x0000 per permettere la compilazione senza ROM reale.
 * Ovviamente non avvierà MSX-BASIC.
 */

#include "MSX_ROM.h"

// ROM stub: salta a 0x0000 (JP 0x0000 = C3 00 00) in loop
// Riempie 32KB con 0xFF (pattern "empty ROM")
// Il byte 0x00 = NOP, 0xC3 = JP nn
const uint8_t msxROM[32768] = {
    // 0x0000: DI (disable interrupts)
    0xF3,
    // 0x0001: JP 0x0000 — loop infinito
    0xC3, 0x00, 0x00,
    // Resto: 0xFF (empty flash pattern)
    // (il compilatore riempie con 0 gli elementi non specificati,
    //  ma per una ROM "empty" 0xFF sarebbe più realistico —
    //  usiamo 0x00/NOP che è ugualmente sicuro per il loop)
};

const uint32_t MSX_ROM_SIZE = sizeof(msxROM);