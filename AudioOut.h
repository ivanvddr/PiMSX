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
 * AudioOut - uscita audio del PSG con tempo reale dettato dall'audio
 *
 *   - Il PSG produce campioni in proporzione ai cicli Z80 EMULATI (accumulatore a resto,
 *     nessuna deriva): una scrittura nei registri AY suona al momento giusto, con la
 *     risoluzione di una scanline.
 *   - Il DMA audio (I2S o PWM, clock dal quarzo) consuma i campioni a velocita' reale:
 *     quando il ring e' sopra AUDIO_TARGET_FRAMES l'emulatore aspetta. E' questo che
 *     dà il tempo reale all'emulazione, non piu' micros().
 *   - Guardrail: se il ring scende sotto AUDIO_CRIT_FRAMES (emulazione in ritardo) il PSG
 *     genera campioni di riempimento con lo stato attuale: niente click, l'emulazione
 *     rallenta invece di recuperare a raffica.
 *   - Riserva: se l'uscita audio non parte, il pacing usa il timer a 1 MHz del Pico (quarzo,
 *     indipendente dal clock di sistema): l'emulazione non supera mai il tempo reale.
 */
#pragma once
#include <Arduino.h>
#include "PiMSX_config.h"
#include "AY3891.h"
#if AUDIO_OUTPUT == AUDIO_OUT_PWM
#include "PwmOut.h"
#else
#include <I2S.h>
#endif

struct AudioStats {
  uint32_t fillerSamples = 0;   // campioni generati senza avanzare il tempo emulato (guardrail)
  uint32_t guardTrips    = 0;   // quante volte e' scattato il guardrail
  uint32_t dropped       = 0;   // campioni scartati (ring pieno: non dovrebbe succedere)
  uint32_t waitUs        = 0;   // tempo passato ad aspettare il DMA audio (= margine di CPU)
};

class AudioOut {
public:
  // Una sola volta, sul core che esegue l'emulazione (l'IRQ DMA dell'audio gira su quel core).
  bool begin();
  bool running() const { return _running; }

  // Frame in coda: ring del DMA + campioni preparati ma non ancora scritti.
  HOT uint32_t fillFrames();

  // Tempo emulato trascorso (cicli Z80) -> campioni del PSG con i registri attuali.
  HOT void advance(AY3891& psg, uint32_t z80Cycles);

  // Punto di sincronizzazione: scrive i campioni preparati, applica il guardrail e
  // aspetta finche' l'emulazione e' in anticipo sul DMA audio.
  HOT void pace(AY3891& psg);

  AudioStats stats;

private:
  static const uint32_t STAGE_FRAMES = 32;

  HOT void render(AY3891& psg, uint32_t n);
  HOT void flush();
  HOT uint32_t hwFill();
  HOT void paceByTimer();

#if AUDIO_OUTPUT == AUDIO_OUT_PWM
  PwmOut _out;
#else
  I2S _out{OUTPUT};
#endif
  bool _running = false;
  uint64_t _acc = 0;                    // resto cicli*rate (nessuna deriva)
  int16_t _stage[2 * STAGE_FRAMES];     // frame stereo in attesa di scrittura
  uint32_t _staged = 0;
  int32_t _dcPrev = 0;                  // filtro passa-alto (toglie la componente continua dell'AY)
  int32_t _dcAccQ8 = 0;

  // Pacing di riserva (solo senza audio): cicli emulati dall'ultimo riallineamento
  bool _timerStarted = false;
  uint64_t _timerT0 = 0;
  uint64_t _timerCycles = 0;
};

extern AudioOut audioOut;
