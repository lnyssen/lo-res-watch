// Garde la page disponible hors ligne. Réseau d’abord, cache en secours.
const CACHE = 'lores-v19';
const FICHIERS = ['/', '/index.html', '/app.js', '/manifest.webmanifest', '/icone-192.png', '/icone-512.png',...['meteo','agenda','reglages','notifications','chrono','toujours-allume'].map(n=>'/apercus/'+n+'.png')];
self.addEventListener('install', e => e.waitUntil(caches.open(CACHE).then(c => c.addAll(FICHIERS)).then(() => self.skipWaiting())));
self.addEventListener('activate', e => e.waitUntil(caches.keys().then(ks => Promise.all(ks.filter(k => k !== CACHE).map(k => caches.delete(k)))).then(() => self.clients.claim())));
self.addEventListener('fetch', e => {
  const url = new URL(e.request.url);
  if(e.request.method!=='GET')return;
  if(url.hostname==='cdn.fontshare.com'||url.hostname==='api.fontshare.com'){
    e.respondWith(caches.open(CACHE).then(async cache=>{
      const hit=await cache.match(e.request);
      if(hit)return hit;
      const response=await fetch(e.request);
      if(response.ok||response.type==='opaque')await cache.put(e.request,response.clone());
      return response;
    }));
    return;
  }
  if(url.origin!==location.origin)return;
  e.respondWith(fetch(e.request).then(r => { const copie = r.clone(); caches.open(CACHE).then(c => c.put(e.request, copie)); return r }).catch(() => caches.match(e.request)));
});
