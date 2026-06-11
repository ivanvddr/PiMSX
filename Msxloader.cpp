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

#include "MSXLoader.h"

// ============================================================================
// COSTRUTTORE
// ============================================================================

MSXLoader::MSXLoader(uint8_t* ram, size_t ramSize)
    : _ram(ram), _ramSize(ramSize), _cartSize(0)
{
    memset(_cartBuffer, 0xFF, sizeof(_cartBuffer));
    if (!ram || ramSize < MSX_RAM_SIZE)
        Serial.println("MSXLoader ERROR: buffer RAM not valid!");
}

// ============================================================================
// FILESYSTEM
// ============================================================================

bool MSXLoader::initFilesystem(FSType preferredFS) {
    if (_filesystemReady) {
        Serial.printf("MSXLoader: filesystem already started (%s)\n",
                      _currentFS == FS_SD ? "SD" : "LittleFS");
        return true;
    }

    Serial.println("MSXLoader: init filesystem...");

    auto trySD = [&]() -> bool {
        Serial.println("  SD attempt...");
        if (initSD()) {
            _currentFS = FS_SD; _filesystemReady = true;
            Serial.println("  SD OK"); return true;
        }
        Serial.println("  SD not available"); return false;
    };

    auto tryLFS = [&]() -> bool {
        Serial.println("  LittleFS attempt...");
        if (LittleFS.begin()) {
            _currentFS = FS_LITTLEFS; _filesystemReady = true;
            Serial.println("  LittleFS OK"); return true;
        }
        Serial.println("  LittleFS not available"); return false;
    };

    if (preferredFS == FS_SD) {
        if (trySD())  return true;
        if (tryLFS()) return true;
    } else {
        if (tryLFS()) return true;
        if (trySD())  return true;
    }

    Serial.println("MSXLoader ERROR: no filesystem available");
    return false;
}

bool MSXLoader::initSD() {
    SPI1.setRX(SD_MISO);
    SPI1.setTX(SD_MOSI);
    SPI1.setSCK(SD_SCLK);
    SPI1.setCS(SD_CS);
    SPI1.begin();
    delay(100);
    return SD.begin(SD_CS, SPI1);
}

File MSXLoader::openFile(const char* path, const char* mode) {
    if (!_filesystemReady) {
        Serial.println("MSXLoader ERROR: uninitialized filesystem");
        return File();
    }
    if (_currentFS == FS_SD)       return SD.open(path, mode);
    if (_currentFS == FS_LITTLEFS) return LittleFS.open(path, mode);
    return File();
}

bool MSXLoader::fileExists(const char* path) {
    if (!_filesystemReady) return false;
    if (_currentFS == FS_SD)       return SD.exists(path);
    if (_currentFS == FS_LITTLEFS) return LittleFS.exists(path);
    return false;
}

void MSXLoader::closeFilesystem() {
    if (_romFileAperto) {
        Serial.println("MSXLoader WARNING: ROM mapper active, force close");
        scaricaROM();
    }
    if (_currentFS == FS_SD) {
        SD.end();
        SPI1.end();
        Serial.println("MSXLoader: SD closed");
    }
    _filesystemReady = false;
    _currentFS = FS_NONE;
}

// ============================================================================
// SELEZIONE ROM
// ============================================================================

void MSXLoader::setSelectedROM(const char* path) {
    if (!path) return;
    strncpy(_selectedROMPath, path, sizeof(_selectedROMPath) - 1);
    _selectedROMPath[sizeof(_selectedROMPath) - 1] = '\0';
    Serial.printf("MSXLoader: ROM selected > %s\n", _selectedROMPath);
}

// ============================================================================
// CARICAMENTO ROM — entry point
// ============================================================================

bool MSXLoader::caricaROMSelezionata() {
    if (_selectedROMPath[0] == '\0') {
        Serial.println("MSXLoader ERROR: no ROM selected");
        return false;
    }
    return caricaROM(_selectedROMPath);
}

bool MSXLoader::caricaROM(const char* path) {
    if (!_ram) { Serial.println("MSXLoader ERROR: no RAM found"); return false; }
    if (!_filesystemReady && !initFilesystem()) {
        Serial.println("MSXLoader ERROR: filesystem not available"); return false;
    }

    if (_romCaricata) scaricaROM();

    Serial.printf("\nMSXLoader: loading > %s\n", path);

    File file = openFile(path, "r");
    if (!file) {
        Serial.printf("MSXLoader ERROR: unable to open %s\n", path); return false;
    }

    size_t fileSize = file.size();
    Serial.printf("MSXLoader: size: %u byte\n", fileSize);

    if (fileSize < 2) {
        Serial.println("MSXLoader ERROR: file too small");
        file.close(); return false;
    }

    // Rilevamento automatico
    _mapper    = rilevaMapper(fileSize);
    _numBanchi = calcolaBanchi(fileSize);
    _romSize   = fileSize;
    estraiNomeROM(path);
    strncpy(_romPath, path, sizeof(_romPath) - 1);

    if (!hasMapper()) {
        // ROM flat (≤64KB)
        _cartBase = determinaCartBaseFlat(file, fileSize);   // Nuova funzione
        _cartSize = fileSize;
        Serial.printf("Flat ROM: base=$%04X, size=%u\n", _cartBase, _cartSize);
    } else {
        // ROM con mapper (>64KB)
        _cartBase = MSX_PAGE1_BASE;             // $4000
        _cartSize = MSX_CART_MAPPER_SIZE;       // solo 32KB visibili subito
        Serial.printf("Mapper ROM: base=$%04X, window size=%u\n", _cartBase, _cartSize);
    }

    // Pulisci buffer cartuccia
    memset(_cartBuffer, 0xFF, sizeof(_cartBuffer));

    bool ok = false;  

    if (!hasMapper()) {
        ok = caricaFlat(file, fileSize, _cartBase);
        file.close();
    } else {
        ok = inizializzaBanchi(file, fileSize);
        if (ok) {
            _romFile = file;   // trasferisce ownership
            _romFileAperto = true;
        } else {
            file.close();
        }
    }

    if (ok) {
        _romCaricata = true;
        Serial.printf("MSXLoader: ROM ready! (base=$%04X  %s)\n",
                      _cartBase,
                      hasMapper() ? "mapper active, file open" : "flat");
    }
    return ok;
}

void MSXLoader::scaricaROM() {
    if (_romFileAperto) {
        _romFile.close();
        _romFileAperto = false;
    }
    memset(_cartBuffer, 0xFF, sizeof(_cartBuffer));
    _romCaricata = false;
    _romSize = 0;
    _cartSize = 0;
    _cartBase = 0;
    _mapper = MAPPER_NONE;
    _numBanchi = 0;
    _romName[0] = '\0';
    _romPath[0] = '\0';
    _bancoCorrente[0] = 0;
    _bancoCorrente[1] = 1;
    _bancoCorrente[2] = 2;
    _bancoCorrente[3] = 3;
}

// ============================================================================
// DETERMINAZIONE INDIRIZZO BASE CARTUCCIA
// ============================================================================

uint16_t MSXLoader::determinaCartBase(const uint8_t* header16, size_t romSize) const {

   
    if (romSize > MSX_CART_FLAT_SIZE) return MSX_PAGE1_BASE;


    if (romSize > MSX_PAGE1_SIZE) {
        Serial.println("MSXLoader: ROM 32KB → $4000-$BFFF");
        return MSX_PAGE1_BASE;
    }

    // ROM ≤ 16KB: legge INIT dall'header per decidere la pagina
    if (hasROMHeader(header16, romSize < 16 ? romSize : 16)) {
        uint16_t initAddr = header16[2] | (header16[3] << 8);
        Serial.printf("MSXLoader: header MSX: INIT=$%04X\n", initAddr);

        // INIT non valido → default $4000
        if (initAddr == 0x0000 || initAddr == 0xFFFF) {
            Serial.println("MSXLoader: INIT not valid > default $4000");
            return MSX_PAGE1_BASE;
        }

        if (initAddr < MSX_RAM_BASE) {
            // INIT in $4000-$7FFF: ROM va in pagina 1
            Serial.println("MSXLoader: INIT < $8000 > $4000 (page 1)");
            return MSX_PAGE1_BASE;
        } else {
            // INIT in $8000+: ROM va in pagina 2
            Serial.println("MSXLoader: INIT >= $8000 > $8000 (page 2)");
            return MSX_RAM_BASE;
        }
    }

    // Nessun header MSX: default $4000 (sicuro per quasi tutti i giochi)
    Serial.println("MSXLoader: no header > default $4000");
    return MSX_PAGE1_BASE;
}

uint16_t MSXLoader::determinaCartBaseFlat(File& file, size_t romSize) {
    const uint32_t offsets[] = { 0x0000, 0x2000, 0x4000, 0x8000 };
    int foundOffset = -1;
    uint8_t tmp[2];

    for (int i = 0; i < 4; i++) {
        uint32_t off = offsets[i];
        if (off + 1 < romSize) {
            file.seek(off);
            if (file.read(tmp, 2) == 2 && tmp[0] == 0x41 && tmp[1] == 0x42) {
                foundOffset = off;
                break;
            }
        }
    }

    file.seek(0);

    if (foundOffset == 0x4000 || foundOffset == 0x8000)
        return 0x0000;
    else
        return 0x4000;
}

// ============================================================================
// CARICAMENTO FLAT (ROM ≤ 32KB)
// ============================================================================

bool MSXLoader::caricaFlat(File& file, size_t romSize, uint16_t cartBase) {
    // Il parametro cartBase non è più utilizzato: la ROM flat viene sempre
    // caricata a partire dall'inizio del buffer (_cartBuffer[0]).
    // L'accesso in lettura sarà gestito da hasCartAt() che usa _cartBase e _cartSize.
    
    if (romSize > MSX_CART_FLAT_SIZE) {
        Serial.printf("MSXLoader WARNING: ROM flat too large (%u > %u), truncated\n",
                      romSize, MSX_CART_FLAT_SIZE);
        romSize = MSX_CART_FLAT_SIZE;
    }
    
    Serial.printf("MSXLoader: flat > loading %u byte into buffer (base=$%04X)\n",
                  romSize, _cartBase);
    
    file.seek(0);
    size_t bytesLetti = file.read(_cartBuffer, romSize);
    
    if (bytesLetti != romSize) {
        Serial.printf("MSXLoader ERROR: read only %u bytes of %u\n", bytesLetti, romSize);
        return false;
    }
    
    // Il resto del buffer è già stato inizializzato a 0xFF nel costruttore,
    // quindi non serve riempirlo.
    Serial.printf("MSXLoader: flat OK — %u bytes loaded\n", bytesLetti);
    return true;
}

// ============================================================================
// MAPPER — INIZIALIZZAZIONE BANCHI (ROM > 32KB)
// ============================================================================

bool MSXLoader::inizializzaBanchi(File& file, size_t romSize) {
    Serial.printf("MSXLoader: mapper %d banks from %uKB\n",
                  _numBanchi, MSX_BANK_SIZE / 1024);

    // Stato iniziale Konami:
    // WIN0 ($4000-$5FFF) = banco 0  (fisso)
    // WIN1 ($6000-$7FFF) = banco 1
    // WIN2 ($8000-$9FFF) = banco 2
    // WIN3 ($A000-$BFFF) = banco 3
    _bancoCorrente[0] = 0;
    _bancoCorrente[1] = 1;
    _bancoCorrente[2] = 2;
    _bancoCorrente[3] = 3;

    // Carica i 4 banchi iniziali nel _cartBuffer
    // Il buffer copre $4000-$BFFF (32KB), ogni banco occupa 8KB:
    //   offset 0x0000 = WIN0 ($4000-$5FFF)
    //   offset 0x2000 = WIN1 ($6000-$7FFF)
    //   offset 0x4000 = WIN2 ($8000-$9FFF)
    //   offset 0x6000 = WIN3 ($A000-$BFFF)
    for (uint8_t win = 0; win < MSX_NUM_WINDOWS; win++) {
        uint8_t bank = _bancoCorrente[win];
        if (bank >= _numBanchi) bank = 0;

        uint32_t fileOff  = offsetBanco(bank);
        uint16_t bufOff   = cartOffsetPerWindow(win);

        file.seek(fileOff);
        size_t read = file.read(_cartBuffer + bufOff, MSX_BANK_SIZE);
        if (read == 0) {
            Serial.printf("MSXLoader ERROR: initial bank win=%d failed\n", win);
            return false;
        }
        Serial.printf("  WIN%d ($%04X) < bank %d [%u byte]\n",
                      win, windowAddr(win), bank, read);
    }

    return true;
}

// ============================================================================
// SWITCH BANCO — chiamato da interceptWrite()
// ============================================================================

bool MSXLoader::caricaBanco(uint8_t window, uint8_t bank) {
    if (!_romFileAperto) return false;

    // Clampa al numero reale di banchi
    if (_numBanchi > 0 && bank >= _numBanchi)
        bank = bank % _numBanchi;

    // Evita reload inutili
    if (_bancoCorrente[window] == bank) return false;

    uint32_t fileOff = offsetBanco(bank);
    uint16_t bufOff  = cartOffsetPerWindow(window);

    if (!_romFile.seek(fileOff)) {
        Serial.printf("MSXLoader ERROR: seek failed bank=%d\n", bank);
        return false;
    }

    size_t read = _romFile.read(_cartBuffer + bufOff, MSX_BANK_SIZE);
    if (read == 0) {
        Serial.printf("MSXLoader ERROR: read bank failed win=%d bank=%d\n",
                      window, bank);
        return false;
    }

    _bancoCorrente[window] = bank;
    Serial.printf("MSXLoader: bank %d → WIN%d ($%04X)\n",
                  bank, window, windowAddr(window));
    return true;
}

// ============================================================================
// interceptWrite — intercetta comandi mapper da memWrite()
// ============================================================================

bool MSXLoader::interceptWrite(uint16_t addr, uint8_t value) {
    switch (_mapper) {

        case MAPPER_KONAMI:
            // Konami: scritture a $4000, $6000, $8000, $A000
            // WIN0 ($4000) è di solito fisso (banco 0), alcune varianti lo switchano
            if      (addr == 0x4000) { caricaBanco(0, value); return true; }
            else if (addr == 0x6000) { caricaBanco(1, value); return true; }
            else if (addr == 0x8000) { caricaBanco(2, value); return true; }
            else if (addr == 0xA000) { caricaBanco(3, value); return true; }
            return false;

        case MAPPER_ASCII8:
            // ASCII8: porte a $6000-$7FFF, ogni 0x800
            if (addr >= 0x6000 && addr < 0x6800) { caricaBanco(0, value); return true; }
            if (addr >= 0x6800 && addr < 0x7000) { caricaBanco(1, value); return true; }
            if (addr >= 0x7000 && addr < 0x7800) { caricaBanco(2, value); return true; }
            if (addr >= 0x7800 && addr < 0x8000) { caricaBanco(3, value); return true; }
            return false;

        case MAPPER_ASCII16:
            // ASCII16: banchi da 16KB, porte a $6000 e $7000
            if (addr == 0x6000) { caricaBanco(0, value); caricaBanco(1, value); return true; }
            if (addr == 0x7000) { caricaBanco(2, value); caricaBanco(3, value); return true; }
            return false;

        default:
            return false;
    }
}

// ============================================================================
// HELPER PRIVATI
// ============================================================================

MSXMapper MSXLoader::rilevaMapper(size_t romSize) const {
    if (romSize <= MSX_CART_FLAT_SIZE) return MAPPER_NONE;   
    return MAPPER_KONAMI;                                
    // Nota: per supportare ASCII8/ASCII16 in futuro, si può aggiungere
    // un database CRC o un file di configurazione sulla SD.
}

uint8_t MSXLoader::calcolaBanchi(size_t romSize) const {
    if (romSize == 0) return 0;
    return (uint8_t)((romSize + MSX_BANK_SIZE - 1) / MSX_BANK_SIZE);
}

uint16_t MSXLoader::windowAddr(uint8_t window) const {
    switch (window) {
        case 0: return MSX_WIN0_ADDR;
        case 1: return MSX_WIN1_ADDR;
        case 2: return MSX_WIN2_ADDR;
        case 3: return MSX_WIN3_ADDR;
        default: return MSX_WIN2_ADDR;
    }
}

uint16_t MSXLoader::cartOffsetPerWindow(uint8_t window) const {
    // _cartBuffer copre sempre $4000-$BFFF (32KB = 4 banchi da 8KB)
    // window 0 → offset 0x0000 (Z80 $4000-$5FFF)
    // window 1 → offset 0x2000 (Z80 $6000-$7FFF)
    // window 2 → offset 0x4000 (Z80 $8000-$9FFF)
    // window 3 → offset 0x6000 (Z80 $A000-$BFFF)
    return window * MSX_BANK_SIZE;
}

bool MSXLoader::hasROMHeader(const uint8_t* data, size_t size) const {
    return (data && size >= 2 && data[0] == 0x41 && data[1] == 0x42);
}

void MSXLoader::estraiNomeROM(const char* path) {
    if (!path) { _romName[0] = '\0'; return; }
    const char* slash = strrchr(path, '/');
    if (!slash) slash = strrchr(path, '\\');
    const char* base = slash ? slash + 1 : path;
    strncpy(_romName, base, sizeof(_romName) - 1);
    _romName[sizeof(_romName) - 1] = '\0';
    char* dot = strrchr(_romName, '.');
    if (dot) *dot = '\0';
}

// ============================================================================
// RESET RAM
// ============================================================================

void MSXLoader::resetRAM(uint8_t fill) {
    if (_ram && _ramSize > 0) {
        memset(_ram, fill, _ramSize);
        Serial.printf("MSXLoader: RAM reset (0x%02X)\n", fill);
    }
}

// ============================================================================
// ELENCO FILE ROM
// ============================================================================

void MSXLoader::elencaFileROM(const char* cartella) {
    if (!_filesystemReady && !initFilesystem()) {
        Serial.println("MSXLoader: filesystem not available"); return;
    }

    Serial.printf("ROM in %s:\n", cartella);
    Serial.println("=========================================");

    auto isROM = [](const char* n) -> bool {
        size_t len = strlen(n);
        if (len < 5) return false;
        const char* ext = n + len - 4;
        return (strcasecmp(ext, ".rom") == 0 || strcasecmp(ext, ".bin") == 0);
    };

    if (_currentFS == FS_LITTLEFS) {
        Dir dir = LittleFS.openDir(cartella);
        while (dir.next()) {
            if (isROM(dir.fileName().c_str())) {
                File f = dir.openFile("r");
                if (f) {
                    Serial.printf("  %-32s  %6u byte\n",
                                  dir.fileName().c_str(), f.size());
                    f.close();
                }
            }
        }
    } else if (_currentFS == FS_SD) {
        File root = SD.open(cartella);
        if (!root) { Serial.println("  ERROR folder"); return; }
        File entry = root.openNextFile();
        while (entry) {
            if (!entry.isDirectory() && isROM(entry.name()))
                Serial.printf("  %-32s  %6u byte\n",
                              entry.name(), (unsigned)entry.size());
            entry.close();
            entry = root.openNextFile();
        }
        root.close();
    }
    Serial.println("=========================================");
}

// ============================================================================
// DEBUG
// ============================================================================

void MSXLoader::debugMapperStatus() {
    if (!_romCaricata) { Serial.println("MSXLoader: no ROM loaded"); return; }
    Serial.println("\n=== MSXLoader Status ===");
    Serial.printf("ROM     : %s (%u byte)\n", _romName, _romSize);
    Serial.printf("Mapper  : %s  Banchi: %d\n",
                  _mapper == MAPPER_NONE   ? "NONE"   :
                  _mapper == MAPPER_KONAMI ? "KONAMI" :
                  _mapper == MAPPER_ASCII8 ? "ASCII8" : "ASCII16",
                  _numBanchi);
    Serial.printf("Base    : $%04X\n", _cartBase);
    Serial.printf("File SD : %s\n", _romFileAperto ? "open" : "close");
    if (hasMapper()) {
        for (uint8_t w = 0; w < MSX_NUM_WINDOWS; w++)
            Serial.printf("  WIN%d ($%04X) > bank %d\n",
                          w, windowAddr(w), _bancoCorrente[w]);
    }
    Serial.println("========================\n");
}

void MSXLoader::debugRAM(uint16_t inizioZ80, uint16_t fineZ80) {
    Serial.printf("Dump $%04X-$%04X:\n", inizioZ80, fineZ80);
    for (uint16_t addr = inizioZ80; addr <= fineZ80; addr += 16) {
        Serial.printf("$%04X: ", addr);
        for (int i = 0; i < 16 && (addr + i) <= fineZ80; i++) {
            uint16_t a = addr + i;
            uint8_t  v = 0xFF;
            if (_romCaricata &&
                a >= _cartBase &&
                a < _cartBase + MSX_CART_FLAT_SIZE) {
                v = _cartBuffer[a - _cartBase];
            } else if (a >= MSX_RAM_BASE &&
                       a < MSX_RAM_BASE + (uint16_t)_ramSize) {
                v = _ram[a - MSX_RAM_BASE];
            }
            Serial.printf("%02X ", v);
        }
        Serial.println();
    }
}