// Lo-Res – montre glitch. Broches et constantes de la carte
// Waveshare ESP32-S3-Touch-AMOLED-2.06.
// Source des broches : https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06
// et examples/arduino/libraries/board_config/pin_config.h du dépôt Waveshare.
#pragma once
#ifdef LORES_HOTE
#include <stdint.h>
#else
#include <Arduino.h>
#endif

#define LORES_VERSION "1.3.1"

// Écran AMOLED 410 × 502, puce CO5300, bus QSPI
#define LCD_SDIO0 4
#define LCD_SDIO1 5
#define LCD_SDIO2 6
#define LCD_SDIO3 7
#define LCD_SCLK 11
#define LCD_CS 12
#define LCD_RESET 8
#define LCD_W 410
#define LCD_H 502
#define LCD_DECALAGE_COL 22  // décalage de colonne donné par l’exemple Waveshare 01_HelloWorld

// Bus I2C partagé : tactile FT3168, IMU QMI8658, RTC PCF85063, PMU AXP2101, codec ES8311
#define I2C_SDA 15
#define I2C_SCL 14
#define TP_INT 38
#define TP_RESET 9
#define TP_ADRESSE 0x38       // FT3168_DEVICE_ADDRESS dans Arduino_DriveBus

// Boutons (wiki) : BOOT = GPIO0, bas = appuyé. PWR lu sur GPIO10 (SYS_OUT), haut = appuyé.
// Un appui de 6 s sur PWR coupe la montre (géré par le matériel).
#define BOUTON_BOOT 0
#define BOUTON_PWR 10

// Audio : ES8311 en I2S, ampli NS4150B activé par GPIO46
#define I2S_MCLK 16
#define I2S_BCLK 41
#define I2S_LRCK 45
#define I2S_DOUT 40
#define I2S_DIN 42
#define AMPLI_ACTIF 46

// Moteur de vibration (schéma Waveshare V1.0) : GPIO18 → transistor MMBT3904, moteur alimenté par ALDO3 de l’AXP2101
#define MOTEUR 18
#define MOTEUR_MV 3000

// Couleurs (RGB565). Noir pur : pixel éteint sur l’AMOLED.
constexpr uint16_t rgb565(uint32_t c) {
  return (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
}
constexpr uint16_t NOIR = 0x0000;
constexpr uint16_t BLANC = rgb565(0xF4F4F4);
constexpr uint16_t GRIS = rgb565(0xC6C6C6);      // plus clair : 0x8A8A8A manquait de contraste au soleil (essai du 21/12)
constexpr uint16_t GRIS_CLAIR = rgb565(0xC8C8C8);
constexpr uint16_t GRIS_PALE = rgb565(0xCFCFCF);
constexpr uint16_t FONCE = rgb565(0x505050);
constexpr uint16_t TRAIT = rgb565(0x262626);
constexpr uint16_t ROUGE = rgb565(0xFF5A4F);  // réservé à la batterie faible

// Bruxelles (météo par défaut, lever et coucher du soleil)
#define LAT_DEFAUT 50.8503f
#define LON_DEFAUT 4.3517f
#define FUSEAU_BRUXELLES "CET-1CEST,M3.5.0,M10.5.0/3"
