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

#include "AY3891.h"

// ============================================================================
// LUT VOLUME LOGARITMICA BASE
// ============================================================================
const uint8_t AY3891::_volLUT[16] = {
//   0     1     2     3     4     5     6     7
     0,    3,    4,    5,    7,   10,   14,   19,
//   8     9    10    11    12    13    14    15
    28,   39,   55,   77,  109,  154,  217,  255
};

// ============================================================================
// COSTRUTTORE
// ============================================================================
AY3891::AY3891()
    : _selReg(0), _portA(0xFF), _portB(0xFF),
      _perA(1), _perB(1), _perC(1), _perN(1),
      _noiseAccum(0), _noiseLFSR(0x1FFFF), _noiseOut(1),
      _envAccum(0), _envCounter(0), _envAttack(0),
      _envHolding(false), _envVol(15), _envLevel(0),
      _levelA(0), _levelB(0), _levelC(0)
{
    memset(_regs,     0, sizeof(_regs));
    memset(_volLUT16, 0, sizeof(_volLUT16));

    _chA = {0, 1};
    _chB = {0, 1};
    _chC = {0, 1};

    _regs[7]  = 0xFF;
    _regs[14] = 0xFF;
    _regs[15] = 0xFF;
}

// ============================================================================
// BEGIN
// ============================================================================
void AY3891::begin() {
    // Livello per canale a 16 bit: 255 × 128/3 = 10880, tre canali = 32640.
    // Il volume d'uscita si regola in PiMSX_config.h (I2S_GAIN_Q8 / PWM_GAIN_Q8).
    for (int i = 0; i < 16; i++) {
        _volLUT16[i] = (uint16_t)((uint32_t)_volLUT[i] * 128u / 3u);
    }

    reset();

    Serial.printf("[PSG] begin: %d Hz, clock %lu Hz, uscita " AUDIO_OUT_NAME "\n",
                  AY_SAMPLE_RATE, (unsigned long)AY_CLOCK_HZ);
}

// ============================================================================
// RESET
// ============================================================================
void AY3891::reset() {
    memset(_regs, 0, sizeof(_regs));
    _regs[7]  = 0xFF;
    _regs[14] = 0xFF;
    _regs[15] = 0xFF;
    _selReg   = 0;
    _portA    = 0xFF;
    _portB    = 0xFF;

    _chA = {0, 1};
    _chB = {0, 1};
    _chC = {0, 1};

    _noiseAccum = 0;
    _noiseLFSR  = 0x1FFFF;
    _noiseOut   = 1;

    _envAccum   = 0;
    _envCounter = 0;
    _envAttack  = 0;
    _envHolding = false;
    _envVol     = 15;
    _envLevel   = _volLUT16[15];

    _levelA = _levelB = _levelC = 0;
    _updatePeriods();
}

// ============================================================================
// INTERFACCIA Z80
// ============================================================================

void AY3891::selectRegister(uint8_t reg) {
    _selReg = reg & 0x0F;
}

void AY3891::_updatePeriods() {
    _perA = ((uint16_t)(_regs[1] & 0x0F) << 8) | _regs[0];
    _perB = ((uint16_t)(_regs[3] & 0x0F) << 8) | _regs[2];
    _perC = ((uint16_t)(_regs[5] & 0x0F) << 8) | _regs[4];
    _perN = _regs[6] & 0x1F;

    if (_perA == 0) _perA = 1;
    if (_perB == 0) _perB = 1;
    if (_perC == 0) _perC = 1;
    if (_perN == 0) _perN = 1;
}

void AY3891::writeData(uint8_t value) {
    switch (_selReg) {
        case 0:  _regs[0] = value;         _updatePeriods(); break;
        case 1:  _regs[1] = value & 0x0F;  _updatePeriods(); break;
        case 2:  _regs[2] = value;         _updatePeriods(); break;
        case 3:  _regs[3] = value & 0x0F;  _updatePeriods(); break;
        case 4:  _regs[4] = value;         _updatePeriods(); break;
        case 5:  _regs[5] = value & 0x0F;  _updatePeriods(); break;
        case 6:  _regs[6] = value & 0x1F;  _updatePeriods(); break;
        case 7:  _regs[7] = value;         break;

        case 8:
            _regs[8] = value & 0x1F;
            if (!(_regs[8] & 0x10)) _levelA = _volLUT16[_regs[8] & 0x0F];
            break;
        case 9:
            _regs[9] = value & 0x1F;
            if (!(_regs[9] & 0x10)) _levelB = _volLUT16[_regs[9] & 0x0F];
            break;
        case 10:
            _regs[10] = value & 0x1F;
            if (!(_regs[10] & 0x10)) _levelC = _volLUT16[_regs[10] & 0x0F];
            break;

        case 11: _regs[11] = value; break;
        case 12: _regs[12] = value; break;

        case 13:
            _regs[13] = value & 0x0F;
            _initEnvelope();
            break;

        case 14: _regs[14] = value; break;
        case 15: _regs[15] = value; break;
    }
}

uint8_t AY3891::readData() const {
    // MSX: il registro 14 e' la porta joystick SELEZIONATA dal bit 6 del reg 15
    // (0 = connettore 1, 1 = connettore 2); il reg 15 e' un'uscita e si rilegge
    // com'e' stato scritto (prima restituiva joystick 2 e sporcava le letture-
    // modifica-scrittura del BIOS).
    if (_selReg == 14) return (_regs[15] & 0x40) ? _portB : _portA;
    if (_selReg == 15) return _regs[15];
    if (_selReg > 15)  return 0xFF;
    return _regs[_selReg];
}

// ============================================================================
// _stepTone
// ============================================================================
inline void AY3891::_stepTone(ToneCh& ch, uint16_t period) {
    ch.accum += AY_TONE_STEP_Q10;
    const uint32_t thresh = (uint32_t)period << 10;
    while (ch.accum >= thresh) {
        ch.accum -= thresh;
        ch.out ^= 1;
    }
}

// ============================================================================
// _stepNoise  –  LFSR 17-bit (right shift). Taps: bit0 xor bit3.
// equivalente al polinomio x^17 + x^14 + 1 come implementato in openMSX.
// ============================================================================
inline void AY3891::_stepNoise(uint8_t noisePeriod) {
    _noiseAccum += AY_NOISE_STEP_Q10;
    const uint32_t thresh = (uint32_t)noisePeriod << 10;
    while (_noiseAccum >= thresh) {
        _noiseAccum -= thresh;
        const uint32_t fb = (_noiseLFSR ^ (_noiseLFSR >> 3)) & 1;
        _noiseLFSR = (_noiseLFSR >> 1) | (fb << 16);
        _noiseOut  = (uint8_t)(_noiseLFSR & 1);
    }
}

// ============================================================================
// _initEnvelope  –  riavvia il generatore (scrittura su R13)
// ============================================================================
void AY3891::_initEnvelope() {
    _envAccum   = 0;
    _envCounter = 0;
    _envAttack  = (_regs[13] >> 2) & 1;
    _envHolding = false;
    _envVol     = _envAttack ? 0 : 15;
    _envLevel   = _volLUT16[_envVol];
}

// ============================================================================
// _stepEnvelope  –  modello hardware-accurate counter + attack XOR
//
//   volume = _envAttack ? _envCounter : (15 - _envCounter)
//
// Fine sweep (counter == 16):
//   !CONT || HOLD  → hold: counter si ferma a 15
//                    CONT+HOLD+ALT: attack ^= 1 (cambia livello di hold)
//   CONT + !HOLD   → continua: counter torna a 0
//                    ALT: attack ^= 1 (alterna direzione)
// ============================================================================
inline void AY3891::_stepEnvelope() {
    _envAccum += AY_ENV_STEP_Q10;
    uint16_t envPeriod = ((uint16_t)_regs[12] << 8) | _regs[11];
    if (envPeriod == 0) envPeriod = 1;
    const uint32_t thresh = (uint32_t)envPeriod << 10;

    while (_envAccum >= thresh) {
        _envAccum -= thresh;
        if (_envHolding) break;

        _envCounter++;
        if (_envCounter == 16) {
            const uint8_t shape    = _regs[13] & 0x0F;
            const bool    cont     = (shape >> 3) & 1;
            const bool    alt      = (shape >> 1) & 1;
            const bool    hold_bit = (shape >> 0) & 1;

            if (!cont || hold_bit) {
                _envCounter = 15;
                _envHolding = true;
                if (cont && alt) _envAttack ^= 1;
            } else {
                _envCounter = 0;
                if (alt) _envAttack ^= 1;
            }
        }
    }

    _envVol   = _envAttack ? _envCounter : (uint8_t)(15 - _envCounter);
    _envLevel = _volLUT16[_envVol];
}

// ============================================================================
// _mixSample  –  3 canali → 16 bit unipolare (0 .. ~32640)
// ============================================================================
inline uint16_t AY3891::_mixSample() {
    const uint8_t mix = _regs[7];

    const uint8_t sigA = ((mix & 0x01) ? 1 : _chA.out) & ((mix & 0x08) ? 1 : _noiseOut);
    const uint8_t sigB = ((mix & 0x02) ? 1 : _chB.out) & ((mix & 0x10) ? 1 : _noiseOut);
    const uint8_t sigC = ((mix & 0x04) ? 1 : _chC.out) & ((mix & 0x20) ? 1 : _noiseOut);

    const uint16_t lvA = sigA ? ((_regs[8]  & 0x10) ? _envLevel : _levelA) : 0;
    const uint16_t lvB = sigB ? ((_regs[9]  & 0x10) ? _envLevel : _levelB) : 0;
    const uint16_t lvC = sigC ? ((_regs[10] & 0x10) ? _envLevel : _levelC) : 0;

    return (uint16_t)(lvA + lvB + lvC);
}

// ============================================================================
// renderSample  –  un campione con i registri attuali (chiamata da AudioOut)
// ============================================================================
HOT uint16_t AY3891::renderSample() {
    _stepTone(_chA, _perA);
    _stepTone(_chB, _perB);
    _stepTone(_chC, _perC);
    _stepNoise(_perN);
    _stepEnvelope();
    return _mixSample();
}
