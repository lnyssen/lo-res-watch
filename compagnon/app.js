// Lo-Res, appli compagnon de la montre (page web, Chrome ou Edge).
// Liaison : Bluetooth LE via Web Bluetooth. Le contrat avec le firmware est dans PROTOCOLE.md.
{
const NB = '\u00a0';

// ---------- contrat Bluetooth (identique au firmware, voir PROTOCOLE.md) ----------
const BLE = {
  SERVICE:  '9e1bab22-832b-4165-b176-a4951e955fcd',
  REGLAGES: 'bf46b159-deb2-4730-88ae-6d73b72f8374', // lecture, écriture, notification : JSON des réglages
  ETAT:     '4a215933-d78a-4874-bb04-81dd7dbbe64b', // lecture, notification : JSON batterie, iPhone, version
  COMMANDE: 'ddcae8ec-9d02-4263-a91b-2236eda968b8', // écriture : JSON {"c": "..."}
  APPLIS:   'b8fda103-24bd-4de1-b166-e869a154bf43'  // lecture, écriture, notification : filtres de notifications
};

// ---------- données ----------
const CADRANS = [
  {id:'simple',nom:'Simple',desc:'Date, batterie, l’heure en grand et le réveil. Rien qui bouge.'},
  {id:'signal',nom:'Signal',desc:'Heure rayée, onde des secondes, journée en 24 barres.'},
  {id:'binaire',nom:'Binaire',desc:'Horloge 8-4-2-1 en cases rayées.'},
  {id:'journee',nom:'Journée',desc:'Les 1 440 minutes du jour en 24 × 60 points.'},
  {id:'lissajous',nom:'Lissajous',desc:'Une figure tirée de l’heure et des minutes.'}
];
const APPLIS = [
  {id:'msg',nom:'Messages'},{id:'cal',nom:'Calendrier'},{id:'mail',nom:'Mail'},
  {id:'tel',nom:'Téléphone'},{id:'whatsapp',nom:'WhatsApp'},{id:'colis',nom:'Bpost'},{id:'insta',nom:'Instagram'}
];
// accent : un seul à la fois, posé sur ce qui bouge ou ce qui est actif (identique à la maquette montre)
const ACCENTS = [{id:'aucun',nom:'Aucun',c:null},{id:'violet',nom:'Violet',c:'#8570FF'},{id:'bleu',nom:'Bleu',c:'#4AA8FF'},
  {id:'menthe',nom:'Menthe',c:'#3FD9A0'},{id:'ambre',nom:'Ambre',c:'#FFB23F'},{id:'rose',nom:'Rose',c:'#FF6FB5'}];
const HEXA = /^#[0-9a-f]{6}$/i;
const JOURS = ['L','M','M','J','V','S','D'];
const NOMS_JOURS = ['lundi','mardi','mercredi','jeudi','vendredi','samedi','dimanche'];
const DEFAUT = {
  cadran:'simple', accent:'aucun', accentPerso:'#8570ff', secondes:true, meteoCadran:true, notifCadran:true,
  lum:80, lumAuto:true, nuitOn:true, nuitDe:'23:00', nuitA:'07:00', sons:true, vib:true, aod:false, lever:true, veille:'8', retourner:true, ndd:true, nddDe:'22:30', nddA:'07:00', eco:'auto',
  reveilActif:true, revH:'07:30', jours:[1,1,1,1,1,0,0], repousser:true,
  rappel:true, rappelH:'21:00', seuil:30,
  min:[1,3,5,10,15,20,30,60], wifi:true, iphone:true, casio:true, o:'24578', m:0,
  ville:'Bruxelles',
  applis:{msg:{voir:1,ecran:1,bip:1},cal:{voir:1,ecran:1,bip:1},mail:{voir:1,ecran:0,bip:0},tel:{voir:1,ecran:1,bip:1},whatsapp:{voir:1,ecran:1,bip:0},colis:{voir:1,ecran:0,bip:0},insta:{voir:0,ecran:0,bip:0}}
};
let R;
try { R = Object.assign(structuredClone(DEFAUT), JSON.parse(localStorage.getItem('lores')||localStorage.getItem('picot-mac')||'{}')) } catch(e){ R = structuredClone(DEFAUT) }
// filtres d’avant « Allume l’écran » : une appli affichée allumait l’écran
Object.values(R.applis).forEach(a=>{ if(a.ecran===undefined) a.ecran=a.voir });
if(!Array.isArray(R.mesures)) R.mesures=[];

// mode : 'aucun' | 'demo' | 'ble'
const L = {mode:'aucun', device:null, car:{}, etat:null};
const $ = id => document.getElementById(id);
const enc = new TextEncoder(), dec = new TextDecoder();

// ---------- liaison Bluetooth ----------
// Le JSON des réglages doit rester sous 512 octets : heures de nuit en écriture courte
const COURTS = ['reseaux','wifiChoix','wifiChoixAttente','nuitOn','nuitDe','nuitA','tram1On','tram1De','tram1A','tram2On','tram2De','tram2A','attente','stibEnvoyee','mdpEnvoye','mesures'];
const reglagesMontre = () => {
  const {applis, ssid, ville, freqMeteo, agendas, trams, ...r} = R;
  COURTS.forEach(k=>delete r[k]);
  r.nuit = R.nuitOn ? R.nuitDe+'-'+R.nuitA : '';
  for(const k of Object.keys(r)) if(/^(tram|stib)/i.test(k)) delete r[k];
  if(enc.encode(JSON.stringify(r)).length > 512){
    for(const k of Object.keys(r)) if(typeof r[k]==='boolean') r[k]=Number(r[k]);
  }
  return r;
};
function depuisMontre(j){   // réglages renvoyés par la montre → forme de l’appli
  if(typeof j.nuit==='string'){ R.nuitOn=!!j.nuit; if(j.nuit){ [R.nuitDe,R.nuitA]=j.nuit.split('-') } delete j.nuit }
  Object.assign(R, j);
}
// Le Bluetooth n’accepte qu’une opération à la fois (« GATT operation already in progress ») :
// toutes les lectures et écritures passent par cette file, une après l’autre.
let fileGatt = Promise.resolve();
function enFile(op){
  const p = fileGatt.then(async ()=>{
    try{ return await op() }
    catch(err){   // une opération lancée par le navigateur lui-même peut encore tourner : un second essai
      if(!/in progress/i.test(err.message)) throw err;
      await new Promise(r=>setTimeout(r,150)); return await op();
    }
  });
  fileGatt = p.catch(()=>{});
  return p;
}
async function ecrire(car, obj){
  const c = L.car[car]; if(!c) return;
  const data = enc.encode(JSON.stringify(obj));
  if(data.length > 512) throw new Error('message trop long ('+data.length+' octets)');
  await enFile(()=>c.writeValueWithResponse(data));
}
async function envoyer(quoi){
  if(L.mode!=='ble') return;
  try{
    if(quoi==='applis') await ecrire('APPLIS', R.applis);
    else if(quoi==='wifi') await ecrire('COMMANDE', {c:'meteo', ville:R.ville});
    else await ecrire('REGLAGES', reglagesMontre());
  return true;
  }catch(e){ montrer('Envoi impossible : '+e.message); return false }
}
async function connecterBle(){
  L.device = await navigator.bluetooth.requestDevice({filters:[{services:[BLE.SERVICE]},{namePrefix:'Lo-Res'}], optionalServices:[BLE.SERVICE]});
  L.device.addEventListener('gattserverdisconnected', ()=>{ L.mode='aucun'; L.car={}; log('Montre déconnectée'); majTout() });
  const serveur = await L.device.gatt.connect();
  const svc = await serveur.getPrimaryService(BLE.SERVICE);
  for(const k of ['REGLAGES','ETAT','COMMANDE','APPLIS']) L.car[k] = await svc.getCharacteristic(BLE[k]);
  const lire = async k => JSON.parse(dec.decode(await enFile(()=>L.car[k].readValue())));
  L.etat = await lire('ETAT');
  L.car.ETAT.addEventListener('characteristicvaluechanged', e=>{ L.etat = JSON.parse(dec.decode(e.target.value)); majTout() });
  L.car.REGLAGES.addEventListener('characteristicvaluechanged', e=>{ depuisMontre(JSON.parse(dec.decode(e.target.value))); sauverLocal(); majTout() });
  await enFile(()=>L.car.ETAT.startNotifications()); await enFile(()=>L.car.REGLAGES.startNotifications());
  L.mode = 'ble';
  // la montre reçoit l’heure du Mac, puis les réglages gardés ici
  await ecrire('COMMANDE', {c:'heure', t:Math.floor(Date.now()/1000), tz:-new Date().getTimezoneOffset()});
  await envoyer('reglages'); await envoyer('applis'); await envoyerAttente();
  log('Connectée à '+(L.device.name||'Lo-Res')+' · heure et réglages envoyés');
}
async function commande(c){
  if(L.mode==='ble'){ try{ await ecrire('COMMANDE',{c}) }catch(e){ montrer('Commande impossible : '+e.message); return false } }
  return true;
}

// ---------- état local et retours ----------
function sauverLocal(){ try{ localStorage.setItem('lores', JSON.stringify(R)); localStorage.removeItem('picot-mac') }catch(e){} }
let dernierEnvoi=0;
async function sauver(quoi, canal='reglages'){
  sauverLocal();
  const id=++dernierEnvoi, zone=$('envoi');
  majTout();
  if(L.mode!=='ble'){
    zone.textContent=L.mode==='demo' ? quoi+' simulé en démo' : quoi+' gardé pour la prochaine connexion';
    return;
  }
  zone.textContent=quoi+' en cours d’envoi…';
  const ok=await envoyer(canal);
  if(id===dernierEnvoi) zone.textContent=quoi+(ok?' transmis par Bluetooth':' gardé ici · échec de transmission');
}
function montrer(t, demo=false){ $('bandeauTxt').textContent=t; $('demo').hidden=!demo; $('bandeau').classList.add('on') }
function cacher(){ $('bandeau').classList.remove('on') }
function log(t){const j=$('journal'); if(j.textContent==='En attente.') j.textContent=''; j.textContent += new Date().toLocaleTimeString('fr-BE')+'  '+t+'\n'; j.scrollTop=1e9}

// ---------- dessin des cadrans (rectangles pleins, comme sur la montre) ----------
const BLANC='#f4f4f4', GRIS='#c6c6c6', FONCE='#3a3a3a', ROUGE='#ff5a4f';
function ACC(){ if(R.accent==='perso') return HEXA.test(R.accentPerso)?R.accentPerso:BLANC; return ACCENTS.find(a=>a.id===R.accent)?.c || BLANC }
function dessiner(cv, id, d, batt){
  const c = cv.getContext('2d'), W=410, H=502;
  const r=(x,y,w,h,col)=>{c.fillStyle=col;c.fillRect(Math.round(x),Math.round(y),Math.round(w),Math.round(h))};
  const raye=(x,y,w,h,col)=>{for(let k=0;k<h;k+=4) r(x,y+k,w,Math.min(2,h-k),col)};
  const mono=(t,x,y,s,col,al='left')=>{c.font=`600 ${s}px "Satoshi",sans-serif`;c.fillStyle=col;c.textAlign=al;c.fillText(t,x,y)};
  r(0,0,W,H,'#000');
  const A = ACC();
  const hh=d.getHours(), mm=d.getMinutes(), ss=d.getSeconds();
  const hs=String(hh).padStart(2,'0'), ms=String(mm).padStart(2,'0');
  const date=d.toLocaleDateString('fr-BE',{weekday:'short',day:'numeric',month:'short'}).toUpperCase();
  if(id==='signal'){
    mono(hs+':'+ms,205,186,108,BLANC,'center');
    mono(date,36,48,23,BLANC);
    mono('08:42     /     16:39',205,230,20,GRIS,'center');
    for(let x=0;x<318;x+=3){const y=300+Math.sin(x/16+mm)*22*Math.sin(x/90); r(46+x,y,2,2,!R.secondes||x/318<=ss/60?A:FONCE)}
    for(let i=0;i<24;i++) r(46+i*13.3,360,9,i<hh?14:i===hh?22:6,i===hh?A:i<hh?BLANC:FONCE);
    if(R.meteoCadran)mono('7°  Pluie',36,455,30,BLANC);
    if(R.notifCadran)mono('2 NON LUES',374,455,22,BLANC,'right');
  } else if(id==='binaire'){
    const col=[Math.floor(hh/10),hh%10,Math.floor(mm/10),mm%10], x0=60, t=58;
    col.forEach((v,i)=>{const x=x0+i*(t+20)+(i>1?20:0); for(let b=0;b<4;b++){const y=330-b*(t+12);
      if((v>>b)&1) raye(x,y,t,t,i===3?A:BLANC); else {r(x,y,t,2,FONCE);r(x,y+t-2,t,2,FONCE);r(x,y,2,t,FONCE);r(x+t-2,y,2,t,FONCE)}}
      mono(String(v),x+t/2,420,22,GRIS,'center')});
    mono(date,205,80,20,GRIS,'center');
  } else if(id==='journee'){
    const p=5, x0=(W-60*p)/2, y0=110, maintenant=hh*60+mm;
    for(let h=0;h<24;h++) for(let m=0;m<60;m++){const k=h*60+m; r(x0+m*p,y0+h*(p+3),3,3,k<maintenant?FONCE:k===maintenant?A:'#161616')}
    r(x0-10,y0+hh*(p+3),4,4,A);
    mono(hs+':'+ms,205,80,40,BLANC,'center'); mono(date,205,440,20,GRIS,'center');
  } else {
    const aFreq=(hh%12)||12, B=Math.floor(mm/5)+1, cx=205, cy=220, R0=150;
    for(let i=0;i<900;i++){const t=i/900*Math.PI*2; r(cx+Math.sin(aFreq*t+Math.PI/2)*R0-1, cy+Math.sin(B*t)*R0-1, 3, 3, BLANC)}
    mono(hs+':'+ms,40,450,40,A); mono(date,370,450,18,GRIS,'right');
  }
  // batterie, visible partout
  mono(batt+'%',374,48,24,batt<=20?ROUGE:BLANC,'right');
}

// ---------- construction ----------
$('cadrans').innerHTML = CADRANS.map(c=>`<button class="cad" data-id="${c.id}"><canvas width="410" height="502" aria-hidden="true"></canvas><b>${c.nom}</b><span>${c.desc}</span></button>`).join('');
$('jours').innerHTML = JOURS.map((j,i)=>`<button data-i="${i}" aria-label="${NOMS_JOURS[i]}">${j}</button>`).join('');
$('applis').innerHTML = APPLIS.map(a=>`<div class="ligne"><div class="lib">${a.nom}</div><div style="display:flex;gap:18px;align-items:center;font-size:13px;color:var(--mute)">Afficher <button class="inter" role="switch" data-app="${a.id}" data-k="voir" aria-label="Afficher ${a.nom}"></button> Allume l’écran <button class="inter" role="switch" data-app="${a.id}" data-k="ecran" aria-label="${a.nom} allume l’écran"></button> Bip <button class="inter" role="switch" data-app="${a.id}" data-k="bip" aria-label="Bip pour ${a.nom}"></button></div></div>`).join('');

$('accents').innerHTML = ACCENTS.map(a=>`<button data-id="${a.id}"><span class="pastille" style="background:${a.c||'transparent'}"></span>${a.nom}</button>`).join('')
  + `<button data-id="perso"><span class="pastille" id="pastillePerso"></span><span class="m" id="accentV"></span></button><input type="color" id="accentPerso" aria-label="Autre couleur">`;
$('accents').addEventListener('click',e=>{const b=e.target.closest('button'); if(!b) return; R.accent=b.dataset.id; sauver('Accent '+(b.dataset.id==='perso'?R.accentPerso.toUpperCase():b.textContent))});
$('accentPerso').addEventListener('input',e=>{R.accentPerso=e.target.value; R.accent='perso'; majTout()});
$('accentPerso').addEventListener('change',()=>sauver('Accent '+R.accentPerso.toUpperCase()));
$('cadrans').addEventListener('click',e=>{const b=e.target.closest('.cad'); if(!b) return; R.cadran=b.dataset.id; sauver('Cadran '+b.querySelector('b').textContent)});
$('jours').addEventListener('click',e=>{const b=e.target.closest('button'); if(!b) return; R.jours[b.dataset.i]=R.jours[b.dataset.i]?0:1; sauver('Réveil')});
document.addEventListener('click',e=>{
  const s=e.target.closest('.inter'); if(!s) return;
  if(s.dataset.ecran){ R.m ^= 1 << Number(s.dataset.ecran); sauver('Écrans'); return }
  if(s.dataset.app){const a=R.applis[s.dataset.app]; a[s.dataset.k]=a[s.dataset.k]?0:1; if(!a.voir){ a.bip=0; a.ecran=0 } sauver('Filtre de notifications','applis')}
  else {R[s.dataset.r]=!R[s.dataset.r]; sauver('Réglage')}
});
document.querySelectorAll('.seg[data-seg]').forEach(g=>g.addEventListener('click',e=>{const b=e.target.closest('button'); if(!b) return; R[g.dataset.seg]=b.dataset.v; sauver('Réglage')}));
const CHAMPS = ['lum','seuil','nddDe','nddA','nuitDe','nuitA','revH','rappelH'];
CHAMPS.forEach(id=>{
  $(id).addEventListener('change',e=>{R[id]=e.target.type==='range'?+e.target.value:e.target.value;
    sauver(id==='revH'?'Réveil':'Réglage')});
  if($(id).type==='range') $(id).addEventListener('input',e=>{R[id]=+e.target.value; majTout()});
});
// ---------- saisies avec bouton Valider ----------
// Mot de passe Wi-Fi et liens d’agenda : envoyés tout de suite si la montre est connectée,
// sinon gardés dans ce navigateur et envoyés à la prochaine connexion, puis effacés d’ici.
if(!R.attente) R.attente = {};
function etat(id, txt, ok){ const e=$(id); if(e){ e.textContent=txt; e.classList.toggle('ok',!!ok) } }
function majEtats(){
  const a=R.attente;
  etat('villeEtat', R.ville ? 'Enregistrée' : '', !!R.ville);
}
async function envoyerAttente(){   // à la connexion : tout ce qui attendait
  for(let i=0;i<NB_RESEAUX;i++) await envoyerReseau(i);
  if(R.wifiChoixAttente){ await envoyerChoix() }
  for(let i=0;i<R.agendas.length;i++){ const g=R.agendas[i]; if(g && g.url) await envoyerAgendaGarde(i) }
  majEtats(); dessinerAgendas();
}
const VALIDER = {
  ville: ()=>{ R.ville=$('ville').value.trim()||'Bruxelles'; sauver('Ville '+R.ville, 'wifi'); majEtats() },
};
document.addEventListener('click', e=>{ const b=e.target.closest('[data-valider]'); if(b && VALIDER[b.dataset.valider]) VALIDER[b.dataset.valider]() });
// Entrée = Valider, dans toute saisie qui a un bouton Valider à côté
document.addEventListener('keydown', e=>{
  if(e.key!=='Enter' || e.target.tagName!=='INPUT') return;
  const b=e.target.closest('.saisie, .ligne')?.querySelector('[data-valider], [data-t-valider], [data-ag-valider], [data-w-valider]');
  if(b){ e.preventDefault(); b.click() }
});
$('ville').value=R.ville; majEtats();

const echap = v => String(v??'').replace(/[&<>"]/g, c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
// réseaux Wi-Fi : jusqu’à 5, l’ordre = l’ordre de préférence de la montre en automatique.
// R.reseaux[i] = null | {nom, mdp?, retirer?} ; mdp ou retirer présents = pas encore parti vers la montre.
const NB_RESEAUX = 5;
if(!Array.isArray(R.reseaux)){
  R.reseaux = Array(NB_RESEAUX).fill(null);
  if(R.ssid){ R.reseaux[0] = R.attente.mdp!=null ? {nom:R.ssid, mdp:R.attente.mdp} : {nom:R.ssid} }   // ancienne version : un seul réseau
  delete R.attente.mdp; delete R.mdpEnvoye; delete R.ssid; sauverLocal();
}
if(R.wifiChoix==null) R.wifiChoix = -1;
function dessinerReseaux(){
  $('reseaux').innerHTML = R.reseaux.map((r,i)=>{
    const etatTxt = !r ? 'Libre' : r.retirer ? 'Retrait envoyé à la prochaine connexion' : r.mdp!=null ? 'Gardé ici, envoyé à la prochaine connexion' : 'Enregistré sur la montre';
    return `<div class="ligne"><div class="lib"><div style="display:flex;align-items:center;gap:10px;margin-bottom:4px"><span class="num" style="width:12px">${i+1}</span><input class="champ" data-w-nom="${i}" aria-label="Nom du réseau ${i+1}" placeholder="${i===NB_RESEAUX-1?'Ex. iPhone (partage)':'Nom du réseau'}" style="width:200px"></div><small class="${r&&!r.retirer?'ok':''}">${etatTxt}</small></div>
    <div class="saisie"><input class="champ" type="password" data-w-mdp="${i}" aria-label="Mot de passe du réseau ${i+1}" placeholder="${r&&!r.retirer?'Nouveau mot de passe':'Mot de passe'}" style="width:200px" autocomplete="off"><button class="btn" data-w-valider="${i}">Valider</button>${r&&!r.retirer?`<button class="btn" data-w-retirer="${i}">Retirer</button>`:''}</div></div>`}).join('');
  document.querySelectorAll('[data-w-nom]').forEach(e=>{ const r=R.reseaux[+e.dataset.wNom]; e.value=r&&!r.retirer?r.nom:'' });
  const choix=[[-1,'Auto'], ...R.reseaux.map((r,i)=>[i,r&&!r.retirer?r.nom:null]).filter(x=>x[1])];
  if(!choix.some(c=>c[0]===R.wifiChoix)) R.wifiChoix=-1;
  $('choixReseau').innerHTML = choix.map(([n,nom])=>`<button data-w-choix="${n}" aria-pressed="${n===R.wifiChoix}">${echap(nom)}</button>`).join('');
  etat('choixEtat', R.wifiChoixAttente ? 'Choix gardé ici, envoyé à la prochaine connexion' : R.wifiChoix<0 ? 'Dernier réseau connu, puis les autres réseaux disponibles.' : 'Seulement ce réseau, jusqu’à ce que tu remettes Auto', !R.wifiChoixAttente);
}
async function envoyerReseau(i){   // envoie ce qui attend pour l’emplacement i ; true si parti
  const r=R.reseaux[i]; if(!r || (r.mdp==null && !r.retirer) || L.mode!=='ble') return false;
  try{
    await ecrire('COMMANDE', r.retirer ? {c:'wifi', n:i, ssid:'', mdp:''} : {c:'wifi', n:i, ssid:r.nom, mdp:r.mdp});
    if(r.retirer) R.reseaux[i]=null; else delete r.mdp;
    sauverLocal(); dessinerReseaux(); return true;
  }catch(err){ montrer('Envoi impossible : '+err.message); return false }
}
async function envoyerChoix(){
  if(L.mode!=='ble'){ R.wifiChoixAttente=true; sauverLocal(); return false }
  try{ await ecrire('COMMANDE',{c:'wifi-choix', n:R.wifiChoix}); delete R.wifiChoixAttente; sauverLocal(); return true }
  catch(err){ montrer('Envoi impossible : '+err.message); return false }
}
$('reseaux').addEventListener('click', async e=>{
  const v=e.target.closest('[data-w-valider]'), x=e.target.closest('[data-w-retirer]');
  if(v){
    const i=+v.dataset.wValider, nom=document.querySelector(`[data-w-nom="${i}"]`).value.trim().slice(0,32), mdp=document.querySelector(`[data-w-mdp="${i}"]`).value;
    if(!nom){ montrer('Il faut le nom du réseau, exactement comme sur l’iPhone.'); return }
    const avant=R.reseaux[i];
    if(avant && !avant.retirer && avant.nom===nom && !mdp){ montrer('Rien de changé : tape le mot de passe pour le remplacer.'); return }
    cacher(); R.reseaux[i]={nom, mdp}; sauverLocal(); dessinerReseaux();
    $('envoi').textContent = await envoyerReseau(i) ? `Réseau « ${nom} » envoyé à la montre` : `Réseau « ${nom} » gardé, envoyé à la prochaine connexion`;
  }
  if(x){
    const i=+x.dataset.wRetirer, nom=R.reseaux[i].nom; R.reseaux[i]={nom, retirer:true};
    if(R.wifiChoix===i) R.wifiChoix=-1;
    sauverLocal(); dessinerReseaux();
    $('envoi').textContent = await envoyerReseau(i) ? `Réseau « ${nom} » retiré de la montre` : `Retrait de « ${nom} » envoyé à la prochaine connexion`;
  }
});
$('choixReseau').addEventListener('click', async e=>{
  const b=e.target.closest('[data-w-choix]'); if(!b) return;
  R.wifiChoix=+b.dataset.wChoix; sauverLocal();
  const nom = R.wifiChoix<0 ? 'automatique' : R.reseaux[R.wifiChoix].nom;
  $('envoi').textContent = await envoyerChoix() ? `Wi-Fi : ${nom}` : `Wi-Fi ${nom} : envoyé à la prochaine connexion`;
  dessinerReseaux();
});
dessinerReseaux();


// agendas (liens iCal) : le lien part une fois vers la montre, seul le nom est gardé ici
const NB_AGENDAS = 8;
if(!Array.isArray(R.agendas)) R.agendas = Array(NB_AGENDAS).fill(null);
function dessinerAgendas(){
  $('agendas').innerHTML = R.agendas.map((g,i)=>{
    const etatTxt = !g ? 'Aucun lien' : g.url ? 'Lien gardé ici, envoyé à la prochaine connexion' : 'Lien envoyé à la montre';
    return `<div class="ligne"><div class="lib"><input class="champ" data-ag-nom="${i}" aria-label="Nom de l’agenda ${i+1}" placeholder="Nom, ex. Perso" style="width:160px;margin-bottom:4px"><small class="${g?'ok':''}">${etatTxt}</small></div>
    <div class="saisie"><input class="champ" type="password" data-ag-url="${i}" aria-label="Lien iCal de l’agenda ${i+1}" placeholder="${g?'Remplacer le lien':'Coller le lien iCal'}" style="width:220px" autocomplete="off"><button class="btn" data-ag-valider="${i}">Valider</button>${g?`<button class="btn" data-ag-retirer="${i}">Retirer</button>`:''}</div></div>`}).join('');
  document.querySelectorAll('[data-ag-nom]').forEach(e=>{ const g=R.agendas[+e.dataset.agNom]; e.value=g?g.nom:'' });
}
async function envoyerAgenda(n, nom, url){   // true si parti vers la montre
  if(L.mode!=='ble') return false;
  try{ await ecrire('COMMANDE',{c:'agenda', n, nom, url}); return true }catch(err){ montrer('Envoi impossible : '+err.message); return false }
}
async function envoyerAgendaGarde(i){
  const g=R.agendas[i]; if(!g || !g.url) return;
  if(await envoyerAgenda(i, g.nom, g.url)){ delete g.url; sauverLocal(); $('envoi').textContent=`Agenda « ${g.nom} » envoyé à la montre` }
}
$('agendas').addEventListener('click', async e=>{
  const v=e.target.closest('[data-ag-valider]'), r=e.target.closest('[data-ag-retirer]');
  if(v){
    const i=+v.dataset.agValider, champ=document.querySelector(`[data-ag-url="${i}"]`);
    const nom=(document.querySelector(`[data-ag-nom="${i}"]`).value.trim()||`Agenda ${i+1}`).slice(0,20);
    const url=champ.value.trim().replace(/^webcal:/i,'https:');
    if(!url){
      if(R.agendas[i]){ R.agendas[i].nom=nom; sauverLocal(); $('envoi').textContent=`Nom « ${nom} » enregistré` } else champ.focus();
      return;
    }
    if(!/^https:\/\//i.test(url)){ montrer('Le lien doit commencer par https:// ou webcal://'); return }
    cacher(); R.agendas[i]={nom, url}; sauverLocal();
    await envoyerAgendaGarde(i);
    if(R.agendas[i].url) $('envoi').textContent=`Agenda « ${nom} » gardé, envoyé à la prochaine connexion`;
    dessinerAgendas();
  } else if(r){
    const i=+r.dataset.agRetirer, g=R.agendas[i];
    if(g && !g.url && L.mode!=='ble'){ montrer('Ce lien est déjà sur la montre : connecte-la pour le retirer.'); return }
    if(g && !g.url) await envoyerAgenda(i, '', '');
    R.agendas[i]=null; sauverLocal(); dessinerAgendas(); $('envoi').textContent='Agenda retiré';
  }
});
dessinerAgendas();

// navigation, avec ancre (#reglages, #reveil…)
const groupes={cadran:['cadran'],ecrans:['ecrans'],reveil:['reveil','minuteur'],reglages:['reglages'],batterie:['batterie'],wifi:['wifi','firmware']};
let vue='cadran';
function apercuVue(nom){
  vue=nom;
  const image=$('exemple'), cv=$('apercu');
  const correspondance={notifs:'notifications',batterie:'toujours-allume',wifi:'reglages',firmware:'reglages',ecrans:'minuteur'};
  const f=correspondance[nom]||nom;
  const dynamique=['cadran','reveil','minuteur'].includes(f);
  image.hidden=dynamique; cv.hidden=!dynamique;
  if(!dynamique) image.src='/apercus/'+f+'.png';
  dessinerTout();
}
function ouvrir(nom){
  const groupe=Object.keys(groupes).find(g=>groupes[g].includes(nom))||'cadran';
  document.querySelectorAll('#nav button').forEach(x=>x.setAttribute('aria-current',x.dataset.s===groupe));
  document.querySelectorAll('section').forEach(s=>s.classList.toggle('on',groupes[groupe].includes(s.id.slice(2))));
  apercuVue(groupes[groupe].includes(nom)?nom:groupe);
}
$('nav').addEventListener('click',e=>{const b=e.target.closest('button[data-s]'); if(!b)return;history.replaceState(null,'','#'+b.dataset.s);ouvrir(b.dataset.s)});
addEventListener('hashchange',()=>ouvrir(location.hash.slice(1)));
document.querySelector('.contenu').addEventListener('click',e=>{
  const section=e.target.closest('section');if(!section)return;
  const ligne=e.target.closest('#ordre .ligne');
  const nom=ligne?({2:'meteo',4:'agenda',5:'minuteur',7:'chrono',8:'reveil'})[ligne.querySelector('.inter').dataset.ecran]:section.id.slice(2);
  if(nom!==vue)apercuVue(nom);
});
$('presets').innerHTML=DEFAUT.min.map((_,i)=>`<label>Durée ${i+1}<input class="champ" type="number" min="1" max="99" step="1" inputmode="numeric" data-min="${i}"></label>`).join('');
$('presets').addEventListener('change',e=>{
  const i=+e.target.dataset.min, v=e.target.valueAsNumber;
  if(!Number.isInteger(v)||v<1||v>99){e.target.value=R.min[i];montrer('Choisis une durée de 1 à 99 minutes.');return}
  R.min[i]=v;sauver('Minuteur');
});
// ---------- connexion ----------
$('connecter').addEventListener('click',async ()=>{
  if(L.mode==='ble'){ L.device?.gatt.disconnect(); return }
  if(L.mode==='demo'){ L.mode='aucun'; L.etat=null; cacher(); majTout(); return }
  if(!navigator.bluetooth){ montrer('Ce navigateur ne parle pas au Bluetooth. Ouvre la page dans Chrome ou Edge sur ton Mac (Safari et l’iPhone ne le permettent pas).', true); return }
  try{ cacher(); $('connecter').textContent='Recherche…'; await connecterBle(); cacher() }
  catch(e){
    L.mode='aucun';
    const annule = e.name==='NotFoundError';
    montrer(annule ? 'Aucune montre choisie. Si elle n’apparaît pas, vérifie qu’elle est allumée avec le firmware Lo-Res.' : 'Connexion impossible : '+e.message, true);
  }
  majTout();
});
$('demo').addEventListener('click',()=>{ L.mode='demo'; L.etat={batt:78, iphone:true, version:'démo'}; cacher(); log('Démo : montre simulée'); majTout() });
$('sonner').addEventListener('click',async ()=>{ if(await commande('sonner')){ $('envoi').textContent='La montre bipe (3 bips courts).'; log('Faire sonner la montre') } });
$('essaiReveil').addEventListener('click',async ()=>{
  if(L.mode==='aucun'){ $('envoi').textContent='Connecte d’abord la montre.'; return }
  if(await commande('essai-reveil')) $('envoi').textContent='Essai du réveil envoyé.';
});

// installation comme appli (Chrome et Edge)
if('serviceWorker' in navigator) navigator.serviceWorker.register('/sw.js').catch(()=>{});

// ---------- autonomie mesurée ----------
// Relevés de batterie pris quand la montre est connectée. Aucune estimation avant d’avoir
// au moins 1 h de mesure hors charge et une baisse de 3 points : pas de chiffre inventé.
function noterMesure(){
  const e=L.etat; if(L.mode!=='ble' || !e || typeof e.batt!=='number') return;
  const m=R.mesures, t=Date.now(), der=m[m.length-1];
  if(e.charge){ if(!der || !der.c){ m.push({t, b:e.batt, c:1}); sauverLocal() } return }
  if(der && !der.c && der.b===e.batt && t-der.t<15*60000) return;
  m.push({t, b:e.batt}); if(m.length>300) m.splice(0, m.length-300); sauverLocal();
}
function autonomie(){
  const m=R.mesures; let i=m.length-1; if(i<0) return null;
  while(i>0 && !m[i-1].c) i--;            // depuis la dernière charge
  const a=m[i], z=m[m.length-1]; if(!a || a.c || z.c) return null;
  const h=(z.t-a.t)/3600000, baisse=a.b-z.b;
  if(h<1 || baisse<3) return {h, baisse};
  return {h, baisse, reste: z.b/(baisse/h)};
}
function dureeTxt(h){ const j=Math.floor(h/24), r=Math.round(h-j*24); return j ? `${j}${NB}j ${r}${NB}h` : `${Math.round(h)}${NB}h` }

// ---------- affichage ----------
const lignesOrdre=new Map();
for(const ligne of $('ordre').children){
  const inter=ligne.querySelector('.inter'), id=inter.dataset.ecran;
  lignesOrdre.set(id,ligne);
  for(const sens of [-1,1]){
    const b=document.createElement('button');
    b.className='deplacer'; b.textContent=sens<0?'↑':'↓';
    b.setAttribute('aria-label',(sens<0?'Monter ':'Descendre ')+ligne.querySelector('.lib').textContent);
    b.onclick=()=>{
      const ordre=[...R.o], i=ordre.indexOf(id), j=i+sens;
      if(j<0||j>=ordre.length)return;
      [ordre[i],ordre[j]]=[ordre[j],ordre[i]];
      R.o=ordre.join(''); sauver('Ordre'); if(!b.disabled)b.focus();
    };
    ligne.insertBefore(b,inter);
  }
}
$('sobre').onclick=()=>{ R.aod=false; R.veille='5'; sauver('Veille courte') };
function majTout(){
  document.querySelectorAll('[data-min]').forEach(x=>{if(x!==document.activeElement)x.value=R.min[+x.dataset.min]});
  if(typeof R.o==='string')R.o=R.o.replace(/[36]/g,'');
  if(typeof R.o!=='string'||[...R.o].sort().join('')!=='24578')R.o='24578';
  if($('ordre').dataset.ordre!==R.o){
    $('ordre').dataset.ordre=R.o;
    [...R.o].forEach((id,i)=>{
      const ligne=lignesOrdre.get(id), boutons=ligne.querySelectorAll('.deplacer');
      boutons[0].disabled=i===0; boutons[1].disabled=i===4;
      $('ordre').append(ligne);
    });
  }
  $('conso').textContent='Extinction après '+R.veille+' s · Luminosité '+R.lum+' % · la montre dort dès que l’écran s’éteint';

  const co = L.mode!=='aucun', et = L.etat||{};
  document.querySelectorAll('.cad').forEach(b=>b.setAttribute('aria-pressed', b.dataset.id===R.cadran));
  document.querySelectorAll('#accents button').forEach(b=>b.setAttribute('aria-pressed', b.dataset.id===R.accent));
  $('pastillePerso').style.background=R.accentPerso; $('accentV').textContent=R.accentPerso.toUpperCase();
  if(document.activeElement!==$('accentPerso')) $('accentPerso').value=R.accentPerso;
  document.querySelectorAll('.inter[data-ecran]').forEach(s=>s.setAttribute('aria-checked', !(R.m & (1 << Number(s.dataset.ecran)))));
  document.querySelectorAll('.inter[data-r]').forEach(s=>s.setAttribute('aria-checked', !!R[s.dataset.r]));
  document.querySelectorAll('.inter[data-app]').forEach(s=>s.setAttribute('aria-checked', !!R.applis[s.dataset.app][s.dataset.k]));
  document.querySelectorAll('.seg[data-seg]').forEach(g=>g.querySelectorAll('button').forEach(b=>b.setAttribute('aria-pressed', b.dataset.v===String(R[g.dataset.seg]))));
  document.querySelectorAll('#jours button').forEach(b=>b.setAttribute('aria-pressed', !!R.jours[b.dataset.i]));
  CHAMPS.forEach(id=>{ if(document.activeElement!==$(id)) $(id).value=R[id] });
  noterMesure();
  { const a=autonomie();
    $('autoVal').textContent = a && a.reste ? '≈'+NB+dureeTxt(a.reste) : '—';
    $('autoDetail').textContent = a && a.reste ? `Encore, au rythme mesuré : −${a.baisse}${NB}% en ${dureeTxt(a.h)} depuis la dernière charge`
      : a ? `Mesure en cours : ${dureeTxt(a.h)}, −${a.baisse}${NB}% (il faut au moins 1${NB}h et 3${NB}%)` : 'Mesurée quand la montre est connectée, à partir de la dernière charge'; }
  $('lumVal').textContent=R.lum+NB+'%';
  $('seuilVal').textContent=R.seuil+NB+'%';
  $('navCad').textContent=CADRANS.find(c=>c.id===R.cadran).nom.toUpperCase();
  $('navRev').textContent=R.reveilActif?R.revH:'NON';
  $('etat').classList.toggle('co',co);
  $('aideConnexion').hidden = L.mode==='ble';
  $('etatTxt').textContent = L.mode==='ble' ? (L.device?.name||'Lo-Res')+' connectée' : L.mode==='demo' ? 'Montre simulée (démo)' : 'Montre non connectée';
  $('connecter').textContent = co ? 'Déconnecter' : 'Connecter';
  $('sonner').disabled = !co;
  const b = co && typeof et.batt==='number' ? et.batt : null;
  $('battJ').style.width = b===null ? '0' : b+'%';
  $('battJ').style.background = b!==null && b<=20 ? 'var(--rouge)' : '';
  $('battTxt').textContent = b===null ? '—' : b+NB+'%';
  $('iph').textContent = co ? (et.iphone?'relié':'non relié') : '—';
  $('vMontre').textContent = co && et.version ? et.version : '—';
  dessinerTout();
}
function dessinerTout(){
  const d=new Date(), batt = typeof L.etat?.batt==='number' ? L.etat.batt : 78;
  document.querySelectorAll('.cad').forEach(b=>dessiner(b.querySelector('canvas'), b.dataset.id, d, batt));
  const cv=$('apercu');
  if(vue==='minuteur'||vue==='ecrans'||vue==='reveil'){
    const c=cv.getContext('2d'), reveil=vue==='reveil';
    const mot=(t,x,y,size,gris=false)=>{c.fillStyle=gris?'#bbb':'#fff';c.font=`600 ${size}px Satoshi,sans-serif`;c.textAlign='center';c.fillText(t,x,y)};
    c.fillStyle='#000';c.fillRect(0,0,410,502);
    mot(reveil?'RÉVEIL':'MINUTEUR',99,47,23);mot(batt+'%',343,47,23);
    mot(reveil?R.revH:String(R.min[0]).padStart(2,'0')+':00',205,181,98);
    if(reveil)JOURS.forEach((v,i)=>mot(v,55+i*50,275,26,!R.jours[i]));
    else R.min.forEach((m,i)=>mot(m+'’',75+i%4*86,246+70*Math.floor(i/4),24));
    c.strokeStyle='#eee';c.strokeRect(36,366,338,84);
    mot(reveil?(R.reveilActif?'ACTIVÉ':'DÉSACTIVÉ'):'DÉMARRER',205,416,24);
  }else if(!cv.hidden)dessiner(cv,R.cadran,d,batt);
  $('synchro').textContent = L.mode!=='aucun' ? d.toLocaleTimeString('fr-BE',{hour:'2-digit',minute:'2-digit'})+' · synchronisée' : '—';
}
if(location.hash) ouvrir(location.hash.slice(1));
majTout();
document.fonts.ready.then(dessinerTout);
setInterval(dessinerTout, 1000);
}
