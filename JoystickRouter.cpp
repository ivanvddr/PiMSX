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
#include "JoystickRouter.h"
#include "TMS9918.h"

extern TMS9918 vdp;

volatile uint8_t g_joyPort = JOY_PORT_DEFAULT;
static volatile bool g_portSwitchRequested = false;
static volatile uint32_t lastSwitchMs = 0;

static void portSwitchISR() {
  const uint32_t now = millis();
  if (now - lastSwitchMs < JOY_PORT_SWITCH_DEBOUNCE_MS) {
    return;
  }
  lastSwitchMs = now;
  g_portSwitchRequested = true;
}

void joyPortBegin() {
  pinMode(JOY_PORT_SWITCH_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(JOY_PORT_SWITCH_PIN), portSwitchISR, FALLING);
  Serial.printf("Joystick singolo: switch porta su GP%d, porta iniziale %u\n",
                JOY_PORT_SWITCH_PIN, (unsigned)g_joyPort);
}

void joyPortShowMessage() {
  vdp.postMessage(g_joyPort == 1 ? "JOYSTICK ON PORT 1" : "JOYSTICK ON PORT 2", JOY_MSG_DURATION_MS);
}

void joyPortService() {
  if (!g_portSwitchRequested) {
    return;
  }
  g_portSwitchRequested = false;
  g_joyPort = (g_joyPort == 1) ? 2 : 1;
  Serial.printf("Joystick -> porta %u\n", (unsigned)g_joyPort);
  joyPortShowMessage();
}
