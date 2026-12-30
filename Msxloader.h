/*
 * MSXLoader.h — Loader ROM per PiMSX (MSX1 su RP2040)
 *
 * Parte del progetto PiMSX.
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
 * ============================================================
 * MSXLoader — Gestione ROM MSX1 (flat fino a 64KB e mapper)
 * ============================================================
 *
 * Il loader supporta:
 *   • ROM flat fino a 64KB (caricate interamente in _cartBuffer)
 *   • ROM > 64KB con mapper Konami/ASCII8/ASCII16 (banchi da 8KB)
 *   • Rilevamento automatico del mapper in base alla dimensione
 *   • Rilevamento dell’indirizzo INIT tramite header “AB”
 *   • Mappatura dinamica della finestra cartuccia ($4000–$BFFF)
 *
 * ------------------------------------------------------------
 * ARCHITETTURA MEMORIA (vista Z80)
 * ------------------------------------------------------------
 *
 *   $0000-$3FFF  BIOS MSX (flash)
 *   $4000-$7FFF  BASIC MSX (flash) oppure cartuccia
 *   $8000-$FFFF  RAM 32KB (buffer esterno)
 *
 * ------------------------------------------------------------
 * BUFFER CARTUCCIA
 * ------------------------------------------------------------
 *
 *   _cartBuffer[65536]  — 64KB totali
 *
 *   Usato così:
 *     • ROM flat ≤ 64KB → caricata da offset 0
 *     • Mapper → finestra attiva 32KB ($4000–$BFFF)
 *                composta da 4 banchi da 8KB
 *
 * ------------------------------------------------------------
 * MAPPATURA AUTOMATICA
 * ------------------------------------------------------------
 *
 *   Dimensione ROM     Tipo         Destinazione
 *   ----------------------------------------------------------
 *   ≤ 16KB             flat         $4000 o $8000 (da header)
 *   16–64KB            flat         $4000 (caricata intera)
 *   > 64KB             mapper       banchi 8KB in finestra 32KB
 *
 * ------------------------------------------------------------
 * USO DA memRead() / memWrite()
 * ------------------------------------------------------------
 *
 *   if (loader.isCartAt(0x4000)) return loader.readCart(addr);
 *   if (loader.hasMapper() && loader.interceptWrite(addr, value)) return;
 *
 * Il loader intercetta automaticamente le scritture ai registri
 * dei mapper Konami/ASCII e aggiorna i banchi visibili.
 *
 */
#ifndef MSXLOADER_H
#define MSXLOADER_H

#include <Arduino.h>
#include "LittleFS.h"
#include <SD.h>

// ============================================================================
// Filesystem
// ============================================================================

enum FSType {
    FS_NONE,
    FS_SD,
    FS_LITTLEFS
};

// ============================================================================
// Pin SD
// ============================================================================

#ifndef SD_CS
  #define SD_CS    13
  #define SD_MISO  12
  #define SD_MOSI  11
  #define SD_SCLK  10
#endif

// ============================================================================
// Costanti MSX
// ============================================================================

#define MSX_BIOS_BASE     0x0000u
#define MSX_PAGE1_BASE    0x4000u
#define MSX_RAM_BASE      0x8000u
#define MSX_RAM_SIZE      32768u
#define MSX_CART_FLAT_SIZE   65536u   // Buffer per ROM flat (≤64KB)
#define MSX_CART_MAPPER_SIZE 32768u   // Buffer per mapper (solo finestra 32KB)
//#define MSX_CART_SIZE     32768u    // Dimensione buffer cartuccia fisso
#define MSX_PAGE1_SIZE    16384u
#define MSX_BANK_SIZE     8192u     // Banco Konami/ASCII8
#define MSX_BANK16_SIZE   16384u    // Banco ASCII16
#define MSX_NUM_WINDOWS   4

// Indirizzi Z80 finestre mapper
#define MSX_WIN0_ADDR     0x4000u
#define MSX_WIN1_ADDR     0x6000u
#define MSX_WIN2_ADDR     0x8000u
#define MSX_WIN3_ADDR     0xA000u

// ============================================================================
// Tipo mapper
// ============================================================================

enum MSXMapper {
    MAPPER_NONE,       // ROM ≤ 32KB, flat (no banking)
    MAPPER_KONAMI,     // Konami 8KB  — il più comune su MSX1
    MAPPER_ASCII8,     // ASCII  8KB
    MAPPER_ASCII16     // ASCII 16KB
};

// ============================================================================
// Classe MSXLoader
// ============================================================================

class MSXLoader {
public:
    /*
     * Costruttore.
     * ram     : buffer RAM MSX 32KB (indice 0 = Z80 addr $8000)
     * ramSize : sizeof(ram) — deve essere 32768
     *
     * Il buffer cartuccia _cartBuffer[32768] è un membro statico:
     * nessun malloc, memoria prevedibile a compile time.
     */
    explicit MSXLoader(uint8_t* ram, size_t ramSize);
    ~MSXLoader() { scaricaROM(); }

    // -----------------------------------------------------------------------
    // Filesystem
    // -----------------------------------------------------------------------

    bool    initFilesystem(FSType preferredFS = FS_SD);
    FSType  getCurrentFilesystem() const { return _currentFS; }
    bool    isFilesystemReady()    const { return _filesystemReady; }
    File    openFile(const char* path, const char* mode = "r");
    bool    fileExists(const char* path);
    void    closeFilesystem();

    // -----------------------------------------------------------------------
    // Selezione e caricamento ROM
    // -----------------------------------------------------------------------

    void        setSelectedROM(const char* path);
    const char* getSelectedROM() const { return _selectedROMPath; }

    bool caricaROMSelezionata();
    bool caricaROM(const char* path);
    void scaricaROM();

    // -----------------------------------------------------------------------
    // API memRead — chiamare inline per massima performance
    // -----------------------------------------------------------------------

    /*
     * true se la cartuccia è mappata all'indirizzo indicato.
     * baseAddr deve essere MSX_PAGE1_BASE ($4000) o MSX_RAM_BASE ($8000).
     *
     * Uso tipico:
     *   if (loader.isCartAt(0x4000)) return loader.readCart(addr);
     */
    inline bool isCartAt(uint16_t baseAddr) const {
        return _romCaricata && (_cartBase == baseAddr);
    }

    /*
     * Legge un byte dalla cartuccia.
     * addr: indirizzo Z80 completo ($4000-$BFFF o $4000-$7FFF o $8000-$FFFF)
     * Non fa bounds check per performance — chiamare solo se isCartAt() è true.
     */
    inline uint8_t readCart(uint16_t addr) const {
        return _cartBuffer[addr - _cartBase];
    }

    // -----------------------------------------------------------------------
    // API Mapper — chiamare da memWrite() nel .ino
    // -----------------------------------------------------------------------

    bool hasMapper() const {
        return (_mapper == MAPPER_KONAMI  ||
                _mapper == MAPPER_ASCII8  ||
                _mapper == MAPPER_ASCII16);
    }

    /*
     * Intercetta una scrittura Z80 per il mapper.
     * Ritorna true se la scrittura era un comando mapper (non scrivere in RAM).
     * Ritorna false se la scrittura è una normale scrittura in RAM.
     *
     * Uso in memWrite():
     *   if (loader.hasMapper() && loader.interceptWrite(addr, value)) return;
     *   if (addr >= 0x8000) ram[addr - 0x8000] = value;
     */
    bool interceptWrite(uint16_t addr, uint8_t value);

    // -----------------------------------------------------------------------
    // Getters stato
    // -----------------------------------------------------------------------

    bool        isROMCaricata()   const { return _romCaricata; }
    size_t      getROMSize()      const { return _romSize; }
    MSXMapper   getMapper()       const { return _mapper; }
    uint8_t     getNumBanchi()    const { return _numBanchi; }
    const char* getROMName()      const { return _romName; }
    uint16_t    getCartBase()     const { return _cartBase; }
    uint8_t     getBancoCorrente(uint8_t win) const {
        return (win < MSX_NUM_WINDOWS) ? _bancoCorrente[win] : 0;
    }

    // -----------------------------------------------------------------------
    // Utilità / debug
    // -----------------------------------------------------------------------

    void resetRAM(uint8_t fill = 0xFF);
    void elencaFileROM(const char* cartella = "/piMSX/games");
    void debugMapperStatus();
    void debugRAM(uint16_t inizioZ80, uint16_t fineZ80);

    // Una cartuccia da <= 16 KB non decodifica A14/A15: quando il suo slot e'
    // selezionato in un'altra pagina appare SPECCHIATA. Alcuni giochi (es. 16 KB
    // Namco) ci contano. Usare quando hasCartAt() e' falso ma lo slot e' quello
    // della cartuccia.
    inline uint8_t readCartMirror(uint16_t addr) const {
        if (!_romCaricata || _mapper != MAPPER_NONE || _romSize == 0 || _romSize > 16384)
            return 0xFF;
        return _cartBuffer[addr & 0x3FFF];
    }

    inline bool hasCartAt(uint16_t addr) const {
      if (!_romCaricata) return false;
      return (addr >= _cartBase && addr < _cartBase + _cartSize);
    }

private:
    // -----------------------------------------------------------------------
    // Buffers
    // -----------------------------------------------------------------------

    uint8_t* _ram;                          // RAM MSX $8000-$FFFF (esterno)
    size_t   _ramSize;
    uint8_t  _cartBuffer[MSX_CART_FLAT_SIZE];    // Buffer cartuccia fisso 32KB

    // -----------------------------------------------------------------------
    // Stato cartuccia
    // -----------------------------------------------------------------------

    bool      _romCaricata = false;
    size_t    _romSize     = 0;
    size_t    _cartSize    = 0;             // byte validi in _cartBuffer
    uint16_t  _cartBase    = 0;             // $4000 o $8000
    MSXMapper _mapper      = MAPPER_NONE;
    uint8_t   _numBanchi   = 0;
    char      _romName[64]  = {0};
    char      _romPath[128] = {0};

    // Banco corrente per ogni finestra mapper
    uint8_t _bancoCorrente[MSX_NUM_WINDOWS] = {0, 0, 1, 2};

    // File SD aperto per reload banchi (ROM > 32KB)
    File _romFile;
    bool _romFileAperto = false;

    // -----------------------------------------------------------------------
    // Filesystem
    // -----------------------------------------------------------------------

    FSType _currentFS        = FS_NONE;
    bool   _filesystemReady  = false;
    char   _selectedROMPath[128] = {0};

    bool initSD();

    // -----------------------------------------------------------------------
    // Metodi privati
    // -----------------------------------------------------------------------

    // Determina indirizzo di caricamento dall'header MSX
    uint16_t  determinaCartBase(const uint8_t* header16, size_t romSize) const;
    uint16_t determinaCartBaseFlat(File& file, size_t romSize);

    // Rileva mapper dalla dimensione
    MSXMapper rilevaMapper(size_t romSize) const;

    // Numero banchi da 8KB
    uint8_t   calcolaBanchi(size_t romSize) const;

    // Caricamento flat (ROM ≤ 32KB): legge tutto nel _cartBuffer
    bool      caricaFlat(File& file, size_t romSize, uint16_t cartBase);

    // Inizializzazione mapper (ROM > 32KB): carica banchi iniziali
    bool      inizializzaBanchi(File& file, size_t romSize);

    // Carica un banco dall'SD e aggiorna _cartBuffer alla finestra indicata
    bool      caricaBanco(uint8_t window, uint8_t bank);

    // Offset file per il banco
    uint32_t  offsetBanco(uint8_t bank) const {
        return (uint32_t)bank * MSX_BANK_SIZE;
    }

    // Offset nel _cartBuffer per la finestra mapper
    // (le finestre del mapper cadono sempre a partire da _cartBase)
    uint16_t  cartOffsetPerWindow(uint8_t window) const;

    // Indirizzo Z80 della finestra mapper
    uint16_t  windowAddr(uint8_t window) const;

    bool hasROMHeader(const uint8_t* data, size_t size) const;
    void estraiNomeROM(const char* path);
};

#endif // MSXLOADER_H