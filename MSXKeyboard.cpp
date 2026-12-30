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
 * INSERT PS/2 (0x70 extended):
 *   Toggle modalità insert/overwrite. Lo stato viene letto dal BASIC
 *   tramite la porta I/O (bit 7 della porta 0xAB).
 *
 * STOP (break BASIC): ScrollLock PS/2 (0x7E) → r7b4
 *   Per interrompere un programma BASIC in esecuzione: CTRL+STOP
 *   (tieni premuto CTRL e premi ScrollLock)
 */

#include "MSXKeyboard.h"

// ============================================================================
// TABELLA US
// ============================================================================

const PS2toMSX MSXKeyboard::keyMapUS[] = {

    // ── Row 0: cifre 0-7
    { 0x45, false, 0, 0 },  // 0
    { 0x16, false, 0, 1 },  // 1
    { 0x1E, false, 0, 2 },  // 2
    { 0x26, false, 0, 3 },  // 3
    { 0x25, false, 0, 4 },  // 4
    { 0x2E, false, 0, 5 },  // 5
    { 0x36, false, 0, 6 },  // 6
    { 0x3D, false, 0, 7 },  // 7

    // ── Row 1: 8 9 - = \ [ ] ;
    { 0x3E, false, 1, 0 },  // 8
    { 0x46, false, 1, 1 },  // 9
    { 0x4E, false, 1, 2 },  // -
    { 0x55, false, 1, 3 },  // =
    { 0x5D, false, 1, 4 },  // backslash
    { 0x54, false, 1, 5 },  // [
    { 0x5B, false, 1, 6 },  // ]
    { 0x4C, false, 1, 7 },  // ;

    // ── Row 2: ' ` , . / (DEAD) A B
    { 0x52, false, 2, 0 },  // '
    { 0x0E, false, 2, 1 },  // `
    { 0x41, false, 2, 2 },  // ,
    { 0x49, false, 2, 3 },  // .
    { 0x4A, false, 2, 4 },  // /
    { 0x1C, false, 2, 6 },  // A
    { 0x32, false, 2, 7 },  // B

    // ── Row 3: C D E F G H I J
    { 0x21, false, 3, 0 },  // C
    { 0x23, false, 3, 1 },  // D
    { 0x24, false, 3, 2 },  // E
    { 0x2B, false, 3, 3 },  // F
    { 0x34, false, 3, 4 },  // G
    { 0x33, false, 3, 5 },  // H
    { 0x43, false, 3, 6 },  // I
    { 0x3B, false, 3, 7 },  // J

    // ── Row 4: K L M N O P Q R
    { 0x42, false, 4, 0 },  // K
    { 0x4B, false, 4, 1 },  // L
    { 0x3A, false, 4, 2 },  // M
    { 0x31, false, 4, 3 },  // N
    { 0x44, false, 4, 4 },  // O
    { 0x4D, false, 4, 5 },  // P
    { 0x15, false, 4, 6 },  // Q
    { 0x2D, false, 4, 7 },  // R

    // ── Row 5: S T U V W X Y Z
    { 0x1B, false, 5, 0 },  // S
    { 0x2C, false, 5, 1 },  // T
    { 0x3C, false, 5, 2 },  // U
    { 0x2A, false, 5, 3 },  // V
    { 0x1D, false, 5, 4 },  // W
    { 0x22, false, 5, 5 },  // X
    { 0x35, false, 5, 6 },  // Y
    { 0x1A, false, 5, 7 },  // Z

    // ── Row 6: SHIFT CTRL GRAPH CAPS CODE F1 F2 F3
    { 0x12, false, 6, 0 },  // SHIFT sinistro
    { 0x59, false, 6, 0 },  // SHIFT destro (stesso bit)
    { 0x14, false, 6, 1 },  // CTRL sinistro
    { 0x14, true,  6, 1 },  // CTRL destro (extended)
    { 0x11, false, 6, 2 },  // ALT sinistro → GRAPH
    { 0x11, true,  6, 2 },  // ALT destro / AltGr → GRAPH
    { 0x58, false, 6, 3 },  // Caps Lock → CAPS
    { 0x05, false, 6, 5 },  // F1
    { 0x06, false, 6, 6 },  // F2
    { 0x04, false, 6, 7 },  // F3

    // ── Row 7: F4 F5 ESC TAB STOP BS SELECT RET
    { 0x0C, false, 7, 0 },  // F4
    { 0x03, false, 7, 1 },  // F5
    { 0x76, false, 7, 2 },  // Escape
    { 0x0D, false, 7, 3 },  // Tab
    { 0x7E, false, 7, 4 },  // ScrollLock → STOP (CTRL+STOP = break BASIC)
    // r7b5 = BS: NON mappato direttamente — gestito da backspace virtuale
    { 0x5A, false, 7, 7 },  // Enter → RET

    // ── Row 8: SPACE HOME INS DEL ← ↑ ↓ →
    { 0x29, false, 8, 0 },  // Spazio
    { 0x6C, true,  8, 1 },  // Home
    { 0x70, true,  8, 2 },  // Insert (gestito per toggle insert/overwrite)
    // r8b3 = DEL: NON mappato direttamente — gestito da backspace virtuale
    // Tasto Canc fisico (0x71 extended) → DEL diretto (cancella carattere sotto)
    { 0x71, true,  8, 3 },  // Canc → DEL
    { 0x6B, true,  8, 4 },  // ←
    { 0x75, true,  8, 5 },  // ↑
    { 0x72, true,  8, 6 },  // ↓
    { 0x74, true,  8, 7 },  // →
};

const int MSXKeyboard::keyMapUSSize =
    sizeof(MSXKeyboard::keyMapUS) / sizeof(MSXKeyboard::keyMapUS[0]);


// ============================================================================
// TABELLA IT — tastiera italiana simbolica
// ============================================================================
// Matrice MSX International (shift): 1! 2@ 3# 4$ 5% 6^ 7& 8* 9( 0) -_ =+ \| [{ ]} ;: '" `~ ,< .> /?
// Per ogni tasto italiano che differisce dalla US: tasto MSX + SHIFT per normale / Shift /
// AltGr / AltGr+Shift. Lettere e tasti speciali restano nella tabella US.
// Non hanno equivalente MSX (tasto ignorato): è é ò ç à ° ù § ì £ €.

#if KB_LAYOUT == KB_LAYOUT_IT

#define K(r, b) { (r), (b), 0 }      // tasto MSX senza SHIFT
#define S(r, b) { (r), (b), 1 }      // tasto MSX con SHIFT
#define N       { 0xFF, 0, 0 }       // nessun equivalente

const MSXKeyboard::ITKey MSXKeyboard::keyMapIT[] = {
    //  PS/2   normale     Shift        AltGr        AltGr+Shift
    { 0x0E, K(1,4),   S(1,4),   N,        N        },  // \  |
    { 0x16, K(0,1),   S(0,1),   N,        N        },  // 1  !
    { 0x1E, K(0,2),   S(2,0),   N,        N        },  // 2  "
    { 0x26, K(0,3),   N,        N,        N        },  // 3  £
    { 0x25, K(0,4),   S(0,4),   N,        N        },  // 4  $
    { 0x2E, K(0,5),   S(0,5),   N,        N        },  // 5  %  (€)
    { 0x36, K(0,6),   S(0,7),   N,        N        },  // 6  &
    { 0x3D, K(0,7),   K(2,4),   N,        N        },  // 7  /
    { 0x3E, K(1,0),   S(1,1),   N,        N        },  // 8  (
    { 0x46, K(1,1),   S(0,0),   N,        N        },  // 9  )
    { 0x45, K(0,0),   K(1,3),   N,        N        },  // 0  =
    { 0x4E, K(2,0),   S(2,4),   K(2,1),   N        },  // '  ?  AltGr: `
    { 0x55, N,        S(0,6),   S(2,1),   N        },  // ì  ^  AltGr: ~
    { 0x54, N,        N,        K(1,5),   S(1,5)   },  // è  é  AltGr: [ {
    { 0x5B, S(1,3),   S(1,0),   K(1,6),   S(1,6)   },  // +  *  AltGr: ] }
    { 0x4C, N,        N,        S(0,2),   N        },  // ò  ç  AltGr: @
    { 0x52, N,        N,        S(0,3),   N        },  // à  °  AltGr: #
    { 0x5D, N,        N,        N,        N        },  // ù  §
    { 0x61, S(2,2),   S(2,3),   N,        N        },  // <  >
    { 0x41, K(2,2),   K(1,7),   N,        N        },  // ,  ;
    { 0x49, K(2,3),   S(1,7),   N,        N        },  // .  :
    { 0x4A, K(1,2),   S(1,2),   N,        N        },  // -  _
};

#undef K
#undef S
#undef N

const int MSXKeyboard::keyMapITSize =
    sizeof(MSXKeyboard::keyMapIT) / sizeof(MSXKeyboard::keyMapIT[0]);

// SHIFT MSX (riga 6 bit 0): se un tasto simbolico tenuto premuto impone lo SHIFT vale il
// suo (l'ultimo premuto), altrimenti quello dei due SHIFT fisici.
void MSXKeyboard::refreshShift() {
    int forced = -1;
    for (int i = 0; i < _heldCount; i++) {
        forced = _held[i].shift;
    }
    const bool down = (forced >= 0) ? (forced != 0) : (_shiftL || _shiftR);
    if (down) _matrix[6] &= ~0x01;
    else      _matrix[6] |=  0x01;
}

// true = tasto gestito dal layout IT (anche se ignorato)
bool MSXKeyboard::applyKeyIT(uint8_t ps2code, bool extended, bool pressed) {
    // SHIFT fisici: lo SHIFT MSX lo decide refreshShift()
    if (!extended && (ps2code == 0x12 || ps2code == 0x59)) {
        if (ps2code == 0x12) _shiftL = pressed;
        else                 _shiftR = pressed;
        refreshShift();
        return true;
    }
    // Shift "finti" (E0 12 / E0 59) che alcune tastiere mandano con i tasti di navigazione
    if (extended && (ps2code == 0x12 || ps2code == 0x59)) {
        return true;
    }
    // AltGr: solo modificatore (sulla tastiera IT non e' GRAPH)
    if (extended && ps2code == 0x11) {
        _altGr = pressed;
        return true;
    }
    if (extended) {
        return false;
    }

    const ITKey* entry = nullptr;
    for (int i = 0; i < keyMapITSize; i++) {
        if (keyMapIT[i].ps2code == ps2code) {
            entry = &keyMapIT[i];
            break;
        }
    }
    if (!entry) {
        return false;                       // lettere, tasti speciali: tabella US
    }

    // Gia' tenuto premuto?
    int heldIdx = -1;
    for (int i = 0; i < _heldCount; i++) {
        if (_held[i].ps2code == ps2code) {
            heldIdx = i;
            break;
        }
    }

    if (pressed) {
        if (heldIdx >= 0) {
            return true;                    // ripetizione automatica della tastiera
        }
        const bool shift = _shiftL || _shiftR;
        MSXSym sym;
        if (_altGr) {
            sym = (shift && entry->altgrShift.row != 0xFF) ? entry->altgrShift : entry->altgr;
        } else {
            sym = shift ? entry->shifted : entry->normal;
        }
        if (sym.row == 0xFF || _heldCount >= MAX_HELD_SYM) {
            return true;                    // nessun equivalente MSX
        }
        _held[_heldCount++] = { ps2code, sym.row, sym.bit, sym.shift };
        _matrix[sym.row] &= ~(1 << sym.bit);
        refreshShift();
        return true;
    }

    // Rilascio: libera il tasto MSX scelto alla pressione
    if (heldIdx < 0) {
        return true;
    }
    const HeldSym h = _held[heldIdx];
    for (int i = heldIdx; i < _heldCount - 1; i++) {
        _held[i] = _held[i + 1];
    }
    _heldCount--;
    bool stillUsed = false;                 // un altro tasto tiene lo stesso tasto MSX?
    for (int i = 0; i < _heldCount; i++) {
        if (_held[i].row == h.row && _held[i].bit == h.bit) {
            stillUsed = true;
        }
    }
    if (!stillUsed) {
        _matrix[h.row] |= (1 << h.bit);
    }
    refreshShift();
    return true;
}

#endif // KB_LAYOUT == KB_LAYOUT_IT


// ============================================================================
// COSTRUTTORE E BEGIN
// ============================================================================

MSXKeyboard::MSXKeyboard()
    : _ps2(nullptr), _selectedRow(0),
      _extendedCode(false), _breakCode(false), _insertMode(true)
{
    memset(_matrix, 0xFF, sizeof(_matrix));
    memset(_vkeys,  0,    sizeof(_vkeys));
}

void MSXKeyboard::begin(PS2Keyboard* ps2) {
    _ps2 = ps2;
    memset(_matrix, 0xFF, sizeof(_matrix));
    memset(_vkeys,  0,    sizeof(_vkeys));
    _insertMode = true;
#if KB_LAYOUT == KB_LAYOUT_IT
    _heldCount = 0;
    _shiftL = _shiftR = _altGr = false;
    Serial.println("Keyboard layout: IT");
#else
    Serial.println("Keyboard layout: US");
#endif
}

// ============================================================================
// TASTI VIRTUALI
// ============================================================================

void MSXKeyboard::pressVirtualKey(uint8_t row, uint8_t bit, uint8_t slot) {
    if (slot >= MAX_VIRTUAL_KEYS) return;
    
    _vkeys[slot].msxRow    = row;
    _vkeys[slot].msxBit    = bit;
    _vkeys[slot].framesLeft = VKEY_PRESS_FRAMES;
    
    // Preme subito il tasto nella matrice
    if (row < MSX_ROWS) _matrix[row] &= ~(1 << bit);
    
    Serial.printf("VKEY: Pressed slot%d row%d bit%d\n", slot, row, bit);
}

void MSXKeyboard::releaseVirtualKey(uint8_t slot) {
    if (slot >= MAX_VIRTUAL_KEYS) return;
    if (_vkeys[slot].framesLeft == 0) return;
    
    // Rilascia immediatamente
    uint8_t row = _vkeys[slot].msxRow;
    uint8_t bit = _vkeys[slot].msxBit;
    if (row < MSX_ROWS) _matrix[row] |= (1 << bit);
    
    _vkeys[slot].framesLeft = 0;
    
    Serial.printf("VKEY: Released slot%d row%d bit%d\n", slot, row, bit);
}

void MSXKeyboard::updateVirtualKeys() {
    for (int i = 0; i < MAX_VIRTUAL_KEYS; i++) {
        if (_vkeys[i].framesLeft == 0) continue;
        
        _vkeys[i].framesLeft--;
        
        if (_vkeys[i].framesLeft == 0) {
            // Rilascia il tasto
            uint8_t row = _vkeys[i].msxRow;
            uint8_t bit = _vkeys[i].msxBit;
            if (row < MSX_ROWS) _matrix[row] |= (1 << bit);
            // Serial.printf("VKEY: Auto-release slot%d\n", i);
        }
    }
}

// ============================================================================
// UPDATE — chiamare a ogni frame 
// ============================================================================

void MSXKeyboard::update() {
    // Prima aggiorna i tasti virtuali (decrementa/rilascia)
    updateVirtualKeys();

    // Poi processa i byte PS/2 in arrivo: al massimo UN evento tasto per frame emulato.
    // Il BIOS scandisce la tastiera una volta per frame (interrupt VDP): se pressione e
    // rilascio arrivassero nello stesso frame (tasto battuto veloce, o emulazione rallentata
    // dal pacing audio) il BIOS non vedrebbe mai il tasto. Il resto resta nel buffer PS/2.
    if (!_ps2) return;
    while (_ps2->available()) {
        if (processCode(_ps2->read())) {
            break;
        }
    }
}

bool MSXKeyboard::processCode(uint8_t code) {
    // Pause: E1 14 77 E1 F0 14 F0 77, senza rilascio. Va scartata tutta (altrimenti
    // 0x14 verrebbe preso per CTRL).
    if (_pauseSkip) { _pauseSkip--; return false; }
    if (code == 0xE1) { _pauseSkip = 7; _extendedCode = false; _breakCode = false; return false; }

    if (code == 0xE0) { _extendedCode = true;  return false; }
    if (code == 0xF0) { _breakCode    = true;  return false; }

    bool extended = _extendedCode;
    bool pressed  = !_breakCode;
    _extendedCode = false;
    _breakCode    = false;

    // Codici di servizio della tastiera (BAT ok, echo, ack, resend, errori): non sono tasti
    if (code == 0xAA || code == 0xEE || code == 0xFA || code == 0xFE || code == 0x00 || code == 0xFF) {
        return false;
    }

    applyKey(code, extended, pressed);
    return true;
}

// ============================================================================
// APPLICA TASTO
// ============================================================================

void MSXKeyboard::applyKey(uint8_t ps2code, bool extended, bool pressed) {
    
    // ── Gestione speciale per tracciare lo stato di SHIFT ────────────────────
    // Teniamo traccia dello stato di SHIFT per rilevare combinazioni
    static bool shiftPressed = false;
    
    // Rilevazione pressione/rilascio SHIFT (PS/2 code 0x12 o 0x59)
    if ((ps2code == 0x12 || ps2code == 0x59) && !extended) {
        shiftPressed = pressed;
        // Continua con il normale mapping di SHIFT
    }
    
    // ── Gestione speciale INSERT (0x70 extended) con rilevazione SHIFT ────────
    // Rileva SHIFT+INSERT per toggle insert/overwrite mode
    // Su MSX, il BIOS gestisce la combinazione SHIFT+INS
    if (ps2code == 0x70 && extended) {
        uint8_t row = 8;
        uint8_t bit = 2;
        
        if (pressed) {
            // Se SHIFT è premuto, logghiamo che stiamo inviando la combinazione
            if (shiftPressed) {
                Serial.println("SHIFT+INS detected - toggling insert/overwrite mode");
            }
            
            // Mappa INSERT alla matrice (row8 bit2)
            if (row < MSX_ROWS) _matrix[row] &= ~(1 << bit);
        } else {
            // Rilascio INSERT
            if (row < MSX_ROWS) _matrix[row] |= (1 << bit);
        }
        return;
    }
    
    // ── Gestione speciale Backspace (0x66, non extended) ────────────────────
    // Sequenza BS + SPACE + BS per cancellare carattere precedente
    if (ps2code == 0x66 && !extended) {
        if (pressed) {
            Serial.println("Backspace: injecting BS+SPACE+BS sequence");
            
            // Slot 0: BS (row7 bit5) — parte subito
            pressVirtualKey(7, 5, 0);
            
            // Slot 1: SPACE (row8 bit0) — parte dopo VKEY_PRESS_FRAMES frame
            _vkeys[1].msxRow = 8;
            _vkeys[1].msxBit = 0;
            _vkeys[1].framesLeft = VKEY_PRESS_FRAMES;
            
            // Slot 2: BS (row7 bit5) — parte dopo 2 * VKEY_PRESS_FRAMES frame
            _vkeys[2].msxRow = 7;
            _vkeys[2].msxBit = 5;
            _vkeys[2].framesLeft = VKEY_PRESS_FRAMES * 2;
        }
        return;
    }
    
    // ── Gestione speciale DEL fisico (0x71 extended) ────────────────────────
    // Il tasto Canc fisico mappa direttamente a DEL (row8 bit3)
    if (ps2code == 0x71 && extended) {
        if (pressed) {
            Serial.println("DEL: delete character under cursor");
        }
        // Continua con il lookup normale che mapperà a row8 bit3
    }
    
    // ── Layout IT simbolico (se abilitato) ──────────────────────────────────
    #if KB_LAYOUT == KB_LAYOUT_IT
        if (applyKeyIT(ps2code, extended, pressed)) {
            return;
        }
    #endif

    // ── Lookup tabella US (fallback) ─────────────────────────────────────────
    for (int i = 0; i < keyMapUSSize; i++) {
        const PS2toMSX& e = keyMapUS[i];
        if (e.ps2code == ps2code && e.extended == extended) {
            if (e.msxRow < MSX_ROWS) {
                if (pressed) _matrix[e.msxRow] &= ~(1 << e.msxBit);
                else         _matrix[e.msxRow] |=  (1 << e.msxBit);
            }
            return;
        }
    }
    
    // ── Tasto non mappato ────────────────────────────────────────────────────
    if (pressed) {
        Serial.printf("Unmapped key: PS/2=0x%02X extended=%d\n", ps2code, extended);
    }
}

// ============================================================================
// INTERFACCIA PPI 8255
// ============================================================================

void MSXKeyboard::selectRow(uint8_t row) {
    _selectedRow = row & 0x0F;
}

uint8_t MSXKeyboard::readColumn() {
    if (_selectedRow < MSX_ROWS) return _matrix[_selectedRow];
    return 0xFF;
}

void MSXKeyboard::writePortC(uint8_t value) {
    _portC = value;
    selectRow(_portC & 0x0F);
}

void MSXKeyboard::setPortCBit(uint8_t bit, uint8_t set) {
    if (set) _portC |= (1 << bit);
    else     _portC &= ~(1 << bit);
    selectRow(_portC & 0x0F);
}

uint8_t MSXKeyboard::getPortC() {
    return _portC;
}