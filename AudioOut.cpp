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
#include "AudioOut.h"
#include "AudioVolume.h"
#include "pico/stdlib.h"

AudioOut audioOut;

bool AudioOut::begin() {
  if (_running) {
    return true;
  }
#if AUDIO_OUTPUT == AUDIO_OUT_I2S
  _out.setBCLK(I2S_BCLK_PIN);          // LRCLK = BCLK+1
  _out.setDATA(I2S_DIN_PIN);
  _out.setBitsPerSample(16);
#endif
  _out.setBuffers(AUDIO_NUM_BUFFERS, AUDIO_WORDS_PER_BUFFER);
  if (!_out.begin(AUDIO_SAMPLE_RATE)) {
    Serial.println(AUDIO_OUT_NAME " begin FAILED");
    return false;
  }
  _acc = 0;
  _staged = 0;
  _dcPrev = 0;
  _dcAccQ8 = 0;
  _running = true;
  Serial.printf(AUDIO_OUT_NAME " ok: %d Hz, ring %d frames (%d ms), target %d ms\n",
                AUDIO_SAMPLE_RATE, (int)AUDIO_RING_FRAMES,
                (int)(AUDIO_RING_FRAMES * 1000u / AUDIO_SAMPLE_RATE),
                (int)(AUDIO_TARGET_FRAMES * 1000u / AUDIO_SAMPLE_RATE));
  return true;
}

HOT uint32_t AudioOut::hwFill() {
  // availableForWrite() = byte liberi (stereo 16/16 => 4 byte per frame)
  int freeFrames = _out.availableForWrite() >> 2;
  int fill = (int)AUDIO_RING_FRAMES - freeFrames;
  return fill < 0 ? 0 : (uint32_t)fill;
}

HOT uint32_t AudioOut::fillFrames() {
  return hwFill() + _staged;
}

HOT void AudioOut::flush() {
  if (!_staged) {
    return;
  }
  const uint32_t freeFrames = (uint32_t)(_out.availableForWrite() >> 2);
  uint32_t n = _staged;
  if (n > freeFrames) {                 // ring pieno: non bloccare mai
    stats.dropped += n - freeFrames;
    n = freeFrames;
  }
  if (n) {
    _out.write((const uint8_t*)_stage, n * 4);
  }
  _staged = 0;
}

// n campioni del PSG -> passa-alto (~14 Hz) -> guadagno -> stereo int16
HOT void AudioOut::render(AY3891& psg, uint32_t n) {
  const int32_t gain = g_audioGainQ8;                  // volume scelto nel menu
  while (n--) {
    const int32_t x = (int32_t)psg.renderSample();      // 0..~32640, unipolare come il chip
    const int32_t d = x - _dcPrev;
    _dcPrev = x;
    _dcAccQ8 += (d << 8) - (_dcAccQ8 >> 8);             // y = x - x1 + (1 - 1/256) * y1
    int32_t s = ((_dcAccQ8 >> 8) * gain) >> 8;
    if (s > 32767) {
      s = 32767;
    } else if (s < -32768) {
      s = -32768;
    }
    _stage[2 * _staged] = (int16_t)s;
    _stage[2 * _staged + 1] = (int16_t)s;
    if (++_staged >= STAGE_FRAMES) {
      flush();
    }
  }
}

HOT void AudioOut::advance(AY3891& psg, uint32_t z80Cycles) {
  if (!_running) {
    _timerCycles += z80Cycles;          // senza audio: conta solo il tempo emulato
    return;
  }
  // cicli emulati -> campioni (accumulatore a resto: nessuna deriva)
  _acc += (uint64_t)z80Cycles * AUDIO_SAMPLE_RATE;
  const uint32_t n = (uint32_t)(_acc / MSX_CPU_CLOCK_HZ);
  _acc -= (uint64_t)n * MSX_CPU_CLOCK_HZ;
  if (n) {
    render(psg, n);
  }
}

// Pacing di riserva senza audio: il tempo emulato non deve superare quello reale.
HOT void AudioOut::paceByTimer() {
  const uint64_t now = time_us_64();
  if (!_timerStarted) {
    _timerStarted = true;
    _timerT0 = now;
    _timerCycles = 0;
    return;
  }
  const uint64_t due = _timerT0 + _timerCycles * 1000000ULL / MSX_CPU_CLOCK_HZ;
  if (now < due) {
    // in anticipo: aspetta l'istante reale che corrisponde ai cicli emulati
    stats.waitUs += (uint32_t)(due - now);
    sleep_until(from_us_since_boot(due));
  } else if (now - due > 50000) {
    // in ritardo di oltre 50 ms (es. caricamento): riallinea, niente recupero a raffica
    _timerT0 = now;
    _timerCycles = 0;
  }
  // riallinea la base ogni minuto emulato (numeri piccoli, nessuna perdita di precisione)
  if (_timerCycles >= (uint64_t)MSX_CPU_CLOCK_HZ * 60u) {
    _timerCycles -= (uint64_t)MSX_CPU_CLOCK_HZ * 60u;
    _timerT0 += 60000000ULL;
  }
}

HOT void AudioOut::pace(AY3891& psg) {
  if (!_running) {
    paceByTimer();
    return;
  }
  flush();

  // GUARDRAIL: ring quasi vuoto -> l'audio ha la precedenza. Il PSG continua con i registri
  // attuali fino a LOW; l'emulazione non recupera a raffica: rallenta, ma il suono resta pulito.
  const uint32_t fill = hwFill();
  if (fill < AUDIO_CRIT_FRAMES) {
    const uint32_t need = AUDIO_LOW_FRAMES - fill;
    render(psg, need);
    flush();
    stats.fillerSamples += need;
    stats.guardTrips++;
  }

  // PACING: siamo in anticipo sul DMA audio -> aspetta (il tempo reale lo detta il quarzo dell'audio)
  if (hwFill() > AUDIO_TARGET_FRAMES) {
    const uint32_t t0 = time_us_32();
    while (hwFill() > AUDIO_TARGET_FRAMES) {
      sleep_us(50);
    }
    stats.waitUs += time_us_32() - t0;
  }
}
