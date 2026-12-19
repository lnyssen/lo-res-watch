# Lo-Res, appli compagnon

Page web qui règle la montre Lo-Res (Waveshare ESP32-S3-Touch-AMOLED-2.06) en Bluetooth : cadran, réglages, réveil, filtres de notifications, Wi-Fi et météo.

- Fonctionne dans **Chrome** ou **Edge** (Web Bluetooth). Safari et l’iPhone ne le permettent pas.
- S’installe comme une appli depuis Chrome (bouton « Installer comme appli sur ce Mac »).
- Sans montre, le bouton « Essayer en démo » simule une connexion.
- Le contrat avec le firmware est dans [PROTOCOLE.md](PROTOCOLE.md).

Aucune étape de compilation : `index.html`, `app.js`, `sw.js` et le manifeste sont servis tels quels (Vercel, sans framework).
