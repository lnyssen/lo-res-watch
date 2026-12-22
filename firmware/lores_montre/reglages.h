#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "etat.h"

bool reglagesDepuisJson(const char *json, size_t n);   // JSON de l’appli → S.r
size_t reglagesVersJson(char *out, size_t max);        // S.r → JSON
void reglagesCharger();                                // depuis la flash
void reglagesSauver();                                 // vers la flash

// Valeurs gardées en flash et jamais renvoyées : mot de passe Wi-Fi, liens privés des agendas.
String secretLire(const char *cle);
void secretEcrire(const char *cle, const String &v);
