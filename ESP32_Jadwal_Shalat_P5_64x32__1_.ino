/*
  ESP32 Prayer Time P5 64x32
  Board: ESP32 DevKit V1
  HUB75: 1 panel 64x32, RGB + A/B through 74HCT245
  RTC: DS3231 (I2C 21/22)
  DFPlayer Mini: UART2 (RX=16, TX=17)
  WiFi: ESP32 Access Point
  Iqamah: countdown starts after configured audio-duration timer (not DFPlayer BUSY feedback).
  Hijri date: tabular/civil conversion, may differ from official Indonesian date by one day.
  Calculation: approximate Kemenag criteria:
    Fajr -20 deg, Isha -18 deg, Asr Shafi'i (shadow factor 1),
    sunrise/sunset altitude -0.833 deg, ihtiyath +2 minutes.
  IMPORTANT: verify local timetable against Kemenag SIHAT before operational use.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <Wire.h>
#include <RTClib.h>
#include <DFRobotDFPlayerMini.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <math.h>

// ---------------- GPIO ----------------
static const int PIN_R1=13, PIN_G1=14, PIN_B1=27;
static const int PIN_R2=26, PIN_G2=25, PIN_B2=23;
static const int PIN_A=5, PIN_B=2;      // through 74HCT245
static const int PIN_C=4, PIN_D=19;     // direct (not used for 1/16 scan 64x32)
static const int PIN_CLK=18, PIN_LAT=15, PIN_OE=12; // direct
static const int PIN_RELAY=32;
static const int PIN_BUZZER=33;
static const int PIN_DF_RX=16; // ESP32 RX2 <- DFPlayer TX
static const int PIN_DF_TX=17; // ESP32 TX2 -> DFPlayer RX via 1k resistor
static const int PIN_SDA=21, PIN_SCL=22;

// Set to true if relay module is active LOW.
static const bool RELAY_ACTIVE_LOW = false;

// ---------------- WiFi AP ----------------
const char* AP_SSID = "JADWAL-SHALAT-ESP32";
const char* AP_PASS = "shalat123"; // change before deployment; minimum 8 chars
WebServer server(80);
Preferences prefs;
String webPassword = "12345678";       // password awal untuk halaman web
const char* MASTER_PASSWORD = "88888888"; // password darurat tetap

// ---------------- Hardware objects ----------------
RTC_DS3231 rtc;
HardwareSerial dfSerial(2);
DFRobotDFPlayerMini dfPlayer;
bool rtcOK=false, dfOK=false, matrixOK=false;
MatrixPanel_I2S_DMA* matrix=nullptr;

// ---------------- Settings ----------------
float latitude = -7.9666f;     // default Malang
float longitude = 112.6326f;
float timezoneHours = 7.0f;    // WIB; use 8 WITA or 9 WIT
int brightness = 70;           // 0..255
bool hourlyBeep = true;
bool prayerBeep = true;
bool autoAdzan = true;
bool relayEnabled = true;
uint16_t relayHoldSeconds = 150; // durasi audio/relay; iqamah mulai setelah durasi ini
uint8_t volumeLevel = 22;          // DFPlayer 0..30
bool fridayMode = true;            // aktif otomatis pada hari Jumat
uint16_t iqamahMinutes[5] = {10, 10, 10, 10, 10}; // Subuh,Zuhur,Asar,Magrib,Isya
int8_t prayerAdjust[5] = {0, 0, 0, 0, 0};         // koreksi menit per waktu
uint8_t adzanTrack = 1;         // /MP3/0001.mp3
uint8_t fajrTrack = 2;          // /MP3/0002.mp3
uint8_t announcementTrack = 3;  // /MP3/0003.mp3

// ---------------- Runtime ----------------
struct PrayerTimes {
  int fajr, dhuhr, asr, maghrib, isha; // minutes since midnight
};
PrayerTimes todayPrayer;
uint32_t lastMinuteKey=0;
uint32_t lastHourBeepKey=0;
uint32_t lastPrayerKey=0;
uint32_t relayOffAt=0;
uint32_t iqamahStartAt=0;
uint32_t iqamahDurationMs=0;
int activeIqamahPrayer=-1;
bool iqamahRunning=false;
uint32_t pageFlipAt=0;
uint8_t displayPage=0;

const char* prayerNames[] = {"SUBUH","ZUHUR","ASAR","MAGHRIB","ISYA"};
const char* prayerShort[] = {"SUB","ZHR","ASR","MGR","ISY"};
int prayerValues[5];

// ---------------- Math helpers ----------------
double deg2rad(double d) { return d * PI / 180.0; }
double rad2deg(double r) { return r * 180.0 / PI; }
double clampd(double v, double lo, double hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}
int wrapMinutes(int m) {
  while (m < 0) m += 1440;
  while (m >= 1440) m -= 1440;
  return m;
}
int roundedMinute(double h) {
  return wrapMinutes((int)lround(h * 60.0));
}

// NOAA compact solar declination and equation-of-time approximation.
void solarData(int dayOfYear, double &declinationDeg, double &eqTimeMinutes) {
  double gamma = 2.0 * PI / 365.0 * (dayOfYear - 1);
  double eq = 229.18 * (0.000075
    + 0.001868*cos(gamma) - 0.032077*sin(gamma)
    - 0.014615*cos(2*gamma) - 0.040849*sin(2*gamma));
  double dec = 0.006918
    - 0.399912*cos(gamma) + 0.070257*sin(gamma)
    - 0.006758*cos(2*gamma) + 0.000907*sin(2*gamma)
    - 0.002697*cos(3*gamma) + 0.00148*sin(3*gamma);
  declinationDeg = rad2deg(dec);
  eqTimeMinutes = eq;
}

double hourAngleForAltitude(double latDeg, double decDeg, double altitudeDeg) {
  double lat=deg2rad(latDeg), dec=deg2rad(decDeg), alt=deg2rad(altitudeDeg);
  double denominator=cos(lat)*cos(dec);
  if (fabs(denominator) < 1e-8) return NAN;
  double c=(sin(alt)-sin(lat)*sin(dec))/denominator;
  if (c < -1.0 || c > 1.0) return NAN;
  return rad2deg(acos(clampd(c,-1.0,1.0)));
}

PrayerTimes calculatePrayerTimes(const DateTime& dt) {
  PrayerTimes p;
  int dayOfYear = (int)((dt.unixtime() - DateTime(dt.year(),1,1).unixtime()) / 86400UL) + 1;
  double dec, eq;
  solarData(dayOfYear, dec, eq);

  // Local apparent solar noon, converted to the selected civil time zone.
  double noon = 12.0 + timezoneHours - longitude/15.0 - eq/60.0;

  double hFajr = hourAngleForAltitude(latitude, dec, -20.0);
  double hIsha = hourAngleForAltitude(latitude, dec, -18.0);
  double hSun  = hourAngleForAltitude(latitude, dec, -0.833);
  double absDiff=fabs(latitude-dec);
  double asrAltitude = rad2deg(atan(1.0/(1.0 + tan(deg2rad(absDiff)))));
  double hAsr=hourAngleForAltitude(latitude, dec, asrAltitude);

  // Ihtiyath +2 minutes on prayer times. This is a practical approximation,
  // not a reproduction of Kemenag's official ephemeris/SIHAT calculation.
  p.fajr    = isnan(hFajr) ? 0 : roundedMinute(noon - hFajr/15.0 + 2.0/60.0);
  p.dhuhr   = roundedMinute(noon + 2.0/60.0);
  p.asr     = isnan(hAsr) ? 0 : roundedMinute(noon + hAsr/15.0 + 2.0/60.0);
  p.maghrib = isnan(hSun)  ? 0 : roundedMinute(noon + hSun/15.0 + 2.0/60.0);
  p.isha    = isnan(hIsha) ? 0 : roundedMinute(noon + hIsha/15.0 + 2.0/60.0);
  // Koreksi manual: nilai positif memajukan waktu (menambah menit).
  p.fajr    = wrapMinutes(p.fajr    + prayerAdjust[0]);
  p.dhuhr   = wrapMinutes(p.dhuhr   + prayerAdjust[1]);
  p.asr     = wrapMinutes(p.asr     + prayerAdjust[2]);
  p.maghrib = wrapMinutes(p.maghrib + prayerAdjust[3]);
  p.isha    = wrapMinutes(p.isha    + prayerAdjust[4]);
  return p;
}


// Konversi kalender Hijriah tabular/civil berbasis Julian Day.
// Hasil dapat berbeda satu hari dari penetapan resmi Kemenag/sidang isbat.
long gregorianToJdn(int y, int m, int d) {
  int a=(14-m)/12;
  long yy=(long)y+4800-a;
  long mm=(long)m+12*a-3;
  return d+(153*mm+2)/5+365*yy+yy/4-yy/100+yy/400-32045;
}
void jdnToHijri(long jd, long &hy, long &hm, long &hd) {
  long l=jd-1948440+10632;
  long n=(l-1)/10631;
  l=l-10631*n+354;
  long j=((10985-l)/5316)*((50*l)/17719)+((l/5670)*((43*l)/15238));
  l=l-((30-j)/15)*((17719*j)/50)-((j/16)*((15238*j)/43))+29;
  hm=(24*l)/709;
  hd=l-(709*hm)/24;
  hy=30*n+j-30;
}
String hijriDate(const DateTime& dt) {
  static const char* months[]={"Muharram","Safar","Rabiul Awal","Rabiul Akhir",
    "Jumadil Awal","Jumadil Akhir","Rajab","Syaban","Ramadan",
    "Syawal","Zulkaidah","Zulhijah"};
  long hy,hm,hd;
  jdnToHijri(gregorianToJdn(dt.year(),dt.month(),dt.day()),hy,hm,hd);
  if (hm<1 || hm>12) return "Hijriah";
  return String((int)hd)+" "+months[hm-1]+" "+String((int)hy)+" H";
}
String fridayLabel(const DateTime& dt) {
  return (fridayMode && dt.dayOfTheWeek()==5) ? "JUMAT" : "ZUHUR";
}

void loadSettings() {
  prefs.begin("shalat", true);
  latitude=prefs.getFloat("lat", latitude);
  longitude=prefs.getFloat("lon", longitude);
  timezoneHours=prefs.getFloat("tz", timezoneHours);
  brightness=prefs.getUChar("bright", brightness);
  hourlyBeep=prefs.getBool("hbeep", hourlyBeep);
  prayerBeep=prefs.getBool("pbeep", prayerBeep);
  autoAdzan=prefs.getBool("adzan", autoAdzan);
  relayEnabled=prefs.getBool("relay", relayEnabled);
  relayHoldSeconds=prefs.getUShort("rhold", relayHoldSeconds);
  volumeLevel=prefs.getUChar("volume", volumeLevel);
  webPassword=prefs.getString("webpass", webPassword);
  if (webPassword.length() < 8 || webPassword.length() > 32) webPassword="12345678";
  fridayMode=prefs.getBool("friday", fridayMode);
  for (int i=0;i<5;i++) {
    String ik="iq"+String(i), ak="adj"+String(i);
    iqamahMinutes[i]=prefs.getUShort(ik.c_str(), iqamahMinutes[i]);
    prayerAdjust[i]=prefs.getChar(ak.c_str(), prayerAdjust[i]);
  }
  prefs.end();
}
void saveSettings() {
  prefs.begin("shalat", false);
  prefs.putFloat("lat", latitude);
  prefs.putFloat("lon", longitude);
  prefs.putFloat("tz", timezoneHours);
  prefs.putUChar("bright", brightness);
  prefs.putBool("hbeep", hourlyBeep);
  prefs.putBool("pbeep", prayerBeep);
  prefs.putBool("adzan", autoAdzan);
  prefs.putBool("relay", relayEnabled);
  prefs.putUShort("rhold", relayHoldSeconds);
  prefs.putUChar("volume", volumeLevel);
  prefs.putString("webpass", webPassword);
  prefs.putBool("friday", fridayMode);
  for (int i=0;i<5;i++) {
    String ik="iq"+String(i), ak="adj"+String(i);
    prefs.putUShort(ik.c_str(), iqamahMinutes[i]);
    prefs.putChar(ak.c_str(), prayerAdjust[i]);
  }
  prefs.end();
}

void setRelay(bool on) {
  if (!relayEnabled) on=false;
  digitalWrite(PIN_RELAY, RELAY_ACTIVE_LOW ? !on : on);
}
void beep(uint8_t count=1) {
  for (uint8_t i=0;i<count;i++) {
    tone(PIN_BUZZER, 2400, 100);
    delay(140);
    noTone(PIN_BUZZER);
    if (i+1<count) delay(100);
  }
}
void playTrack(uint8_t track, uint16_t holdSeconds=150) {
  if (!dfOK) return;
  if (relayEnabled) setRelay(true);
  relayOffAt=millis()+(uint32_t)holdSeconds*1000UL;
  dfPlayer.volume(volumeLevel);
  dfPlayer.playMp3Folder(track); // SD:/MP3/0001.mp3
}

String twoDigits(int n) { return n<10 ? "0"+String(n) : String(n); }
String formatMinute(int m) {
  m=wrapMinutes(m);
  return twoDigits(m/60)+":"+twoDigits(m%60);
}
void updatePrayerArray() {
  prayerValues[0]=todayPrayer.fajr;
  prayerValues[1]=todayPrayer.dhuhr;
  prayerValues[2]=todayPrayer.asr;
  prayerValues[3]=todayPrayer.maghrib;
  prayerValues[4]=todayPrayer.isha;
}
int nextPrayerIndex(int nowMinute) {
  for (int i=0;i<5;i++) if (prayerValues[i] > nowMinute) return i;
  return 0;
}
// HTTP Basic Authentication. Password darurat tetap dapat digunakan.
bool requireWebAuth() {
  if (server.authenticate("admin", webPassword.c_str()) ||
      server.authenticate("admin", MASTER_PASSWORD)) {
    return true;
  }
  server.requestAuthentication(BASIC_AUTH, "Jadwal Shalat ESP32",
                               "Masukkan username admin dan password");
  return false;
}

String jsonStatus() {
  DateTime n=rtcOK ? rtc.now() : DateTime(2026,1,1,0,0,0);
  String s="{";
  s += "\"rtc\":"+String(rtcOK?"true":"false")+",";
  s += "\"dfplayer\":"+String(dfOK?"true":"false")+",";
  s += "\"date\":\""+String(n.year())+"-"+twoDigits(n.month())+"-"+twoDigits(n.day())+"\",";
  s += "\"time\":\""+twoDigits(n.hour())+":"+twoDigits(n.minute())+":"+twoDigits(n.second())+"\",";
  s += "\"lat\":"+String(latitude,6)+",\"lon\":"+String(longitude,6)+",";
  s += "\"tz\":"+String(timezoneHours,1)+",";
  s += "\"hijri\":\""+hijriDate(n)+"\",";
  s += "\"isFriday\":"+String((fridayMode && n.dayOfTheWeek()==5)?"true":"false")+",";
  s += "\"prayers\":{";
  s += "\"Subuh\":\""+formatMinute(todayPrayer.fajr)+"\",";
  s += "\"Zuhur\":\""+String((fridayMode && n.dayOfTheWeek()==5)?"JUMAT ":"")+formatMinute(todayPrayer.dhuhr)+"\",";
  s += "\"Asar\":\""+formatMinute(todayPrayer.asr)+"\",";
  s += "\"Magrib\":\""+formatMinute(todayPrayer.maghrib)+"\",";
  s += "\"Isya\":\""+formatMinute(todayPrayer.isha)+"\"}}";
  return s;
}

const char PAGE[] PROGMEM = R"HTML(
<!doctype html><html lang="id"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32 Jadwal Salat</title>
<style>
body{font-family:Arial;background:#eef2f7;color:#172033;margin:0;padding:16px}
main{max-width:680px;margin:auto}.card{background:white;padding:16px;border-radius:14px;margin:12px 0;box-shadow:0 2px 9px #0001}
h2{margin:4px 0 12px}label{display:block;font-size:14px;margin:10px 0 4px}
input{box-sizing:border-box;width:100%;padding:11px;border:1px solid #ccd3df;border-radius:8px;font-size:16px}
button{padding:11px 14px;border:0;border-radius:8px;background:#1459a6;color:white;font-weight:bold;margin:8px 4px 0 0}
button.alt{background:#4b5563}.grid{display:grid;grid-template-columns:1fr 1fr;gap:10px}
table{width:100%;border-collapse:collapse}td{padding:8px;border-bottom:1px solid #eee}
.small{color:#667085;font-size:13px}.status{font-weight:bold;color:#087443}
</style></head><body><main>
<h2>ESP32 • JADWAL WAKTU SALAT</h2>
<div class="card"><div id="clock">Memuat waktu...</div><div class="small" id="device"></div></div>
<div class="card"><h3>Koordinat & zona waktu</h3>
<div class="grid"><div><label>Latitude (-LS / +LU)</label><input id="lat" type="number" step="0.000001"></div>
<div><label>Longitude (-BB / +BT)</label><input id="lon" type="number" step="0.000001"></div></div>
<label>Zona waktu UTC (WIB=7, WITA=8, WIT=9)</label><input id="tz" type="number" step="0.5" min="-12" max="14">
<button onclick="save()">Simpan koordinat</button>
<button class="alt" onclick="syncClock()">Sinkronkan RTC dari waktu perangkat ini</button>
<div class="small">Pastikan jam/perangkat yang membuka halaman web sudah benar sebelum sinkronisasi.</div></div>
<div class="card"><h3>Keamanan halaman web</h3>
<label>Password baru (8-32 karakter)</label><input id="newPassword" type="password" minlength="8" maxlength="32" autocomplete="new-password" placeholder="Masukkan password baru">
<button onclick="changePassword()">Simpan password baru</button>
<div class="small">Username browser: admin. Password darurat tetap tersedia jika password utama terlupa. Simpan password baru di tempat aman.</div>
</div>
<div class="card"><h3>Jadwal hari ini</h3><table id="times"></table></div>
<div class="card"><h3>Kontrol</h3>
<label><input id="hbeep" type="checkbox" style="width:auto"> Beep setiap pergantian jam</label>
<label><input id="pbeep" type="checkbox" style="width:auto"> Beep saat waktu salat</label>
<label><input id="adzan" type="checkbox" style="width:auto"> Putar adzan otomatis</label>
<label><input id="relay" type="checkbox" style="width:auto"> Aktifkan relay saat audio</label>
<label><input id="friday" type="checkbox" style="width:auto"> Mode Jumat otomatis (hari Jumat mengganti label Zuhur)</label>
<label>Volume DFPlayer (0-30)</label><input id="volume" type="number" min="0" max="30">
<label>Durasi audio / relay (detik; hitung iqamah dimulai setelah timer ini selesai)</label><input id="audioDuration" type="number" min="10" max="3600">
<label>Kecerahan panel (0-255)</label><input id="bright" type="number" min="0" max="255">
<h4>Waktu tunggu iqamah (menit)</h4>
<div class="grid">
<div><label>Subuh</label><input id="iq0" type="number" min="1" max="120"></div>
<div><label>Zuhur / Jumat</label><input id="iq1" type="number" min="1" max="120"></div>
<div><label>Asar</label><input id="iq2" type="number" min="1" max="120"></div>
<div><label>Magrib</label><input id="iq3" type="number" min="1" max="120"></div>
<div><label>Isya</label><input id="iq4" type="number" min="1" max="120"></div>
</div>
<h4>Kalibrasi jadwal (menit; -30 sampai +30)</h4>
<div class="grid">
<div><label>Subuh</label><input id="adj0" type="number" min="-30" max="30"></div>
<div><label>Zuhur</label><input id="adj1" type="number" min="-30" max="30"></div>
<div><label>Asar</label><input id="adj2" type="number" min="-30" max="30"></div>
<div><label>Magrib</label><input id="adj3" type="number" min="-30" max="30"></div>
<div><label>Isya</label><input id="adj4" type="number" min="-30" max="30"></div>
</div>
<button onclick="save()">Simpan pengaturan</button>
<button class="alt" onclick="announce()">Putar pengumuman (track 0003)</button>
<button class="alt" onclick="testBeep()">Tes buzzer</button>
</div>
<div class="small">AP: JADWAL-SHALAT-ESP32 • alamat: 192.168.4.1</div>
</main><script>
async function refresh(){
 try{let r=await fetch('/api/status'),d=await r.json();
 document.getElementById('clock').innerHTML='<b>'+d.date+' &nbsp; '+d.time+'</b><br><span class="small">'+d.hijri+(d.isFriday?' • MODE JUMAT':'')+'</span>';
 document.getElementById('device').textContent='RTC: '+(d.rtc?'OK':'Tidak terdeteksi')+' | DFPlayer: '+(d.dfplayer?'OK':'Tidak terdeteksi');
 document.getElementById('lat').value=d.lat;document.getElementById('lon').value=d.lon;document.getElementById('tz').value=d.tz;
 let t=d.prayers;document.getElementById('times').innerHTML=Object.keys(t).map(k=>'<tr><td>'+k+'</td><td><b>'+t[k]+'</b></td></tr>').join('');
 }catch(e){document.getElementById('device').textContent='Gagal membaca ESP32';}
}
async function loadSettings(){let r=await fetch('/api/settings');let d=await r.json();
 for(let k of ['hbeep','pbeep','adzan','relay'])document.getElementById(k).checked=d[k];
 document.getElementById('bright').value=d.brightness;
 document.getElementById('volume').value=d.volume;
 document.getElementById('audioDuration').value=d.audioDuration;
 document.getElementById('friday').checked=d.friday;
 for(let i=0;i<5;i++){document.getElementById('iq'+i).value=d.iqamah[i];document.getElementById('adj'+i).value=d.adjust[i];}}
async function save(){let q=new URLSearchParams();
 for(let k of ['lat','lon','tz','bright'])q.set(k,document.getElementById(k).value);
 for(let k of ['hbeep','pbeep','adzan','relay','friday'])q.set(k,document.getElementById(k).checked?'1':'0');
 for(let k of ['volume','audioDuration'])q.set(k,document.getElementById(k).value);
 for(let i=0;i<5;i++){q.set('iq'+i,document.getElementById('iq'+i).value);q.set('adj'+i,document.getElementById('adj'+i).value);}
 let r=await fetch('/api/save?'+q);alert(await r.text());refresh();}
async function changePassword(){
 let p=document.getElementById('newPassword').value;
 if(p.length<8||p.length>32){alert('Password harus 8-32 karakter.');return;}
 if(p==='88888888'){alert('Gunakan password selain password darurat.');return;}
 let body=new URLSearchParams();body.set('password',p);
 let r=await fetch('/api/password',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body});
 let msg=await r.text();alert(msg);
 if(r.ok){document.getElementById('newPassword').value='';}
}
async function syncClock(){let epoch=Date.now();let r=await fetch('/api/sync?epoch='+epoch);alert(await r.text());refresh();}
async function announce(){let r=await fetch('/api/announce');alert(await r.text());}
async function testBeep(){let r=await fetch('/api/beep');alert(await r.text());}
refresh();loadSettings();setInterval(refresh,5000);
</script></body></html>
)HTML";

void handleRoot() { if (!requireWebAuth()) return; server.send_P(200,"text/html",PAGE); }
void handleStatus() { if (!requireWebAuth()) return; server.send(200,"application/json",jsonStatus()); }
void handleSettings() {
  if (!requireWebAuth()) return;
  String s="{";
  s += "\"hbeep\":"+String(hourlyBeep?"true":"false")+",";
  s += "\"pbeep\":"+String(prayerBeep?"true":"false")+",";
  s += "\"adzan\":"+String(autoAdzan?"true":"false")+",";
  s += "\"relay\":"+String(relayEnabled?"true":"false")+",";
  s += "\"brightness\":"+String(brightness)+",";
  s += "\"volume\":"+String(volumeLevel)+",";
  s += "\"audioDuration\":"+String(relayHoldSeconds)+",";
  s += "\"friday\":"+String(fridayMode?"true":"false")+",";
  s += "\"iqamah\":[";
  s += String(iqamahMinutes[0])+","+String(iqamahMinutes[1])+","+String(iqamahMinutes[2])+","+String(iqamahMinutes[3])+","+String(iqamahMinutes[4])+ "],";
  s += "\"adjust\":[";
  s += String(prayerAdjust[0])+","+String(prayerAdjust[1])+","+String(prayerAdjust[2])+","+String(prayerAdjust[3])+","+String(prayerAdjust[4])+"]}";
  server.send(200,"application/json",s);
}
void handleSave() {
  if (!requireWebAuth()) return;
  if (server.hasArg("lat")) latitude=server.arg("lat").toFloat();
  if (server.hasArg("lon")) longitude=server.arg("lon").toFloat();
  if (server.hasArg("tz")) timezoneHours=server.arg("tz").toFloat();
  if (server.hasArg("bright")) brightness=constrain(server.arg("bright").toInt(),0,255);
  hourlyBeep=server.arg("hbeep")=="1";
  prayerBeep=server.arg("pbeep")=="1";
  autoAdzan=server.arg("adzan")=="1";
  relayEnabled=server.arg("relay")=="1";
  if (server.hasArg("volume")) volumeLevel=constrain(server.arg("volume").toInt(),0,30);
  if (server.hasArg("audioDuration")) relayHoldSeconds=constrain(server.arg("audioDuration").toInt(),10,3600);
  fridayMode=server.arg("friday")=="1";
  const char* iqKeys[5]={"iq0","iq1","iq2","iq3","iq4"};
  const char* adKeys[5]={"adj0","adj1","adj2","adj3","adj4"};
  for (int i=0;i<5;i++) {
    if (server.hasArg(iqKeys[i])) iqamahMinutes[i]=constrain(server.arg(iqKeys[i]).toInt(),1,120);
    if (server.hasArg(adKeys[i])) prayerAdjust[i]=constrain(server.arg(adKeys[i]).toInt(),-30,30);
  }
  if (latitude < -90 || latitude > 90 || longitude < -180 || longitude > 180 ||
      timezoneHours < -12 || timezoneHours > 14) {
    server.send(400,"text/plain","Koordinat atau zona waktu di luar rentang.");
    return;
  }
  saveSettings();
  if (matrix) matrix->setBrightness8(brightness);
  if (dfOK) dfPlayer.volume(volumeLevel);
  if (rtcOK) todayPrayer=calculatePrayerTimes(rtc.now());
  updatePrayerArray();
  server.send(200,"text/plain","Pengaturan disimpan.");
}
void handleSync() {
  if (!requireWebAuth()) return;
  if (!rtcOK) { server.send(503,"text/plain","RTC DS3231 tidak terdeteksi."); return; }
  if (!server.hasArg("epoch")) { server.send(400,"text/plain","Parameter epoch tidak ada."); return; }
  uint64_t ms=strtoull(server.arg("epoch").c_str(),nullptr,10);
  if (ms < 1700000000000ULL || ms > 4102444800000ULL) {
    server.send(400,"text/plain","Waktu browser tidak valid."); return;
  }
  DateTime utc((uint32_t)(ms/1000ULL));
  DateTime local=utc + TimeSpan((int32_t)(timezoneHours*3600.0f));
  rtc.adjust(local);
  todayPrayer=calculatePrayerTimes(local);
  updatePrayerArray();
  lastMinuteKey=0; lastHourBeepKey=0; lastPrayerKey=0;
  server.send(200,"text/plain","RTC berhasil disinkronkan dengan waktu browser + zona waktu yang dipilih.");
}
void handleAnnounce() {
  if (!requireWebAuth()) return;
  if (!dfOK) { server.send(503,"text/plain","DFPlayer tidak terdeteksi."); return; }
  activeIqamahPrayer=-1;
  iqamahRunning=false;
  playTrack(announcementTrack,relayHoldSeconds);
  server.send(200,"text/plain","Perintah pengumuman dikirim (track 0003).");
}
void handleBeep() { if (!requireWebAuth()) return; beep(2); server.send(200,"text/plain","Tes buzzer selesai."); }

void handlePasswordChange() {
  if (!requireWebAuth()) return;
  if (!server.hasArg("password")) {
    server.send(400,"text/plain","Password baru belum diisi.");
    return;
  }
  String candidate=server.arg("password");
  if (candidate.length()<8 || candidate.length()>32 || candidate=="88888888") {
    server.send(400,"text/plain","Password harus 8-32 karakter dan tidak boleh sama dengan password darurat.");
    return;
  }
  webPassword=candidate;
  saveSettings();
  server.send(200,"text/plain","Password berhasil disimpan. Browser mungkin meminta login ulang; gunakan username admin dan password baru.");
}

void setupWeb() {
  server.on("/",HTTP_GET,handleRoot);
  server.on("/api/status",HTTP_GET,handleStatus);
  server.on("/api/settings",HTTP_GET,handleSettings);
  server.on("/api/save",HTTP_GET,handleSave);
  server.on("/api/sync",HTTP_GET,handleSync);
  server.on("/api/announce",HTTP_GET,handleAnnounce);
  server.on("/api/beep",HTTP_GET,handleBeep);
  server.on("/api/password",HTTP_POST,handlePasswordChange);
  server.onNotFound([]() {
    if (!requireWebAuth()) return;
    server.send(404,"text/plain","Halaman tidak ditemukan.");
  });
  server.begin();
}

void drawPanel(const DateTime& n) {
  if (!matrixOK) return;
  matrix->fillScreen(0);
  matrix->setTextWrap(false);
  matrix->setTextSize(1);
  uint16_t white=matrix->color565(255,255,255);
  uint16_t cyan=matrix->color565(0,220,255);
  uint16_t yellow=matrix->color565(255,180,0);
  matrix->setTextColor(white);
  matrix->setCursor(0,0);
  matrix->print(twoDigits(n.hour())+":"+twoDigits(n.minute()));
  matrix->setTextColor(cyan);
  matrix->setCursor(0,9);
  if (displayPage==0) {
    if (iqamahRunning && activeIqamahPrayer>=0) {
      uint32_t remaining=(iqamahDurationMs-(millis()-iqamahStartAt))/1000UL;
      matrix->print("IQAMAH "+String(remaining/60)+":"+twoDigits(remaining%60));
    } else {
      int idx=nextPrayerIndex(n.hour()*60+n.minute());
      String nextLabel=String(prayerShort[idx]);
      if (idx==1 && fridayMode && n.dayOfTheWeek()==5) nextLabel="JUMAT";
      matrix->print(nextLabel+" "+formatMinute(prayerValues[idx]));
    }
    matrix->setTextColor(yellow);
    matrix->setCursor(0,18);
    matrix->print(twoDigits(n.day())+"/"+twoDigits(n.month())+"/"+String(n.year()));
    matrix->setTextColor(white);
    matrix->setCursor(0,24);
    matrix->print("JADWAL SHALAT");
  } else if (displayPage==1) {
    matrix->print("SUB "+formatMinute(todayPrayer.fajr));
    matrix->setCursor(0,18);
    matrix->print(String((fridayMode && n.dayOfTheWeek()==5) ? "JUM " : "ZHR ")
                  +formatMinute(todayPrayer.dhuhr));
    matrix->setCursor(0,24);
    matrix->print("ASR "+formatMinute(todayPrayer.asr));
  } else if (displayPage==2) {
    matrix->print("MGR "+formatMinute(todayPrayer.maghrib));
    matrix->setCursor(0,18);
    matrix->print("ISY "+formatMinute(todayPrayer.isha));
    matrix->setTextColor(yellow);
    matrix->setCursor(0,24);
    matrix->print((fridayMode && n.dayOfTheWeek()==5) ? "SALAT JUMAT" : "JADWAL SALAT");
  } else {
    matrix->print("TGL HIJRIAH");
    matrix->setTextColor(yellow);
    matrix->setCursor(0,18);
    // Compact day/month/year display to fit 64x32.
    long hy,hm,hd;
    jdnToHijri(gregorianToJdn(n.year(),n.month(),n.day()),hy,hm,hd);
    matrix->print(String((int)hd)+"/"+String((int)hm)+"/"+String((int)hy));
    matrix->setTextColor(white);
    matrix->setCursor(0,24);
    matrix->print(twoDigits(n.day())+"/"+twoDigits(n.month())+"/"+String(n.year()));
  }
}

void checkEvents(const DateTime& n) {
  int nowMin=n.hour()*60+n.minute();
  uint32_t minuteKey=(uint32_t)n.unixtime()/60UL;
  if (minuteKey != lastMinuteKey) {
    lastMinuteKey=minuteKey;
    // Recalculate after midnight / date change.
    if (n.hour()==0 && n.minute()==0) {
      todayPrayer=calculatePrayerTimes(n);
      updatePrayerArray();
    }
  }
  uint32_t hourKey=(uint32_t)n.unixtime()/3600UL;
  if (hourlyBeep && n.minute()==0 && n.second()==0 && hourKey!=lastHourBeepKey) {
    lastHourBeepKey=hourKey;
    beep(1);
  }

  int dayCode=n.year()*10000+n.month()*100+n.day();
  for (int i=0;i<5;i++) {
    if (nowMin==prayerValues[i] && n.second()==0) {
      uint32_t key=(uint32_t)dayCode*10U+(uint32_t)i;
      if (key!=lastPrayerKey) {
        lastPrayerKey=key;
        if (prayerBeep) beep(3);
        activeIqamahPrayer=i;
        iqamahRunning=false;
        iqamahStartAt=0;
        if (autoAdzan && dfOK) playTrack(i==0 ? fajrTrack : adzanTrack,relayHoldSeconds);
        else {
          // Jika adzan otomatis dimatikan, hitung iqamah langsung setelah waktu salat.
          iqamahRunning=true;
          iqamahStartAt=millis();
          iqamahDurationMs=(uint32_t)iqamahMinutes[i]*60000UL;
        }
      }
    }
  }
}
void setupMatrix() {
  HUB75_I2S_CFG::i2s_pins pins = {
    PIN_R1,PIN_G1,PIN_B1,PIN_R2,PIN_G2,PIN_B2,
    PIN_A,PIN_B,PIN_C,PIN_D,-1,PIN_LAT,PIN_OE,PIN_CLK
  };
  HUB75_I2S_CFG cfg(64,32,1,pins);
  cfg.double_buff=false;
  matrix=new MatrixPanel_I2S_DMA(cfg);
  matrixOK=matrix->begin();
  if (matrixOK) {
    matrix->setBrightness8(brightness);
    matrix->clearScreen();
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_RELAY,OUTPUT);
  setRelay(false);
  pinMode(PIN_BUZZER,OUTPUT);
  noTone(PIN_BUZZER);

  loadSettings();

  Wire.begin(PIN_SDA,PIN_SCL);
  rtcOK=rtc.begin();
  if (rtcOK && rtc.lostPower()) {
    // Do not set an arbitrary clock. Sync from browser at 192.168.4.1.
    Serial.println("RTC lost power: lakukan sinkronisasi melalui web.");
  }

  dfSerial.begin(9600,SERIAL_8N1,PIN_DF_RX,PIN_DF_TX);
  delay(300);
  dfOK=dfPlayer.begin(dfSerial,false,false);
  if (dfOK) {
    dfPlayer.volume(volumeLevel); // 0..30
    dfPlayer.EQ(DFPLAYER_EQ_NORMAL);
  }

  setupMatrix();
  if (rtcOK) {
    todayPrayer=calculatePrayerTimes(rtc.now());
    updatePrayerArray();
  }

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID,AP_PASS);
  Serial.print("WiFi AP IP: ");
  Serial.println(WiFi.softAPIP());
  setupWeb();
}

void loop() {
  server.handleClient();

  if (rtcOK) {
    DateTime now=rtc.now();
    checkEvents(now);
    if (millis()-pageFlipAt>5000) {
      pageFlipAt=millis();
      displayPage=(displayPage+1)%4;
    }
    static uint32_t lastDraw=0;
    if (millis()-lastDraw>=500) {
      lastDraw=millis();
      drawPanel(now);
    }
  }

  if (relayOffAt && (int32_t)(millis()-relayOffAt)>=0) {
    setRelay(false);
    relayOffAt=0;
    if (activeIqamahPrayer>=0 && !iqamahRunning) {
      iqamahRunning=true;
      iqamahStartAt=millis();
      iqamahDurationMs=(uint32_t)iqamahMinutes[activeIqamahPrayer]*60000UL;
    }
  }
  if (iqamahRunning) {
    uint32_t elapsed=millis()-iqamahStartAt;
    if (elapsed>=iqamahDurationMs) {
      iqamahRunning=false;
      activeIqamahPrayer=-1;
    }
  }
  delay(2);
}
