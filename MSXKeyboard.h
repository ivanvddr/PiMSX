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
 *
 * Layout: definire MSX_LAYOUT_IT o MSX_LAYOUT_US nel file .ino
 * PRIMA di qualsiasi #include, oppure nei build flags.
 *
 * Esempio nel .ino:
 *   #define MSX_LAYOUT_IT
 *   #include "MSXKeyboard.h"
 *
 * Matrice MSX International:
 *        bit7   bit6   bit5   bit4   bit3   bit2   bit1   bit0
 * Row 0:  7      6      5      4      3      2      1      0
 * Row 1:  ;      ]      [      \      =      -      9      8
 * Row 2:  B      A     DEAD    /      .      ,      `      '
 * Row 3:  J      I      H      G      F      E      D      C
 * Row 4:  R      Q      P      O      N      M      L      K
 * Row 5:  Z      Y      X      W      V      U      T      S
 * Row 6:  F3     F2     F1    CODE   CAPS  GRAPH   CTRL  SHIFT
 * Row 7: RET    SEL     BS    STOP   TAB    ESC     F5     F4
 * Row 8:  →      ↓      ↑      ←     DEL    INS    HOME   SPACE
 */

#ifndef MSXKEYBOARD_H
#define MSXKEYBOARD_H

#include <Arduino.h>
#include "PS2Keyboard.h"

#if !defined(MSX_LAYOUT_IT) && !defined(MSX_LAYOUT_US)
  #define MSX_LAYOUT_US
#endif

#define MSX_ROWS 11

// Numero di frame per cui un tasto virtuale rimane premuto
// 4 frame = ~66ms a 60Hz: abbastanza per il BIOS
#define VKEY_PRESS_FRAMES  4

// Numero massimo di tasti virtuali contemporanei
#define MAX_VIRTUAL_KEYS   4

struct PS2toMSX {
    uint8_t ps2code;
    bool    extended;
    uint8_t msxRow;
    uint8_t msxBit;
};

// Tasto virtuale: viene premuto per VKEY_PRESS_FRAMES frame e poi rilasciato
struct VirtualKey {
    uint8_t  msxRow;
    uint8_t  msxBit;
    uint8_t  framesLeft;   // 0 = inattivo
};

class MSXKeyboard {
public:
    MSXKeyboard();
    void    begin(PS2Keyboard* ps2);

    // Chiamare ogni frame
    // Gestisce sia i byte PS/2 che il decremento dei tasti virtuali
    void    update();

    void    selectRow(uint8_t row);
    uint8_t readColumn();
    
    // Legge lo stato del tasto INSERT (per modalità insert/overwrite)
    bool    isInsertMode() const { return _insertMode; }

    void    writePortC(uint8_t value);
    void    setPortCBit(uint8_t bit, uint8_t set);
    uint8_t getPortC();

private:
    PS2Keyboard* _ps2;
    uint8_t      _selectedRow;
    uint8_t      _matrix[MSX_ROWS];
    bool         _extendedCode;
    bool         _breakCode;
    bool         _insertMode;     // true = insert, false = overwrite

    uint8_t _portC = 0;

    // Tasti virtuali
    VirtualKey   _vkeys[MAX_VIRTUAL_KEYS];

    void processCode(uint8_t code);
    void applyKey(uint8_t ps2code, bool extended, bool pressed);

    // Preme un tasto virtuale per VKEY_PRESS_FRAMES frame
    void pressVirtualKey(uint8_t row, uint8_t bit, uint8_t slot);
    
    // Rilascia immediatamente un tasto virtuale
    void releaseVirtualKey(uint8_t slot);

    // Aggiorna i tasti virtuali (decrementa contatori, rilascia se scaduti)
    void updateVirtualKeys();

    static const PS2toMSX keyMapUS[];
    static const int      keyMapUSSize;

#ifdef MSX_LAYOUT_IT
    static const PS2toMSX keyMapIT[];
    static const int      keyMapITSize;
#endif
};

#endif // MSXKEYBOARD_H