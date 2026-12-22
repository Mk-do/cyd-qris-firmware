#include <Arduino.h>
#include <WebServer.h>

#include "MediaManager.h"
#include "WebUI.h"

extern const char CONFIG_PAGE[] PROGMEM = R"HTML(
<!doctype html><html lang="id"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="theme-color" content="#08111f"><title>CYD QRIS · Setup</title>
<style>
*{box-sizing:border-box}body{margin:0;min-height:100vh;padding:24px 16px 40px;
font:15px/1.5 system-ui,-apple-system,"Segoe UI",sans-serif;color:#e5edf9;
background:radial-gradient(ellipse at 15% 0%,#123b54 0,transparent 42%),
linear-gradient(145deg,#08111f,#101b2c 60%,#111827)}
main{max-width:620px;margin:0 auto}.top{display:flex;align-items:center;gap:12px;margin:4px 2px 28px}
.logo{width:42px;height:42px;border-radius:14px;display:grid;place-items:center;
font-weight:900;font-size:21px;color:#05202a;background:linear-gradient(135deg,#5eead4,#38bdf8);
box-shadow:0 8px 26px #22d3ee33}.brand{font-weight:750;letter-spacing:.02em}
.brand small{display:block;color:#8da4bf;font-size:11px;font-weight:600;letter-spacing:.15em}
.pill{margin-left:auto;border:1px solid #25645e;background:#12332f;color:#86efac;
border-radius:999px;padding:6px 10px;font-size:11px;font-weight:700;letter-spacing:.07em}
h1{font-size:clamp(28px,7vw,39px);line-height:1.12;letter-spacing:-.04em;margin:0 0 10px}
h1 span{color:#5eead4}.intro{color:#9db0c8;margin:0 0 20px;max-width:520px}
.status{border:1px solid #26384e;background:#111e30;border-radius:12px;padding:12px 14px;
color:#b8c8db;font-size:13px;margin:18px 0}.status:before{content:"";display:inline-block;
width:8px;height:8px;border-radius:50%;background:#38bdf8;margin-right:9px}
.error{color:#fda4af}.error:before{background:#fb7185}
form{display:grid;gap:14px}.card{background:#111d2d;border:1px solid #27384e;
border-radius:18px;padding:18px;box-shadow:0 18px 45px #02061733}
.section-title{display:flex;align-items:center;gap:11px;margin:0 0 14px}
.number{display:grid;place-items:center;width:30px;height:30px;border-radius:10px;
background:#123d4a;color:#5eead4;font-weight:800;font-size:12px}
h2{font-size:16px;margin:0}.sub{color:#8095af;font-size:12px;margin:2px 0 0}
label{display:block;font-size:13px;font-weight:650;color:#d7e2f0;margin:13px 0 6px}
input,select{width:100%;border:1px solid #34475f;background:#0b1523;color:#f1f5f9;
border-radius:10px;padding:12px 13px;font:inherit;outline:none}
input:focus,select:focus{border-color:#2dd4bf;box-shadow:0 0 0 3px #2dd4bf20}
input::placeholder{color:#71839a}.scan-row{display:grid;grid-template-columns:1fr auto;gap:8px}
button{border:0;border-radius:10px;padding:11px 14px;font:inherit;font-weight:750;cursor:pointer}
.scan{color:#a5f3fc;background:#143447;border:1px solid #24546a;white-space:nowrap}
.scan:disabled{opacity:.55}.field-row{display:flex;gap:8px}.field-row input{min-width:0}
.reveal{color:#b9c9dc;background:#1b2a3e;border:1px solid #34475f;padding:0 12px}
.check{display:flex;align-items:flex-start;gap:9px;color:#aabbd0;font-size:12px;font-weight:450}
.check input{width:16px;height:16px;margin:2px 0 0;accent-color:#2dd4bf}
.hint{color:#8398b2;font-size:12px;margin:6px 0 0}
.submit{width:100%;padding:14px;color:#06232b;background:linear-gradient(100deg,#5eead4,#38bdf8);
box-shadow:0 10px 24px #22d3ee28}.submit:active{transform:translateY(1px)}
.range-row{display:flex;align-items:center;justify-content:space-between;color:#d7e2f0;font-size:13px}
input[type=range]{padding:0;accent-color:#2dd4bf}.hour{max-width:110px}
.test{width:100%;margin-top:10px}
.foot{color:#71839a;font-size:11px;text-align:center;margin:15px 4px 0}
@media(max-width:420px){body{padding:18px 12px 28px}.card{padding:15px}.scan-row{grid-template-columns:1fr}
.scan{width:100%}.pill{font-size:10px;padding:5px 8px}}
</style></head><body><main>
<header class="top"><div class="logo">Q</div><div class="brand">CYD QRIS<small>SMART PAYMENT DISPLAY</small></div>
<div class="pill">● SETUP MODE</div></header>
<h1>Siapkan koneksi<br><span>pembayaran Anda.</span></h1>
<p class="intro">Pilih Wi-Fi internet dan hubungkan bot Telegram. Pengaturan tersimpan di CYD,
jadi tidak perlu mengedit atau membangun ulang firmware.</p>
<div id="status" class="status">Memeriksa konfigurasi perangkat...</div>
<form method="post" action="/save">
<section class="card"><div class="section-title"><div class="number">01</div><div>
<h2>Jaringan internet</h2><p class="sub">Gunakan jaringan Wi-Fi 2,4 GHz</p></div></div>
<label for="networkList">Pilih jaringan terdeteksi</label>
<div class="scan-row"><select id="networkList"><option value="">Pindai jaringan Wi-Fi</option></select>
<button type="button" class="scan" id="scan">Pindai ulang</button></div>
<label for="ssid">Nama Wi-Fi</label>
<input id="ssid" name="ssid" type="text" required maxlength="32" autocomplete="off"
placeholder="Pilih jaringan di atas atau isi manual">
<label for="wifiPassword">Kata sandi Wi-Fi</label>
<div class="field-row"><input id="wifiPassword" name="wifiPassword" type="password"
autocomplete="new-password" placeholder="Kosongkan untuk memakai sandi tersimpan">
<button type="button" class="reveal" data-target="wifiPassword" aria-label="Tampilkan sandi">Lihat</button></div>
<label class="check"><input type="checkbox" name="openNetwork" value="1">
Jaringan ini tidak memakai kata sandi</label></section>
<section class="card"><div class="section-title"><div class="number">02</div><div>
<h2>Telegram Bot API</h2><p class="sub">Untuk notifikasi transaksi QRIS</p></div></div>
<label for="botToken">Bot token</label>
<div class="field-row"><input id="botToken" name="botToken" type="password"
autocomplete="new-password" placeholder="Dapatkan dari @BotFather">
<button type="button" class="reveal" data-target="botToken">Lihat</button></div>
<label for="chatId">Chat ID yang diizinkan</label>
<div class="field-row"><input id="chatId" name="chatId" type="password"
autocomplete="new-password" placeholder="ID numerik akun Telegram Anda">
<button type="button" class="reveal" data-target="chatId">Lihat</button></div>
<p class="hint">Biarkan kosong untuk mempertahankan konfigurasi yang tersimpan.</p>
<label class="check"><input type="checkbox" name="clearTelegram" value="1">
Hapus konfigurasi Telegram dari perangkat</label></section>
<button type="button" class="scan test" id="testTelegram">Uji koneksi Telegram</button>
<section class="card"><div class="section-title"><div class="number">03</div><div>
<h2>Suara notifikasi</h2><p class="sub">Ucapan nominal offline melalui GPIO 26</p></div></div>
<div class="range-row"><label for="speechVolume">Volume ucapan</label>
<strong><span id="volumeValue">80</span>%</strong></div>
<input id="speechVolume" name="speechVolume" type="range" min="0" max="100" value="80">
<label class="check"><input type="checkbox" name="speechMuted" value="1">
Mode senyap untuk semua transaksi</label>
<button type="button" class="scan test" id="testVoice">Coba suara</button></section>
<section class="card"><div class="section-title"><div class="number">04</div><div>
<h2>Kecerahan layar</h2><p class="sub">Atur agar nyaman di tempat terang atau gelap</p></div></div>
<div class="range-row"><label for="displayBrightness">Kecerahan</label>
<strong><span id="brightnessValue">100</span>%</strong></div>
<input id="displayBrightness" name="displayBrightness" type="range" min="20" max="100" value="100">
<p class="hint">Minimal 20% agar layar tetap mudah digunakan.</p></section>
<section class="card"><div class="section-title"><div class="number">05</div><div>
<h2>Tampilan jam</h2><p class="sub">Pilih gaya layar standby</p></div></div>
<label for="clockStyle">Gaya jam</label>
<select id="clockStyle" name="clockStyle">
<option value="0">Digital modern</option>
<option value="1">Minimal besar</option>
<option value="2">Analog + digital</option></select></section>
<section class="card"><div class="section-title"><div class="number">06</div><div>
<h2>Laporan harian</h2><p class="sub">Ringkasan otomatis dikirim ke chat Telegram</p></div></div>
<label class="check"><input type="checkbox" name="reportEnabled" value="1" checked>
Aktifkan laporan harian</label>
<label for="reportHour">Kirim pada jam WIB</label>
<input class="hour" id="reportHour" name="reportHour" type="number" min="0" max="23" value="21">
<p class="hint">Laporan berisi jumlah transaksi dan total pemasukan hari itu.</p></section>
<section class="card"><div class="section-title"><div class="number">07</div><div>
<h2>Animasi pembayaran</h2><p class="sub">Pilih gerakan saat transaksi diterima</p></div></div>
<label for="animationStyle">Gaya animasi di layar</label>
<select id="animationStyle" name="animationStyle">
<option value="3">Maskot koin + konfeti (lucu)</option>
<option value="1">Maskot koin melompat</option>
<option value="2">Konfeti bergerak</option>
<option value="0">Tanpa animasi</option></select></section>
<section class="card"><div class="section-title"><div class="number">08</div><div>
<h2>Media pembayaran</h2><p class="sub">Unggah GIF dan suara pendek yang diputar bersama</p></div></div>
<label for="paymentGif">Tambah animasi GIF (maks. 320×84, 320 KB; hingga 4 file)</label>
<input id="paymentGif" type="file" accept=".gif,image/gif">
<button type="button" class="scan test" id="uploadGif">Unggah GIF</button>
<label for="gifSelection">Pilih animasi untuk pembayaran</label>
<select id="gifSelection"><option value="-1">Pakai animasi bawaan</option></select>
<button type="button" class="scan test" id="useGif">Aktifkan animasi terpilih</button>
<img id="gifPreview" alt="Pratinjau animasi pembayaran"
style="display:none;max-width:100%;max-height:160px;margin-top:12px;border-radius:10px;background:#0b1523">
<button type="button" class="scan test" id="deleteGif">Hapus animasi terpilih</button>
<label for="paymentWav">Tambah suara WAV PCM mono 8-bit/8 kHz (maks. 80 KB; hingga 4 file)</label>
<input id="paymentWav" type="file" accept=".wav,audio/wav">
<button type="button" class="scan test" id="uploadWav">Unggah suara</button>
<label for="wavSelection">Pilih suara pendek yang diputar bersama animasi</label>
<select id="wavSelection"><option value="-1">Tanpa suara kustom</option></select>
<button type="button" class="scan test" id="useWav">Aktifkan suara terpilih</button>
<audio id="wavPreview" controls style="display:none;width:100%;margin-top:12px"></audio>
<button type="button" class="scan test" id="deleteWav">Hapus suara terpilih</button>
<p id="mediaStatus" class="hint">Memeriksa media...</p>
<p class="hint">Animasi dan suara dipilih secara terpisah agar tidak tertukar. Keduanya diputar bersamaan; sesudahnya CYD mengucapkan “Pembayaran diterima” lalu menyebut nominal.</p>
</section>
<button type="submit" class="submit" id="submit">Simpan pengaturan <span>→</span></button>
</form>
<p class="foot">Pengaturan dikirim melalui jaringan setup pribadi CYD. Setelah disimpan, perangkat akan restart.</p>
</main><script>
const ssidInput=document.getElementById('ssid');
const list=document.getElementById('networkList');
const statusLine=document.getElementById('status');
const scanButton=document.getElementById('scan');
async function loadStatus(){try{
 const c=await (await fetch('/config')).json();
 const connection=c.wifiConnected?'online · '+c.rssi+' dBm · '+c.ip:'offline';
 const check=c.lastTelegramCheck?new Date(c.lastTelegramCheck*1000).toLocaleString('id-ID'):'belum ada pemeriksaan';
 statusLine.textContent='Wi-Fi '+connection+'  ·  Telegram '+(c.telegramConfigured?'siap':'belum diatur')+
  '  ·  cek bot: '+check;
 document.getElementById('speechVolume').value=c.speechVolume;
 document.getElementById('volumeValue').textContent=c.speechVolume;
 document.getElementById('displayBrightness').value=c.displayBrightness;
 document.getElementById('brightnessValue').textContent=c.displayBrightness;
 document.getElementById('clockStyle').value=c.clockStyle;
 document.querySelector('[name=speechMuted]').checked=c.speechMuted;
 document.querySelector('[name=reportEnabled]').checked=c.reportEnabled;
 document.getElementById('reportHour').value=c.reportHour;
 document.getElementById('animationStyle').value=c.animationStyle;
}catch(e){statusLine.textContent='Status perangkat tidak dapat dibaca';statusLine.classList.add('error')}}
async function scanWifi(){scanButton.disabled=true;scanButton.textContent='Memindai...';
 try{const nets=await (await fetch('/scan')).json();list.replaceChildren();
  if(!nets.length){list.add(new Option('Tidak ada jaringan terdeteksi',''));return}
  for(const n of nets){const label=n.ssid+'  ·  '+n.rssi+' dBm'+(n.secure?'  ·  sandi':'  ·  terbuka');
   list.add(new Option(label,n.ssid))}
  const c=await (await fetch('/config')).json();
  if(c.ssid){ssidInput.value=c.ssid;list.value=c.ssid}
  statusLine.textContent=nets.length+' jaringan ditemukan. Pilih jaringan yang akan digunakan.';
 }catch(e){statusLine.textContent='Pemindaian gagal. Coba pindai ulang.';statusLine.classList.add('error')}
 finally{scanButton.disabled=false;scanButton.textContent='Pindai ulang'}}
list.addEventListener('change',()=>{if(list.value)ssidInput.value=list.value});
scanButton.addEventListener('click',scanWifi);
document.getElementById('speechVolume').addEventListener('input',event=>{
 document.getElementById('volumeValue').textContent=event.target.value;
});
document.getElementById('displayBrightness').addEventListener('input',event=>{
 document.getElementById('brightnessValue').textContent=event.target.value;
});
document.getElementById('testTelegram').addEventListener('click',async()=>{
 statusLine.textContent='Menguji koneksi Telegram...';
 try{const response=await fetch('/test-telegram',{method:'POST',body:new URLSearchParams(new FormData(document.querySelector('form')))});
  statusLine.textContent=await response.text();statusLine.classList.toggle('error',!response.ok);
 }catch(e){statusLine.textContent='Uji Telegram gagal';statusLine.classList.add('error')}
});
document.getElementById('testVoice').addEventListener('click',async()=>{
 statusLine.textContent='Memutar contoh ucapan...';
 try{const response=await fetch('/test-voice',{method:'POST'});
  statusLine.textContent=await response.text();statusLine.classList.toggle('error',!response.ok);
 }catch(e){statusLine.textContent='Uji suara gagal';statusLine.classList.add('error')}
});
document.querySelectorAll('.reveal').forEach(button=>button.addEventListener('click',()=>{
 const input=document.getElementById(button.dataset.target);
 input.type=input.type==='password'?'text':'password';
 button.textContent=input.type==='password'?'Lihat':'Tutup';
}));
document.querySelector('form').addEventListener('submit',()=>{
 const button=document.getElementById('submit');button.disabled=true;
 button.textContent='Menyimpan dan menyambungkan...';
});
loadStatus();scanWifi();
const mediaStatus=document.getElementById('mediaStatus');
function fillMediaOptions(select,items,active,defaultLabel){
 select.replaceChildren(new Option(defaultLabel,'-1'));
 for(const item of items){
  const label=item.name+' · '+Math.ceil(item.size/1024)+' KB'+
   (item.slot===active?' · aktif':'');
  select.add(new Option(label,String(item.slot)));
 }
 select.value=String(active);
}
async function loadMedia(){
 try{
  const media=await (await fetch('/media/status')).json();
  const mib=bytes=>(bytes/1048576).toFixed(2)+' MB';
  mediaStatus.textContent='Memori media: '+mib(media.usedBytes)+' terpakai · '+
   mib(media.freeBytes)+' tersisa dari '+mib(media.totalBytes);
  fillMediaOptions(document.getElementById('gifSelection'),media.gifs,
   media.activeGif,'Animasi bawaan');
  fillMediaOptions(document.getElementById('wavSelection'),media.wavs,
   media.activeWav,'Tanpa suara kustom');
  updateMediaPreview();
 }catch(e){mediaStatus.textContent='Status file media tidak dapat dibaca';mediaStatus.classList.add('error')}
}
function updateMediaPreview(){
 const gifSlot=document.getElementById('gifSelection').value;
 const gifPreview=document.getElementById('gifPreview');
 gifPreview.style.display=gifSlot==='-1'?'none':'block';
 if(gifSlot!=='-1')gifPreview.src='/media/gif?slot='+gifSlot+'&v='+Date.now();
 const wavSlot=document.getElementById('wavSelection').value;
 const wavPreview=document.getElementById('wavPreview');
 wavPreview.style.display=wavSlot==='-1'?'none':'block';
 if(wavSlot!=='-1')wavPreview.src='/media/wav?slot='+wavSlot+'&v='+Date.now();
}
async function uploadMedia(kind){
 const gif=kind==='gif';
 const input=document.getElementById(gif?'paymentGif':'paymentWav');
 if(!input.files.length){mediaStatus.textContent='Pilih file terlebih dahulu';mediaStatus.classList.add('error');return}
 mediaStatus.textContent='Mengunggah file...';mediaStatus.classList.remove('error');
 const data=new FormData();data.append('file',input.files[0]);
 try{
  const response=await fetch(gif?'/media/gif':'/media/wav',{method:'POST',body:data});
  mediaStatus.textContent=await response.text();
  mediaStatus.classList.toggle('error',!response.ok);
  if(response.ok){input.value='';await loadMedia()}
 }catch(e){mediaStatus.textContent='Unggahan gagal';mediaStatus.classList.add('error')}
}
async function selectMedia(kind){
 const gif=kind==='gif';
 const slot=document.getElementById(gif?'gifSelection':'wavSelection').value;
 try{
  const response=await fetch('/media/select',{method:'POST',
   body:new URLSearchParams({type:kind,slot})});
  mediaStatus.textContent=await response.text();
  mediaStatus.classList.toggle('error',!response.ok);
  if(response.ok)await loadMedia();
 }catch(e){mediaStatus.textContent='Gagal memilih media';mediaStatus.classList.add('error')}
}
async function deleteMedia(kind){
 const gif=kind==='gif';
 const slot=document.getElementById(gif?'gifSelection':'wavSelection').value;
 if(slot==='-1'){mediaStatus.textContent='Pilih file kustom yang akan dihapus';mediaStatus.classList.add('error');return}
 if(!confirm('Hapus file kustom yang dipilih?'))return;
 try{
  const response=await fetch('/media/delete',{method:'POST',body:new URLSearchParams({type:kind,slot})});
  mediaStatus.textContent=await response.text();
  mediaStatus.classList.toggle('error',!response.ok);
  if(response.ok)await loadMedia();
 }catch(e){mediaStatus.textContent='Gagal menghapus media';mediaStatus.classList.add('error')}
}
document.getElementById('uploadGif').addEventListener('click',()=>uploadMedia('gif'));
document.getElementById('uploadWav').addEventListener('click',()=>uploadMedia('wav'));
document.getElementById('deleteGif').addEventListener('click',()=>deleteMedia('gif'));
document.getElementById('deleteWav').addEventListener('click',()=>deleteMedia('wav'));
document.getElementById('useGif').addEventListener('click',()=>selectMedia('gif'));
document.getElementById('useWav').addEventListener('click',()=>selectMedia('wav'));
document.getElementById('gifSelection').addEventListener('change',updateMediaPreview);
document.getElementById('wavSelection').addEventListener('change',updateMediaPreview);
loadMedia();
</script></body></html>
)HTML";

String jsonEscape(const String& input) {
  String escaped;
  escaped.reserve(input.length() + 8);
  for (size_t i = 0; i < input.length(); ++i) {
    const char c = input[i];
    if (c == '"' || c == '\\') {
      escaped += '\\';
      escaped += c;
    } else if (c >= 0x20) {
      escaped += c;
    }
  }
  return escaped;
}

void registerWebUiRoutes(WebServer& server, MediaManager& media,
                         const WebUiHandlers& handlers) {
  server.on("/", HTTP_GET, [&server, handlers]() {
    handlers.activity();
    server.send_P(200, "text/html; charset=utf-8", CONFIG_PAGE);
  });
  server.on("/config", HTTP_GET, handlers.config);
  server.on("/scan", HTTP_GET, handlers.wifiScan);
  server.on("/save", HTTP_POST, handlers.save);
  server.on("/test-telegram", HTTP_POST, handlers.telegramTest);
  server.on("/test-voice", HTTP_POST, handlers.voiceTest);
  media.registerRoutes();
  server.onNotFound([handlers, &server]() {
    handlers.activity();
    server.sendHeader("Location", "http://192.168.4.1/", true);
    server.send(302, "text/plain", "");
  });
}
