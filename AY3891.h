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
 * AY3891.h  –  Emulatore AY-3-8910 (PSG) per MSX su RP2040
 * ============================================================
 * Solo sintesi: l'uscita (I2S MAX98357A oppure PWM -> PAM8403) e il tempo
 * reale sono gestiti da AudioOut (vedi AudioOut.h e PiMSX_config.h).
 *
 * Architettura (audio-locked):
 *   • Core0 esegue lo Z80 una scanline alla volta e, dopo ogni scanline, chiede
 *     ad AudioOut i campioni corrispondenti ai cicli emulati: AudioOut chiama
 *     renderSample() con i registri di QUEL momento.
 *   • Il DMA audio consuma i campioni a velocita' reale e detta il pacing.
 *
 * Scelte progettuali:
 *   • Sample rate  AUDIO_SAMPLE_RATE (22050 Hz)
 *   • Uscita 16 bit unipolare (come il chip): 3 canali × ~10880 = ~32640 max
 *   • Accumulatori Q10 interi – zero virgola mobile
 *   • LUT logaritmica hardware-accurate (16 livelli, misurati sul chip reale)
 *
 * Costanti Q10 precompilate (×1024 del valore reale):
 *   TONE_STEP  = AY_CLK × 128  / SAMPLE_RATE
 *   NOISE_STEP = AY_CLK × 64   / SAMPLE_RATE
 *   ENV_STEP   = AY_CLK × 4    / SAMPLE_RATE
 *
 * Mappa registri AY-3-8910:
 *   R0-R5   Periodo tono A/B/C (12-bit, diviso in low+high)
 *   R6      Periodo rumore (5-bit)
 *   R7      Mixer: bit 0-2 = tono A/B/C disable, bit 3-5 = rumore A/B/C disable
 *   R8-R10  Volume A/B/C (4-bit) | bit4=envelope mode
 *   R11-R12 Periodo envelope (16-bit)
 *   R13     Shape envelope (4-bit): CONT ATT ALT HOLD
 *   R14     Porta A I/O (joystick 1, input)
 *   R15     Porta B I/O (joystick 2, input)
 *
 */

#pragma once
#include <Arduino.h>
#include "PiMSX_config.h"

#define AY_SAMPLE_RATE    AUDIO_SAMPLE_RATE

// ─── Costanti Q10 (integer × 1024) ───────────────────────────────────────────
#define AY_TONE_STEP_Q10   ((uint32_t)(AY_CLOCK_HZ * 128UL / AY_SAMPLE_RATE))
#define AY_NOISE_STEP_Q10  ((uint32_t)(AY_CLOCK_HZ * 64UL  / AY_SAMPLE_RATE))
#define AY_ENV_STEP_Q10    ((uint32_t)(AY_CLOCK_HZ * 4UL   / AY_SAMPLE_RATE))

// ─────────────────────────────────────────────────────────────────────────────
class AY3891 {
public:
    AY3891();

    // Init / reset
    void    begin();
    void    reset();

    // Interfaccia Z80 (porte 0xA0 / 0xA1 / 0xA2)
    void    selectRegister(uint8_t reg);   // OUT 0xA0
    void    writeData(uint8_t value);       // OUT 0xA1
    uint8_t readData() const;               // IN  0xA2

    uint8_t getSelectedRegister() const { return _selReg; }

    // Stato joystick porta A e B
    void    setPortA(uint8_t state)  { _portA = state; }
    uint8_t getPortA()         const { return _portA;  }
    void    setPortB(uint8_t state)  { _portB = state; }
    uint8_t getPortB()         const { return _portB;  }

    // Avanza il chip di un campione e restituisce l'uscita mixata dei 3 canali
    // (0 .. ~32640, unipolare). Chiamata da AudioOut in base ai cicli emulati.
    HOT uint16_t renderSample();

private:
    uint8_t _regs[16];
    uint8_t _selReg;
    uint8_t _portA;
    uint8_t _portB;

    // ── Canali tono ──────────────────────────────────────────────────────────
    struct ToneCh {
        uint32_t accum;
        uint8_t  out;
    };
    ToneCh _chA, _chB, _chC;

    // Periodi (aggiornati a ogni scrittura nei registri 0-6, mai 0)
    uint16_t _perA, _perB, _perC;
    uint8_t  _perN;

    // ── Rumore ───────────────────────────────────────────────────────────────
    uint32_t _noiseAccum;
    uint32_t _noiseLFSR;
    uint8_t  _noiseOut;

    // ── Envelope (modello counter + attack XOR, come su openMSX/MAME) ─────
    uint32_t _envAccum;
    uint8_t  _envCounter;
    uint8_t  _envAttack;
    bool     _envHolding;
    uint8_t  _envVol;
    uint16_t _envLevel;

    // ── Livelli canale precalcolati ───────────────────────────────────────────
    uint16_t _levelA;
    uint16_t _levelB;
    uint16_t _levelC;

    static const uint8_t _volLUT[16];
    uint16_t _volLUT16[16];             // _volLUT × 128/3: tre canali al massimo ~= 32640

    void     _updatePeriods();
    void     _stepTone(ToneCh& ch, uint16_t period);
    void     _stepNoise(uint8_t noisePeriod);
    void     _stepEnvelope();
    void     _initEnvelope();
    uint16_t _mixSample();
};
