/*
 * Questo file fa parte del progetto piMSX.
 *
 * Copyright (C) 2025 Ivan Vettori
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
#include "MsxMenu.h"
#include "AudioVolume.h"

MsxMenu::MsxMenu(TFT_eSPI* display, FunduinoJoystick* joystick) {
    tft = display;
    joy = joystick;
    
    selectedItem = MENU_BASIC;
    lastSelectedItem = MENU_BASIC;
    lastJoyTime = 0;
    volDirty = false;
    volChangedAt = 0;
    
    logo = nullptr;
    logoWidth = 0;
    logoHeight = 0;
    hasLogo = false;
}

void MsxMenu::setLogo(const unsigned short* logoData, int width, int height) {
    logo = logoData;
    logoWidth = width;
    logoHeight = height;
    hasLogo = (logo != nullptr);
}

void MsxMenu::begin() {
    Serial.println("MsxMenu: Init...");
    draw();
}

void MsxMenu::draw() {
    drawBackground();
    drawLogo();
    drawMenuItems();
    drawCredits();
}

void MsxMenu::drawBackground() {
    tft->fillScreen(TFT_PURPLE);
}

void MsxMenu::drawLogo() {
    if (!hasLogo) {
        // Se non c'è logo, mostra testo "MSX"
        tft->setTextColor(TFT_CYAN);
        tft->setTextSize(3);
        tft->setTextDatum(TC_DATUM); // Top Center
        tft->drawString("MSX", 160, 20);
        return;
    }
    
    // centra logo orizzontalmente
    int logoX = (320 - logoWidth) / 2;
    int logoY = 20;
    
    // abilita swap bytes per RGB565
    tft->setSwapBytes(true);
    tft->pushImage(logoX, logoY, logoWidth, logoHeight, logo, 0x0001);
    tft->setSwapBytes(false);  // ripristina per altri usi
}

void MsxMenu::drawCredits() {
    tft->setTextSize(1);
    tft->setTextColor(TFT_CYAN);
    tft->setTextDatum(BR_DATUM); // basso a destra (BR)
    tft->drawString("@IV MSX emulator", 315, 235);
}

void MsxMenu::drawMenuItems() {
    for (int i = 0; i < MENU_ITEMS_COUNT; i++) {
        drawMenuItem((MenuItem)i, i == selectedItem);
    }
}

void MsxMenu::drawMenuItem(MenuItem item, bool selected) {
    int y = getMenuItemY(item);
    const char* text = getMenuItemText(item);
    char volBuf[24];
    if (item == MENU_VOLUME) {                       // "VOLUME 70%", con le frecce quando e' selezionato
        unsigned pct = (unsigned)audioVolumeLevel() * 100 / AUDIO_VOLUME_STEPS;
        snprintf(volBuf, sizeof(volBuf), selected ? "< VOLUME %u%% >" : "VOLUME %u%%", pct);
        text = volBuf;
    }
    
    // Cancella area voce (per aggiornamento)
    tft->fillRect(0, y - 2, 320, 26, TFT_PURPLE);
    
    // Dimensione testo
    tft->setTextSize(2);
    tft->setTextDatum(TC_DATUM); // in alto centro (TC)
    
    if (selected && item == MENU_VOLUME) {
        tft->setTextColor(TFT_WHITE);
        tft->drawString(text, 160, y);
    } else if (selected) {
        // voce selezionata: disegna '>' prima del testo
        tft->setTextColor(TFT_WHITE);
        
        // calcola posizione del '>'
        int textWidth = strlen(text) * 12; // approssimazione larghezza
        int cursorX = (320 - textWidth) / 2 - 20; // 20px prima del testo
        
        tft->drawString(">", cursorX, y);
        tft->drawString(text, 160, y);
    } else {
        // voce non selezionata
        tft->setTextColor(TFT_CYAN);
        tft->drawString(text, 160, y);
    }
}

int MsxMenu::getMenuItemY(MenuItem item) {
    // Logo termina circa a Y=100 (20 + altezza logo)
    // Inizia menu da Y=110
    int startY = 110;
    int spacing = 35;
    
    return startY + (item * spacing);
}

const char* MsxMenu::getMenuItemText(MenuItem item) {
    switch (item) {
        case MENU_BASIC:
            return "START BASIC";
        case MENU_GAME:
            return "GAMES BROWSER";
        case MENU_VOLUME:
            return "VOLUME";                         // il testo con la percentuale lo compone drawMenuItem()
        /*
        case MENU_BIOS:    
            return "CHOOSE BIOS";
        */
        default:
            return "???";
    }
}

void MsxMenu::adjustVolume(int delta) {
    int l = (int)audioVolumeLevel() + delta;
    if (l < 0) l = 0;
    if (l > AUDIO_VOLUME_STEPS) l = AUDIO_VOLUME_STEPS;
    if (l == (int)audioVolumeLevel()) return;
    audioVolumeSet((uint8_t)l);
    volDirty = true;
    volChangedAt = millis();
    drawMenuItem(MENU_VOLUME, true);
}

MenuAction MsxMenu::update() {
    // Salva il volume in flash a modifiche finite (il core1 non e' ancora partito: la scrittura e' sicura)
    if (volDirty && millis() - volChangedAt > 1500) {
        audioVolumeSave();
        volDirty = false;
    }

    // Leggi joystick
    uint8_t joyState = joy->read();
    
    // debouncing: ignora input troppo veloci
    uint32_t now = millis();
    if (now - lastJoyTime < JOY_DEBOUNCE_MS) {
        return ACTION_NONE;
    }
    
    // UP: selezione precedente
    if (!(joyState & 0x01)) {  // Bit 0 = UP
        lastJoyTime = now;
        
        if (selectedItem > 0) {
            selectedItem = (MenuItem)(selectedItem - 1);
        } else {
            selectedItem = (MenuItem)(MENU_ITEMS_COUNT - 1); // Wrap around
        }
        
        // ridisegna solo se cambiato
        if (selectedItem != lastSelectedItem) {
            drawMenuItem(lastSelectedItem, false);
            drawMenuItem(selectedItem, true);
            lastSelectedItem = selectedItem;
        }
        
        return ACTION_NONE;
    }
    
    // DOWN: selezione successiva
    if (!(joyState & 0x02)) {  // Bit 1 = DOWN
        lastJoyTime = now;
        
        if (selectedItem < MENU_ITEMS_COUNT - 1) {
            selectedItem = (MenuItem)(selectedItem + 1);
        } else {
            selectedItem = (MenuItem)0; // Wrap around
        }
        
        // ridisegna solo se cambiato
        if (selectedItem != lastSelectedItem) {
            drawMenuItem(lastSelectedItem, false);
            drawMenuItem(selectedItem, true);
            lastSelectedItem = selectedItem;
        }
        
        return ACTION_NONE;
    }
    
    // LEFT / RIGHT: regolano il volume quando e' selezionata la voce VOLUME
    if (selectedItem == MENU_VOLUME && (!(joyState & 0x04) || !(joyState & 0x08))) {
        lastJoyTime = now;
        adjustVolume((joyState & 0x04) ? +1 : -1);   // bit 2 = LEFT, bit 3 = RIGHT (0 = premuto)
        return ACTION_NONE;
    }

    // FIRE: conferma selezione
    if (!(joyState & 0x10)) {  // Bit 4 = FIRE
        lastJoyTime = now;
        if (selectedItem == MENU_VOLUME) return ACTION_NONE;   // il volume si regola con sinistra/destra
        
        // Feedback visivo: lampeggio
        drawMenuItem(selectedItem, false);
        delay(100);
        drawMenuItem(selectedItem, true);
        delay(100);
        
        if (volDirty) { audioVolumeSave(); volDirty = false; }
        
        // Ritorna azione corrispondente
        switch (selectedItem) {
            case MENU_BASIC:
                return ACTION_START_BASIC;
            case MENU_GAME:
                return ACTION_START_GAME;
            /*
            case MENU_BIOS:
                return ACTION_START_BIOS;
            */
            default:
                return ACTION_NONE;
        }
    }
    
    return ACTION_NONE;
}