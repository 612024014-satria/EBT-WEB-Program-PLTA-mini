/*
 * PLTA Monitor - ESP32 + INA219 + LCD I2C 16x2 + Web Server
 * Tugas Rancang PLTA (Flow Generator SEA 12V DC DB-268)
 *
 * MODE: Local web host (Access Point)
 *   Sambungkan HP/laptop ke Wi-Fi "EBT KEL 1" (sandi 123456789),
 *   lalu buka http://192.168.4.1 atau http://plta.local
 *   Tidak memerlukan router maupun internet.
 *
 * Wi-Fi dinyalakan PERTAMA, sebelum LCD dan INA219 diperiksa. Jika salah satu
 * tidak terdeteksi, jaringan tetap muncul dan penyebabnya tampil di Serial Monitor.
 *
 * Library (Library Manager): "Adafruit INA219" dan "LiquidCrystal I2C" (Frank de Brabander)
 * Board: ESP32 Dev Module
 *
 * Wiring I2C (INA219 dan LCD berbagi bus yang sama):
 *   SDA -> GPIO21, SCL -> GPIO22
 *   INA219 VCC -> 3V3, GND -> GND ESP32, alamat 0x40
 *   LCD I2C VCC -> VIN (5 V), GND -> GND, alamat umum 0x27 (beberapa modul 0x3F)
 *   Jika layar menyala tetapi tidak ada tulisan, putar trimmer kontras di belakang modul LCD.
 * Jalur ukur : Flow generator (+) -> INA219 VIN+ ; INA219 VIN- -> Step-Up IN+ -> beban
 *              Flow generator (-) dan GND Step-Up/beban disambung ke GND bersama.
 * Jalur catu : Baterai/power bank -> VIN ESP32 (terpisah dari jalur ukur), GND ke GND bersama.
 */
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Wire.h>
#include <Adafruit_INA219.h>
#include <LiquidCrystal_I2C.h>

// Local web host: ESP32 membuat jaringan Wi-Fi sendiri
const char* AP_SSID   = "EBT KEL 1";
const char* AP_PASS   = "123456789";   // minimal 8 karakter
const char* HOST_NAME = "plta";        // http://plta.local

#define LCD_ADDR 0x27                  // ganti 0x3F bila LCD tidak terdeteksi
Adafruit_INA219 ina(0x40);
LiquidCrystal_I2C lcd(LCD_ADDR, 16, 2);
WebServer server(80);

bool lcdOk = false, inaOk = false;
float busV = 0, curmA = 0, pmW = 0;
unsigned long lastRead = 0, lastRetry = 0;

const char INDEX_HTML[] PROGMEM = R"rawliteral(<!doctype html><html lang="id"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover"><style>body{margin:0}</style>
<title>PLTA Monitor</title>
<meta name="claude:viewport-fit-sides" content="cover">
<style>
/* Layout: instrument panel. Status bar, then V/I/P readouts beside a mirror of the 16x2 LCD,
   then trend chart + valve control, water/power path, and the TR.2 verification block. */
:root{
  --bg:#e6f0f4; --surface:#fbfeff; --surface2:#dcecf1; --line:#b9d2da;
  --ink:#082433; --muted:#47697a;
  --accent:#0a6d92; --accent-ink:#ffffff;
  --hero-a:#06344f; --hero-b:#0b6f8f; --hero-c:#1aa0a6; --hero-ink:#ffffff;
  --v:#2a62b8; --i:#b45210; --p:#0b8062;
  --good:#12794b; --warn:#9a5d00; --bad:#b0271e;
  --good-bg:#dcf1e6; --warn-bg:#f8ebcb; --bad-bg:#f8dad7;
  --lcd-bg:#b7d078; --lcd-fg:#1b2810;
  --font:system-ui,-apple-system,"Segoe UI",Roboto,"Helvetica Neue",Arial,sans-serif;
  --mono:ui-monospace,SFMono-Regular,Menlo,Consolas,"Liberation Mono",monospace;
}
@media (prefers-color-scheme: dark){:root:not([data-theme="light"]){
  --bg:#05151f; --surface:#0b2230; --surface2:#123246; --line:#21506a;
  --ink:#e1f1f7; --muted:#8fb2c1;
  --accent:#56c8ea; --accent-ink:#04202c;
  --hero-a:#041c2a; --hero-b:#0a5873; --hero-c:#127f87; --hero-ink:#ffffff;
  --v:#6ea4f2; --i:#f08f4c; --p:#3fd0a1;
  --good:#4fd18c; --warn:#e9b44c; --bad:#f27a70;
  --good-bg:#12392a; --warn-bg:#3a2e10; --bad-bg:#40201d;
  --lcd-bg:#7b9547; --lcd-fg:#0f1a06; color-scheme:dark}}
:root[data-theme="dark"]{
  --bg:#05151f; --surface:#0b2230; --surface2:#123246; --line:#21506a;
  --ink:#e1f1f7; --muted:#8fb2c1;
  --accent:#56c8ea; --accent-ink:#04202c;
  --hero-a:#041c2a; --hero-b:#0a5873; --hero-c:#127f87; --hero-ink:#ffffff;
  --v:#6ea4f2; --i:#f08f4c; --p:#3fd0a1;
  --good:#4fd18c; --warn:#e9b44c; --bad:#f27a70;
  --good-bg:#12392a; --warn-bg:#3a2e10; --bad-bg:#40201d;
  --lcd-bg:#7b9547; --lcd-fg:#0f1a06; color-scheme:dark}

*{box-sizing:border-box}
body{background:var(--bg);color:var(--ink);font:15px/1.5 var(--font);
  padding-block:20px 48px;
  padding-left:max(16px,env(safe-area-inset-left,0px));
  padding-right:max(16px,env(safe-area-inset-right,0px))}
.wrap{max-width:1120px;margin:0 auto;display:grid;gap:14px}
h1{font-size:22px;line-height:1.2;margin:0;letter-spacing:-.01em}
h2{font-size:15px;margin:0 0 10px;font-weight:650}
h3{font-size:13px;margin:0 0 8px;font-weight:650}
p{margin:0}
.muted{color:var(--muted)}
.small{font-size:13px}
.num{font-family:var(--mono);font-variant-numeric:tabular-nums}

.top{position:relative;overflow:hidden;display:flex;flex-wrap:wrap;gap:14px 20px;align-items:center;justify-content:space-between;
  padding:18px 20px 36px;border-radius:10px;color:var(--hero-ink);
  background:linear-gradient(135deg,var(--hero-a),var(--hero-b) 62%,var(--hero-c))}
.brand{display:flex;gap:14px;align-items:center;position:relative;z-index:1;min-width:0}
.turb{width:56px;height:56px;flex:none;animation:spin 6s linear infinite;animation-play-state:paused}
@keyframes spin{to{transform:rotate(360deg)}}
.top h1{color:var(--hero-ink)}
.top .sub{color:rgba(255,255,255,.8);font-size:13px;margin-top:2px}
.top .ctl{position:relative;z-index:1}
.waves{position:absolute;left:0;right:0;bottom:0;width:100%;height:28px;display:block}
.top .seg{border-color:rgba(255,255,255,.4)}
.top .seg button{background:rgba(255,255,255,.1);color:var(--hero-ink)}
.top .seg button+button{border-left-color:rgba(255,255,255,.4)}
.top .seg button[aria-pressed="true"]{background:#ffffff;color:#06344f}
.top .pill{background:rgba(255,255,255,.18);color:#ffffff}
.top .pill.good{background:#dcf1e6;color:#12794b}
.top .pill.warn{background:#f8ebcb;color:#9a5d00}
.top .pill.bad{background:#f8dad7;color:#b0271e}
.water{height:8px;border-radius:4px;margin:2px 0 8px;overflow:hidden;background:var(--surface2);position:relative}
.water::after{content:"";position:absolute;inset:0;opacity:.8;
  background-image:linear-gradient(90deg,var(--accent) 50%,transparent 50%);background-size:36px 100%;
  animation:flow var(--wdur,3s) linear infinite;animation-play-state:var(--wstate,paused)}
@keyframes flow{to{background-position:36px 0}}
@media (prefers-reduced-motion:reduce){.turb,.water::after{animation:none}}
.ctl{display:flex;flex-wrap:wrap;gap:10px;align-items:center}
.seg{display:inline-flex;border:1px solid var(--line);border-radius:7px;overflow:hidden}
.seg button{font:inherit;font-size:13px;padding:6px 12px;border:0;background:var(--surface);color:var(--ink);cursor:pointer}
.seg button+button{border-left:1px solid var(--line)}
.seg button[aria-pressed="true"]{background:var(--accent);color:var(--accent-ink);font-weight:600}
.btn{font:inherit;font-size:13px;padding:5px 11px;border:1px solid var(--line);background:var(--surface2);color:var(--ink);border-radius:6px;cursor:pointer}
.btn.primary{background:var(--accent);border-color:var(--accent);color:var(--accent-ink);font-weight:600}
.btn:disabled{opacity:.5;cursor:not-allowed}
button:focus-visible,input:focus-visible{outline:2px solid var(--accent);outline-offset:2px}
input[type=number],input[type=text]{font:inherit;font-family:var(--mono);font-size:14px;width:100px;padding:4px 8px;background:var(--surface);color:var(--ink);border:1px solid var(--line);border-radius:6px}
input[type=text]{width:190px}
td input[type=number]{width:78px}
.two.wide{grid-template-columns:minmax(0,1.5fr) minmax(0,1fr)}
input[type=range]{width:100%;accent-color:var(--accent)}

.pill{display:inline-flex;align-items:center;gap:6px;padding:2px 10px;border-radius:99px;font-size:12px;font-weight:600;white-space:nowrap;background:var(--surface2);color:var(--muted)}
.pill::before{content:"";width:7px;height:7px;border-radius:50%;background:currentColor}
.pill.good{background:var(--good-bg);color:var(--good)}
.pill.warn{background:var(--warn-bg);color:var(--warn)}
.pill.bad{background:var(--bad-bg);color:var(--bad)}

.card{background:var(--surface);border:1px solid var(--line);border-radius:8px;padding:14px 16px;min-width:0}
.kpis{display:grid;grid-template-columns:repeat(3,minmax(0,1fr)) minmax(0,1.3fr);gap:12px}
.lbl{font-size:12px;text-transform:uppercase;letter-spacing:.07em;color:var(--muted);display:flex;align-items:center;gap:7px}
.lbl i{width:9px;height:9px;border-radius:2px;display:inline-block}
.val{font-family:var(--mono);font-variant-numeric:tabular-nums;font-size:40px;line-height:1.15;margin:6px 0 4px;letter-spacing:-.02em}
.val small{font-size:15px;color:var(--muted);margin-left:4px;letter-spacing:0}
.kfoot{display:flex;flex-wrap:wrap;gap:6px 10px;align-items:center;font-size:12px;color:var(--muted)}

.lcd{background:var(--lcd-bg);color:var(--lcd-fg);border-radius:6px;padding:12px 14px;margin:8px 0 6px;font-family:var(--mono);font-size:clamp(15px,3.4vw,21px);line-height:1.5;white-space:pre;letter-spacing:.04em;box-shadow:inset 0 0 0 3px rgba(0,0,0,.18);overflow:hidden}

.main{display:grid;grid-template-columns:minmax(0,1fr) 300px;gap:12px}
.chart-head{display:flex;flex-wrap:wrap;gap:8px 16px;align-items:center;justify-content:space-between;margin-bottom:6px}
.readout{font-family:var(--mono);font-size:13px;color:var(--muted);min-height:20px}
svg.chart{width:100%;height:auto;display:block;touch-action:pan-y}
.grid{stroke:var(--line);stroke-width:1}
.tick{fill:var(--muted);font-size:11px;font-family:var(--mono)}
.guide{stroke:var(--muted);stroke-width:1;stroke-dasharray:3 3}

.flowrow{display:grid;grid-template-columns:110px 1fr;gap:6px 12px;align-items:center;padding:6px 0}
.flowrow+.flowrow{border-top:1px solid var(--line)}
.flow{display:flex;flex-wrap:wrap;align-items:center;gap:6px}
.node{padding:5px 10px;border:1px solid var(--line);border-radius:6px;background:var(--surface2);font-size:13px}
.node b{font-family:var(--mono);font-weight:600}
.arrow{color:var(--muted)}

.sumrow{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:10px}
.sum{border:1px solid var(--line);border-radius:8px;padding:10px 12px;background:var(--surface)}
.sum .n{font-size:12px;color:var(--muted);margin-bottom:6px}
.two{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px}
.bar{height:8px;background:var(--surface2);border-radius:4px;overflow:hidden;margin:8px 0}
.bar i{display:block;height:100%;width:0;background:var(--accent)}
.scroll{overflow-x:auto}
table{border-collapse:collapse;width:100%;font-size:13px}
th,td{text-align:left;padding:6px 8px;border-bottom:1px solid var(--line);vertical-align:middle}
th{font-size:12px;color:var(--muted);font-weight:600;white-space:nowrap}
td.num,th.num{text-align:right}
.tools{display:flex;flex-wrap:wrap;gap:8px;align-items:center}
textarea{width:100%;min-height:150px;font-family:var(--mono);font-size:12px;background:var(--surface);color:var(--ink);border:1px solid var(--line);border-radius:6px;padding:8px}
.note.bad{color:var(--bad);background:var(--bad-bg)}
.top .btn{background:rgba(255,255,255,.14);border-color:rgba(255,255,255,.4);color:#ffffff}
.tabs{display:flex;flex-wrap:wrap;gap:6px;margin-bottom:14px}
.tab{font:inherit;font-size:13px;padding:6px 12px;border:1px solid var(--line);border-radius:6px;background:var(--surface);color:var(--ink);cursor:pointer}
.tab[aria-pressed="true"]{background:var(--accent);border-color:var(--accent);color:var(--accent-ink);font-weight:600}
.steps{margin:0;padding-left:22px;display:grid;gap:8px;max-width:78ch}
.steps li::marker{color:var(--accent);font-weight:700}
.check{list-style:none;margin:0;padding:0;display:grid;gap:9px;max-width:78ch}
.check label{display:flex;gap:10px;align-items:flex-start;cursor:pointer}
.check input{margin-top:4px;accent-color:var(--accent);flex:none}
.check input:checked+span{color:var(--muted);text-decoration:line-through}
.diagram{width:100%;min-width:560px;max-width:760px;height:auto;display:block;margin:2px 0 12px}
.diagram text{fill:var(--ink);font-size:13px;font-family:var(--font)}
.diagram .cap{fill:var(--muted);font-size:12px}
.diagram rect{fill:var(--surface2);stroke:var(--line)}
.diagram .wire{stroke:var(--accent);stroke-width:2;fill:none}
.diagram .i2c{stroke:var(--i);stroke-width:2;stroke-dasharray:5 4;fill:none}
.warnbox{margin-top:12px;max-width:78ch}
.note{font-size:13px;color:var(--warn);background:var(--warn-bg);border-radius:6px;padding:8px 12px}

@media (max-width:900px){
  .kpis{grid-template-columns:repeat(3,minmax(0,1fr))}
  .kpis .lcdcard{grid-column:1/-1}
  .main{grid-template-columns:minmax(0,1fr)}
  .sumrow{grid-template-columns:repeat(2,minmax(0,1fr))}
  .two,.two.wide{grid-template-columns:minmax(0,1fr)}
}
@media (max-width:560px){
  .kpis{grid-template-columns:minmax(0,1fr)}
  .val{font-size:34px}
  .flowrow{grid-template-columns:minmax(0,1fr)}
}
</style>

<div class="wrap">
  <header class="top">
    <div class="brand">
      <svg id="turb" class="turb" viewBox="0 0 64 64" aria-hidden="true"><circle cx="32" cy="32" r="29" fill="none" stroke="#ffffff" stroke-opacity=".5" stroke-width="2"/><g fill="none" stroke="#ffffff" stroke-width="2.4" stroke-linecap="round"><path d="M32 32V9" transform="rotate(0 32 32)"/><path d="M32 32V9" transform="rotate(45 32 32)"/><path d="M32 32V9" transform="rotate(90 32 32)"/><path d="M32 32V9" transform="rotate(135 32 32)"/><path d="M32 32V9" transform="rotate(180 32 32)"/><path d="M32 32V9" transform="rotate(225 32 32)"/><path d="M32 32V9" transform="rotate(270 32 32)"/><path d="M32 32V9" transform="rotate(315 32 32)"/></g><g fill="#8fe3f2"><path d="M26.5 9Q32 1.5 37.5 9Q32 14.5 26.5 9Z" transform="rotate(0 32 32)"/><path d="M26.5 9Q32 1.5 37.5 9Q32 14.5 26.5 9Z" transform="rotate(45 32 32)"/><path d="M26.5 9Q32 1.5 37.5 9Q32 14.5 26.5 9Z" transform="rotate(90 32 32)"/><path d="M26.5 9Q32 1.5 37.5 9Q32 14.5 26.5 9Z" transform="rotate(135 32 32)"/><path d="M26.5 9Q32 1.5 37.5 9Q32 14.5 26.5 9Z" transform="rotate(180 32 32)"/><path d="M26.5 9Q32 1.5 37.5 9Q32 14.5 26.5 9Z" transform="rotate(225 32 32)"/><path d="M26.5 9Q32 1.5 37.5 9Q32 14.5 26.5 9Z" transform="rotate(270 32 32)"/><path d="M26.5 9Q32 1.5 37.5 9Q32 14.5 26.5 9Z" transform="rotate(315 32 32)"/></g><circle cx="32" cy="32" r="5.5" fill="#ffffff"/></svg>
      <div>
        <h1>PLTA Monitor</h1>
        <p class="sub">Flow Generator SEA 12V DC (DB-268) · INA219 · ESP32 · LCD I2C 16×2</p>
      </div>
    </div>
    <div class="ctl">
      <button id="guideBtn" class="btn" type="button">Panduan langkah</button>
      <span id="pill" class="pill">Simulasi</span>
      <div class="seg" role="group" aria-label="Sumber data">
        <button id="mSim" type="button" aria-pressed="true">Simulasi</button>
        <button id="mLive" type="button" aria-pressed="false">ESP32</button>
      </div>
    </div>
    <svg class="waves" viewBox="0 0 1200 28" preserveAspectRatio="none" aria-hidden="true"><path d="M0 14 Q75 2 150 14 T300 14 T450 14 T600 14 T750 14 T900 14 T1050 14 T1200 14 V28 H0Z" fill="#ffffff" fill-opacity=".14"/><path d="M0 20 Q75 9 150 20 T300 20 T450 20 T600 20 T750 20 T900 20 T1050 20 T1200 20 V28 H0Z" fill="#ffffff" fill-opacity=".1"/></svg>
  </header>

  <div id="alert" class="note" role="status" hidden></div>

  <div id="liveBar" class="card" hidden>
    <div class="tools">
      <label for="base" class="small muted">Alamat ESP32</label>
      <input id="base" type="text" placeholder="kosong = alamat halaman ini" autocomplete="off">
      <span class="small muted">Data diambil dari <span class="num">/data</span> setiap 1 detik.</span>
      <span class="small muted">Wi-Fi <span id="rssi" class="num">—</span> dBm · ESP32 aktif <span id="upt" class="num">—</span></span>
    </div>
    <p id="httpsNote" class="note" style="margin-top:10px" hidden>Halaman ini dibuka lewat https, sehingga browser memblokir akses ke ESP32 yang memakai http. Unggah sketch ke ESP32, lalu buka alamat IP-nya (misalnya http://192.168.4.1) langsung di browser.</p>
  </div>

  <section class="kpis" aria-label="Pembacaan langsung">
    <div class="card">
      <div class="lbl"><i style="background:var(--v)"></i>Tegangan V_gen</div>
      <div class="val" style="color:var(--v)"><span id="kv">—</span><small>V</small></div>
      <div class="kfoot"><span id="kvs" class="pill">—</span><span>maks <span id="kvm" class="num">—</span> V</span></div>
    </div>
    <div class="card">
      <div class="lbl"><i style="background:var(--i)"></i>Arus I</div>
      <div class="val" style="color:var(--i)"><span id="ki">—</span><small>mA</small></div>
      <div class="kfoot"><span>shunt 0,1 Ω</span><span>maks <span id="kim" class="num">—</span> mA</span></div>
    </div>
    <div class="card">
      <div class="lbl"><i style="background:var(--p)"></i>Daya P</div>
      <div class="val" style="color:var(--p)"><span id="kp">—</span><small>mW</small></div>
      <div class="kfoot"><span>P = V × I</span><span>maks <span id="kpm" class="num">—</span> mW</span><span>energi <span id="ken" class="num">0.00</span> mWh</span></div>
    </div>
    <div class="card lcdcard">
      <div class="lbl">Cermin LCD I2C 16×2</div>
      <div class="lcd" id="lcd" aria-label="Isi layar LCD"> </div>
      <p class="small muted">Isi layar sama dengan LCD pada alat, dihitung dengan format yang sama dengan firmware.</p>
    </div>
  </section>

  <section class="main">
    <div class="card">
      <div class="chart-head">
        <h2 style="margin:0">Grafik 120 detik terakhir</h2>
        <div class="seg" role="group" aria-label="Besaran grafik">
          <button type="button" data-m="p" aria-pressed="true">Daya</button>
          <button type="button" data-m="v" aria-pressed="false">Tegangan</button>
          <button type="button" data-m="i" aria-pressed="false">Arus</button>
        </div>
      </div>
      <div id="readout" class="readout"> </div>
      <svg id="chart" class="chart" viewBox="0 0 640 230" role="img" aria-label="Grafik pembacaan terhadap waktu"></svg>
    </div>

    <div class="card">
      <h2>Bukaan katup</h2>
      <div class="num" style="font-size:30px"><span id="vOut">55</span><small class="muted" style="font-size:15px"> %</small></div>
      <input id="valve" type="range" min="0" max="100" step="1" value="55" aria-label="Bukaan katup dalam persen">
      <div class="tools" style="margin:8px 0 10px">
        <button class="btn" type="button" data-pre="25">Kecil</button>
        <button class="btn" type="button" data-pre="55">Sedang</button>
        <button class="btn" type="button" data-pre="100">Penuh</button>
      </div>
      <label class="small" style="display:flex;gap:8px;align-items:center"><input id="drop" type="checkbox"> Simulasikan daya generator drop</label>
      <div style="margin-top:12px"><button id="resetStat" class="btn" type="button">Reset nilai maks dan energi</button></div>
      <p id="valveNote" class="small muted" style="margin-top:10px">Kontrol ini menggerakkan data simulasi. Pada mode ESP32, putar katup pada alat.</p>
    </div>
  </section>

  <section class="card">
    <h2>Jalur sistem</h2>
    <div class="flowrow"><span class="small muted">Jalur air</span>
      <div><div class="water" id="water"></div><div class="flow"><span class="node">Kran PAM</span><span class="arrow">→</span><span class="node">Selang penstock</span><span class="arrow">→</span><span class="node">Katup <b id="fValve">55%</b></span><span class="arrow">→</span><span class="node">Inlet flow generator</span><span class="arrow">→</span><span class="node">Outlet / pembuangan</span></div></div></div>
    <div class="flowrow"><span class="small muted">Jalur ukur</span>
      <div class="flow"><span class="node">Flow generator</span><span class="arrow">→</span><span class="node">INA219 <b id="fIna">—</b></span><span class="arrow">→</span><span class="node">Step-Up (V_out ≥ 5 V)</span><span class="arrow">→</span><span class="node">Beban 100 Ω / LED</span></div></div>
    <div class="flowrow"><span class="small muted">Catu mandiri</span>
      <div class="flow"><span class="node">Baterai (VIN)</span><span class="arrow">→</span><span class="node">ESP32</span><span class="arrow">→</span><span class="node">LCD I2C</span><span class="arrow">+</span><span class="node">Web server</span></div></div>
  </section>

  <section class="card">
    <h2>Verifikasi spesifikasi (Tabel TR.2)</h2>
    <div class="sumrow" style="margin-bottom:14px">
      <div class="sum"><div class="n">Pembaruan data ≤ 2 detik</div><span id="sUpd" class="pill">Menunggu data</span></div>
      <div class="sum"><div class="n">Operasi kontinu ≥ 10 menit</div><span id="sRun" class="pill">Belum dimulai</span></div>
      <div class="sum"><div class="n">Galat INA219 ≤ 5%</div><span id="sAcc" class="pill">Menunggu data</span></div>
      <div class="sum"><div class="n">V_out Step-Up ≥ 5 V</div><span id="sOut" class="pill">Menunggu data</span></div>
    </div>

    <div class="two">
      <div>
        <h3>Keandalan operasi berbeban</h3>
        <div class="tools">
          <button id="runBtn" class="btn primary" type="button">Mulai uji 10 menit</button>
          <span class="num small" id="runT">00:00 / 10:00</span>
          <span class="small muted">Rata-rata interval data <span id="intv" class="num">—</span> s</span>
          <span class="small muted">Putus: <span id="disc" class="num">0</span>×</span>
        </div>
        <div class="bar" aria-hidden="true"><i id="runBar"></i></div>
        <div class="scroll"><table>
          <thead><tr><th>Waktu</th><th class="num">V (V)</th><th class="num">I (mA)</th><th class="num">P (mW)</th></tr></thead>
          <tbody id="runBody"></tbody></table></div>
        <p class="small muted" style="margin-top:6px">Pencatatan otomatis setiap 2 menit selama uji berjalan.</p>
      </div>
      <div>
        <h3>Kalibrasi INA219 terhadap multimeter</h3>
        <div class="scroll"><table>
          <thead><tr><th>Uji</th><th class="num">INA219 (V)</th><th></th><th>Multimeter (V)</th><th class="num">Galat</th><th></th></tr></thead>
          <tbody id="accBody"></tbody></table></div>
        <p class="small muted" style="margin-top:6px">Tekan Ambil saat multimeter terpasang pada titik ukur yang sama, lalu isi nilainya. Galat = |INA − multimeter| ÷ multimeter × 100%.</p>
      </div>
    </div>
  </section>

  <section class="two wide">
    <div class="card">
      <h2>Kinerja pada variasi bukaan katup</h2>
      <div class="scroll"><table>
        <thead><tr><th>Bukaan</th><th class="num">V (V)</th><th class="num">I (mA)</th><th class="num">P (mW)</th><th>V_gen 0 beban (V)</th><th>V_out (V)</th><th></th></tr></thead>
        <tbody id="capBody"></tbody></table></div>
      <p class="small muted" style="margin-top:6px">Tekan Catat setelah pembacaan stabil. V_gen tanpa beban dan V_out diukur dengan multimeter.</p>
    </div>
    <div class="card">
      <h2>Daya hidrolik dan efisiensi</h2>
      <div class="tools" style="margin-bottom:10px">
        <label class="small" for="hq">Debit Q (L/menit)</label><input id="hq" type="number" step="0.1" min="0" value="4">
        <label class="small" for="hh">Head h (m)</label><input id="hh" type="number" step="0.1" min="0" value="1.5">
      </div>
      <p class="small muted">Nilai awal hanya contoh. Isi dengan hasil ukur debit dan ketinggian.</p>
      <table style="margin-top:8px"><tbody>
        <tr><td>P hidrolik = ρ·g·Q·h</td><td class="num" id="hp">—</td></tr>
        <tr><td>P listrik (pembacaan sekarang)</td><td class="num" id="he">—</td></tr>
        <tr><td>Efisiensi η = P listrik ÷ P hidrolik</td><td class="num" id="hn">—</td></tr>
      </tbody></table>
    </div>
  </section>

  <section class="card" id="panduan">
    <h2>Panduan langkah</h2>
    <div class="tabs" role="group" aria-label="Tahap pengerjaan">
      <button class="tab" type="button" data-tab="t1" aria-pressed="true">1. Mekanik</button>
      <button class="tab" type="button" data-tab="t2" aria-pressed="false">2. Wiring</button>
      <button class="tab" type="button" data-tab="t3" aria-pressed="false">3. Firmware</button>
      <button class="tab" type="button" data-tab="t4" aria-pressed="false">4. Akses web</button>
      <button class="tab" type="button" data-tab="t5" aria-pressed="false">5. Pengujian TR.2</button>
    </div>

    <div class="panel" id="t1">
      <ol class="steps">
        <li>Sambungkan selang PVC penstock dari kran PAM langsung ke inlet flow generator. Pasang katup pengatur debit (ball valve) pada jalur selang masuk. Tidak ada bak penampung atas, bak penampung bawah, maupun pompa.</li>
        <li>Pasang flow generator pada dudukan yang kokoh dan tidak bergetar. Arahkan outlet ke ember atau saluran pembuangan agar air mengalir bebas.</li>
        <li>Oleskan sealant pada sambungan selang dan inlet, lalu tunggu sampai kering sesuai petunjuk produk.</li>
        <li>Lakukan leak test: buka katup kecil, sedang, lalu penuh, dan amati setiap sambungan. Perbaiki bila ada rembesan.</li>
        <li>Letakkan ESP32, INA219, LCD, dan modul Step-Up di tempat yang aman dari cipratan air.</li>
      </ol>
    </div>

    <div class="panel" id="t2" hidden>
      <div class="scroll"><svg class="diagram" viewBox="0 0 640 210" role="img" aria-label="Diagram wiring: jalur ukur dan jalur catu mandiri">
        <defs>
          <marker id="ah" viewBox="0 0 8 8" refX="7" refY="4" markerWidth="7" markerHeight="7" orient="auto"><path d="M0 0L8 4L0 8Z" style="fill:var(--accent)"/></marker>
          <marker id="ai" viewBox="0 0 8 8" refX="7" refY="4" markerWidth="7" markerHeight="7" orient="auto"><path d="M0 0L8 4L0 8Z" style="fill:var(--i)"/></marker>
        </defs>
        <text class="cap" x="10" y="16">Jalur ukur (daya generator)</text>
        <rect x="10" y="26" width="120" height="44" rx="6"/><text x="70" y="53" text-anchor="middle">Flow generator</text>
        <rect x="180" y="26" width="120" height="44" rx="6"/><text x="240" y="53" text-anchor="middle">INA219</text>
        <rect x="350" y="26" width="120" height="44" rx="6"/><text x="410" y="53" text-anchor="middle">Step-Up</text>
        <rect x="510" y="26" width="120" height="44" rx="6"/><text x="570" y="53" text-anchor="middle">Beban 100 Ω / LED</text>
        <path class="wire" d="M130 48H178" marker-end="url(#ah)"/><path class="wire" d="M300 48H348" marker-end="url(#ah)"/><path class="wire" d="M470 48H508" marker-end="url(#ah)"/>
        <text class="cap" x="10" y="132">Jalur catu mandiri dan data</text>
        <rect x="10" y="142" width="120" height="44" rx="6"/><text x="70" y="169" text-anchor="middle">Baterai 3×AA</text>
        <rect x="180" y="142" width="120" height="44" rx="6"/><text x="240" y="169" text-anchor="middle">ESP32</text>
        <rect x="350" y="142" width="120" height="44" rx="6"/><text x="410" y="169" text-anchor="middle">LCD I2C 16×2</text>
        <path class="wire" d="M130 164H178" marker-end="url(#ah)"/>
        <path class="i2c" d="M300 164H348" marker-end="url(#ai)"/>
        <path class="i2c" d="M240 142V72" marker-end="url(#ai)"/>
        <text class="cap" x="250" y="112">I2C: SDA GPIO21, SCL GPIO22</text>
        <text class="cap" x="10" y="205">Semua GND (baterai, ESP32, INA219, LCD, generator, Step-Up) disambung bersama.</text>
      </svg></div>
      <div class="scroll"><table>
        <thead><tr><th>Dari</th><th>Ke</th><th>Keterangan</th></tr></thead>
        <tbody>
          <tr><td>Flow generator (+)</td><td>INA219 VIN+</td><td>arus melewati shunt 0,1 Ω</td></tr>
          <tr><td>INA219 VIN−</td><td>Step-Up IN+</td><td>jangan terbalik dengan VIN+</td></tr>
          <tr><td>Step-Up OUT+</td><td>Beban (+)</td><td>V_out ≥ 5 V, beban 100 Ω atau LED</td></tr>
          <tr><td>Flow generator (−), Step-Up GND, beban (−)</td><td>GND bersama</td><td>juga ke GND ESP32</td></tr>
          <tr><td>Baterai (+) 4,5 V</td><td>ESP32 VIN</td><td>catu ESP32, bukan dari generator</td></tr>
          <tr><td>Baterai (−)</td><td>ESP32 GND</td><td></td></tr>
          <tr><td>ESP32 3V3</td><td>INA219 VCC</td><td>modul 3,3 V</td></tr>
          <tr><td>ESP32 VIN</td><td>LCD I2C VCC</td><td>modul LCD I2C umumnya 5 V</td></tr>
          <tr><td>ESP32 GPIO21 (SDA)</td><td>INA219 SDA dan LCD SDA</td><td>alamat INA219 0x40, LCD 0x27 (atau 0x3F)</td></tr>
          <tr><td>ESP32 GPIO22 (SCL)</td><td>INA219 SCL dan LCD SCL</td><td></td></tr>
        </tbody></table></div>
      <p class="note warnbox">Dua jalur daya tetap terpisah, tetapi ground-nya harus bertemu agar INA219 punya acuan tegangan yang sama dengan ESP32. Periksa polaritas sebelum mengalirkan air.</p>
    </div>

    <div class="panel" id="t3" hidden>
      <ol class="steps">
        <li>Di Arduino IDE, buka Boards Manager dan pasang paket <b>esp32 by Espressif Systems</b>.</li>
        <li>Di Library Manager, pasang <b>Adafruit INA219</b> dan <b>LiquidCrystal I2C</b> (Frank de Brabander).</li>
        <li>Buka <span class="num">plta_monitor.ino</span>. Nama dan sandi Wi-Fi buatan ESP32 diatur pada <span class="num">AP_SSID</span> dan <span class="num">AP_PASS</span> (contoh: <span class="num">EBT KEL</span> dan <span class="num">123456789</span>, sandi minimal 8 karakter).</li>
        <li>Pilih board <b>ESP32 Dev Module</b> dan port yang benar, lalu tekan Upload. Jika gagal terhubung, tahan tombol BOOT saat proses upload dimulai.</li>
        <li>Buka Serial Monitor pada 115200 baud. Nama Wi-Fi dan alamat IP tampil di sana dan di layar LCD selama 3 detik.</li>
        <li>Jika LCD atau INA219 tidak terdeteksi, periksa kabel SDA/SCL dan alamat I2C (LCD 0x27 atau 0x3F, INA219 0x40).</li>
      </ol>
    </div>

    <div class="panel" id="t4" hidden>
      <ol class="steps">
        <li>Nyalakan ESP32. Di HP atau laptop, buka daftar Wi-Fi (pita 2,4 GHz), pilih jaringan buatan ESP32 sesuai <span class="num">AP_SSID</span> (contoh: <span class="num">EBT KEL</span>), lalu masukkan sandi <span class="num">AP_PASS</span>.</li>
        <li>Buka <span class="num">http://192.168.4.1</span> di browser. <span class="num">http://plta.local</span> juga bisa dicoba, tetapi tidak semua Android mendukungnya.</li>
        <li>Jaringan ini tidak punya internet. Jika HP bertanya, pilih tetap terhubung dan matikan data seluler.</li>
        <li>Halaman otomatis memakai mode ESP32 dan memperbarui data tiap 1 detik. Bandingkan angka V, I, dan P dengan layar LCD.</li>
        <li>Putar katup dan perhatikan grafik serta cermin LCD mengikuti perubahan.</li>
      </ol>
    </div>

    <div class="panel" id="t5" hidden>
      <ul class="check">
        <li><label><input type="checkbox" data-chk="c1"><span>Leak test selesai pada bukaan kecil, sedang, dan penuh tanpa kebocoran.</span></label></li>
        <li><label><input type="checkbox" data-chk="c2"><span>Ukur V_gen tanpa beban dengan multimeter pada tiga bukaan, isi pada tabel kinerja.</span></label></li>
        <li><label><input type="checkbox" data-chk="c3"><span>Ukur V_out Step-Up tanpa beban dan berbeban (100 Ω atau LED), isi pada tabel kinerja.</span></label></li>
        <li><label><input type="checkbox" data-chk="c4"><span>Tekan Catat pada tiap bukaan setelah pembacaan stabil.</span></label></li>
        <li><label><input type="checkbox" data-chk="c5"><span>Kalibrasi INA219: tiga kali Ambil bersama pembacaan multimeter, pastikan galat ≤ 5%.</span></label></li>
        <li><label><input type="checkbox" data-chk="c6"><span>Amati LCD: angka stabil tanpa glitch dan berubah paling lama setiap 1 detik. Foto layarnya.</span></label></li>
        <li><label><input type="checkbox" data-chk="c7"><span>Amati web: pembaruan ≤ 2 detik, sama dengan LCD, tetap stabil saat bukaan diubah dan daya generator turun. Ambil screenshot.</span></label></li>
        <li><label><input type="checkbox" data-chk="c8"><span>Jalankan uji 10 menit berbeban, pastikan log 2 menit terisi dan tidak ada putus koneksi.</span></label></li>
        <li><label><input type="checkbox" data-chk="c9"><span>Salin ringkasan data dan susun laporan bagian A sampai F. Bagian E wajib berisi angka, foto alat ukur, foto LCD, dan screenshot web.</span></label></li>
      </ul>
      <div class="bar" aria-hidden="true" style="max-width:78ch"><i id="chkBar"></i></div>
      <p class="small muted"><span id="chkN" class="num">0</span> dari 9 langkah selesai. Centang disimpan di browser ini saja.</p>
    </div>
  </section>

  <section class="card">
    <h2>Ekspor untuk laporan</h2>
    <div class="tools">
      <button id="copyBtn" class="btn primary" type="button">Salin ringkasan data</button>
      <span id="copyMsg" class="small muted"></span>
    </div>
    <textarea id="exp" hidden readonly aria-label="Ringkasan data"></textarea>
  </section>
</div>

<script>
(function(){
"use strict";
var $=function(id){return document.getElementById(id)};
var N=120, KEY="plta-monitor-v1";
var onDevice=/^\d+\.\d+\.\d+\.\d+$/.test(location.hostname)||/\.local$/.test(location.hostname);
var mode=onDevice?"live":"sim", metric="p", hover=null;
var samples=[], stamps=[], fails=0, connected=false, disc=0, lastSample=null;
var valve=55, q=0.62;
var max={v:0,i:0,p:0}, energy=0;
var run={on:false,start:0,logs:[],broken:false,done:false};
var chk={};
var acc=[{ina:null,mm:""},{ina:null,mm:""},{ina:null,mm:""}];
var capKeys=[["kecil","Kecil"],["sedang","Sedang"],["penuh","Penuh"]];
var cap={kecil:{},sedang:{},penuh:{}};
var M={
  v:{name:"Tegangan",unit:"V",dec:2,col:"--v"},
  i:{name:"Arus",unit:"mA",dec:1,col:"--i"},
  p:{name:"Daya",unit:"mW",dec:1,col:"--p"}
};
function f(x,d){return (typeof x==="number"&&isFinite(x))?x.toFixed(d):"—"}
function mmss(s){s=Math.max(0,Math.floor(s));return ("0"+Math.floor(s/60)).slice(-2)+":"+("0"+(s%60)).slice(-2)}
function setPill(el,cls,txt){el.className="pill"+(cls?" "+cls:"");el.textContent=txt}

/* ---------- storage (per-viewer convenience only) ---------- */
function save(){try{localStorage.setItem(KEY,JSON.stringify({acc:acc,cap:cap,chk:chk,base:$("base").value,hq:$("hq").value,hh:$("hh").value}))}catch(e){}}
function load(){try{var s=JSON.parse(localStorage.getItem(KEY)||"null");if(!s)return;
  if(s.acc)acc=s.acc; if(s.cap)cap=s.cap; if(s.chk)chk=s.chk; $("base").value=s.base||""; if(s.hq)$("hq").value=s.hq; if(s.hh)$("hh").value=s.hh}catch(e){}}

/* ---------- data sources ---------- */
function simRead(){
  var target=$("drop").checked?0.12:Math.pow(valve/100,0.8);
  q+=(target-q)*0.35;
  var n=function(){return 1+(Math.random()-0.5)*0.04};
  var v=Math.max(0,5*q*0.62*n()), i=Math.max(0,220*Math.pow(q,1.4)*n());
  return {v:v,i:i,p:v*i};
}
function liveRead(){
  var base=$("base").value.replace(/\/+$/,"");
  var ctl=new AbortController(), to=setTimeout(function(){ctl.abort()},1500);
  return fetch(base+"/data",{cache:"no-store",signal:ctl.signal}).then(function(r){
    clearTimeout(to); if(!r.ok)throw 0; return r.json();
  }).then(function(d){
    if(![d.v,d.i,d.p].every(function(x){return typeof x==="number"&&isFinite(x)}))throw 0;
    return {v:d.v,i:d.i,p:d.p,rssi:d.rssi,up:d.up};
  }).catch(function(){clearTimeout(to);return null});
}

function tick(){
  var job=mode==="sim"?Promise.resolve(simRead()):liveRead();
  job.then(function(d){
    if(d){onSample(d)}else{onMiss()}
    render();
  }).then(function(){setTimeout(tick,1000)},function(){setTimeout(tick,1000)});
}
function onSample(d){
  var now=Date.now();
  var dt=stamps.length?Math.min(5,(now-stamps[stamps.length-1])/1000):1;
  energy+=d.p*dt/3600;
  if(!connected&&mode==="live"&&samples.length>0){/* reconnected */}
  connected=true; fails=0;
  lastSample=d; samples.push(d); if(samples.length>N)samples.shift();
  stamps.push(now); if(stamps.length>11)stamps.shift();
  ["v","i","p"].forEach(function(k){if(d[k]>max[k])max[k]=d[k]});
  if(run.on){
    var el=(now-run.start)/1000;
    if(run.logs.length<6&&el>=run.logs.length*120){run.logs.push({t:run.logs.length*120,v:d.v,i:d.i,p:d.p});renderRun()}
    if(el>=600&&run.logs.length>=6){run.on=false;run.done=true;$("runBtn").textContent="Ulangi uji 10 menit"}
  }
}
function onMiss(){
  fails++;
  if(fails>=3&&connected){connected=false;disc++;if(run.on){run.on=false;run.broken=true;$("runBtn").textContent="Ulangi uji 10 menit"}}
}

/* ---------- rendering ---------- */
function render(){renderKPI();renderLCD();renderChart();renderRun();renderSummary();renderHyd()}

function renderKPI(){
  var d=lastSample;
  $("kv").textContent=d?f(d.v,2):"—"; $("ki").textContent=d?f(d.i,1):"—"; $("kp").textContent=d?f(d.p,1):"—";
  $("ken").textContent=energy.toFixed(2);
  $("kvm").textContent=f(max.v,2); $("kim").textContent=f(max.i,1); $("kpm").textContent=f(max.p,1);
  if(!d){setPill($("kvs"),"","Menunggu data")}
  else if(d.v>=1.5)setPill($("kvs"),"good","Sesuai target ≥ 1,5 V");
  else if(d.v>=0.3)setPill($("kvs"),"warn","Di bawah 1,5 V");
  else setPill($("kvs"),"bad","Tidak ada aliran");
  $("fIna").textContent=d?f(d.v,2)+" V · "+f(d.i,0)+" mA":"—";
  if(d&&d.up!==undefined){$("rssi").textContent=d.rssi?d.rssi:"—";$("upt").textContent=mmss(d.up)}
  var al=$("alert");
  if(mode==="live"&&!connected&&samples.length){al.className="note bad";al.textContent="Koneksi ke ESP32 terputus. Periksa Wi-Fi dan catu baterai ESP32.";al.hidden=false}
  else if(d&&d.v<0.3){al.className="note";al.textContent="Tidak ada aliran terdeteksi. Periksa katup, selang, dan sambungan flow generator.";al.hidden=false}
  else al.hidden=true;
  var pw=d?Math.min(1,d.p/900):0, run_=pw>0.002?"running":"paused", tb=$("turb"), wt=$("water");
  tb.style.animationDuration=(6-5.4*pw).toFixed(2)+"s"; tb.style.animationPlayState=run_;
  wt.style.setProperty("--wdur",(3-2.4*pw).toFixed(2)+"s"); wt.style.setProperty("--wstate",run_);
  $("fValve").textContent=mode==="sim"?valve+"%":"manual";
  var p=$("pill");
  if(mode==="sim")setPill(p,"warn","Data simulasi");
  else if(connected)setPill(p,"good","Terhubung ke ESP32");
  else setPill(p,"bad",samples.length?"Terputus":"Menghubungkan");
}
function pad(s){return (s+"                ").slice(0,16)}
function lcdLines(d){
  return [pad("V:"+d.v.toFixed(2)+"V I:"+d.i.toFixed(0)+"mA"),pad("P:"+d.p.toFixed(1)+"mW")];
}
function renderLCD(){
  var l=lastSample?lcdLines(lastSample):[pad("Menunggu data"),pad("")];
  $("lcd").textContent=l[0]+"\n"+l[1];
}

function niceMax(x){var mag=Math.pow(10,Math.floor(Math.log10(x))),s=[1,2,4,8,10];
  for(var k=0;k<s.length;k++){if(s[k]*mag>=x)return s[k]*mag}return 10*mag}
function renderChart(){
  var m=M[metric], arr=samples.map(function(s){return s[metric]});
  var W=640,H=230,L=46,R=12,T=12,B=28,pw=W-L-R,ph=H-T-B;
  var top=niceMax(Math.max.apply(null,arr.concat([0.0001]))*1.1), g="";
  for(var k=0;k<=4;k++){
    var y=T+ph-(k/4)*ph;
    g+='<line class="grid" x1="'+L+'" x2="'+(W-R)+'" y1="'+y+'" y2="'+y+'"/>'+
       '<text class="tick" x="'+(L-6)+'" y="'+(y+4)+'" text-anchor="end">'+(+(top*k/4).toFixed(2))+'</text>';
  }
  g+='<text class="tick" x="'+L+'" y="'+(H-8)+'">−120 s</text><text class="tick" x="'+(L+pw/2)+'" y="'+(H-8)+'" text-anchor="middle">−60 s</text><text class="tick" x="'+(W-R)+'" y="'+(H-8)+'" text-anchor="end">sekarang</text>';
  var pts=arr.map(function(v,idx){return [L+((N-arr.length+idx)/(N-1))*pw, T+ph-(v/top)*ph]});
  if(pts.length>1){
    var line=pts.map(function(p,ix){return (ix?"L":"M")+p[0].toFixed(1)+" "+p[1].toFixed(1)}).join("");
    var area=line+"L"+pts[pts.length-1][0].toFixed(1)+" "+(T+ph)+"L"+pts[0][0].toFixed(1)+" "+(T+ph)+"Z";
    g+='<path d="'+area+'" style="fill:var('+m.col+');fill-opacity:.13"/>';
    g+='<path d="'+line+'" style="fill:none;stroke:var('+m.col+');stroke-width:2;stroke-linejoin:round"/>';
  }
  if(pts.length){var e=pts[pts.length-1];g+='<circle cx="'+e[0].toFixed(1)+'" cy="'+e[1].toFixed(1)+'" r="4" style="fill:var('+m.col+');stroke:var(--surface);stroke-width:2"/>'}
  var txt;
  if(hover!==null&&arr.length&&hover<arr.length){
    var hp=pts[hover]; g+='<line class="guide" x1="'+hp[0]+'" x2="'+hp[0]+'" y1="'+T+'" y2="'+(T+ph)+'"/>';
    txt=m.name+" "+arr[hover].toFixed(m.dec)+" "+m.unit+" · "+(arr.length-1-hover)+" s lalu";
  }else txt=arr.length?m.name+" "+arr[arr.length-1].toFixed(m.dec)+" "+m.unit+" · sekarang":"Menunggu data";
  $("chart").innerHTML=g; $("readout").textContent=txt;
}

function renderRun(){
  var rb=$("runBody"), h="";
  for(var k=0;k<6;k++){var l=run.logs[k];
    h+="<tr><td class='num'>"+mmss(k*120)+"</td>"+(l?"<td class='num'>"+f(l.v,2)+"</td><td class='num'>"+f(l.i,1)+"</td><td class='num'>"+f(l.p,1)+"</td>":"<td class='num'>—</td><td class='num'>—</td><td class='num'>—</td>")+"</tr>";}
  rb.innerHTML=h;
  var el=run.on?(Date.now()-run.start)/1000:(run.done?600:(run.logs.length?run.logs.length*120-120:0));
  if(run.on)el=Math.min(600,el);
  $("runT").textContent=mmss(el)+" / 10:00";
  $("runBar").style.width=Math.min(100,el/6)+"%";
  $("disc").textContent=disc;
}
function renderSummary(){
  var iv=null;
  if(stamps.length>2){iv=(stamps[stamps.length-1]-stamps[0])/(stamps.length-1)/1000}
  $("intv").textContent=iv===null?"—":iv.toFixed(2);
  if(iv===null)setPill($("sUpd"),"","Menunggu data"); else if(iv<=2)setPill($("sUpd"),"good","Tercapai"); else setPill($("sUpd"),"bad","Tidak tercapai");
  if(run.broken)setPill($("sRun"),"bad","Tidak tercapai (koneksi putus)");
  else if(run.done)setPill($("sRun"),"good","Tercapai");
  else if(run.on)setPill($("sRun"),"warn","Berjalan");
  else setPill($("sRun"),"","Belum dimulai");
  var ok=0,bad=0,fill=0;
  acc.forEach(function(a){var e=accErr(a);if(e!==null){fill++;if(e<=5)ok++;else bad++}});
  if(bad)setPill($("sAcc"),"bad","Tidak tercapai"); else if(ok===3)setPill($("sAcc"),"good","Tercapai"); else setPill($("sAcc"),"",fill+" dari 3 uji");
  var outs=capKeys.map(function(c){return parseFloat(cap[c[0]].out)}).filter(function(x){return isFinite(x)});
  if(!outs.length)setPill($("sOut"),"","Menunggu data");
  else if(outs.every(function(x){return x>=5})&&outs.length===3)setPill($("sOut"),"good","Tercapai");
  else if(outs.some(function(x){return x<5}))setPill($("sOut"),"bad","Ada bukaan < 5 V");
  else setPill($("sOut"),"warn",outs.length+" dari 3 bukaan");
}
function accErr(a){var mm=parseFloat(a.mm);if(a.ina===null||!isFinite(mm)||mm<=0)return null;return Math.abs(a.ina-mm)/mm*100}
function renderAcc(){
  acc.forEach(function(a,k){
    $("ai"+k).textContent=a.ina===null?"—":f(a.ina,3);
    var e=accErr(a);
    $("ae"+k).textContent=e===null?"—":e.toFixed(2)+"%";
    var s=$("as"+k); if(e===null)setPill(s,"","—"); else setPill(s,e<=5?"good":"bad",e<=5?"Tercapai":"Tidak");
  });renderSummary()
}
function renderCap(){
  capKeys.forEach(function(c){var r=cap[c[0]];
    $("c_v_"+c[0]).textContent=r.v===undefined?"—":f(r.v,2);
    $("c_i_"+c[0]).textContent=r.i===undefined?"—":f(r.i,1);
    $("c_p_"+c[0]).textContent=r.p===undefined?"—":f(r.p,1);
  });renderSummary()
}
function renderHyd(){
  var Q=parseFloat($("hq").value)/60000, h=parseFloat($("hh").value);
  var ph=(isFinite(Q)&&isFinite(h))?1000*9.81*Q*h*1000:null;
  $("hp").textContent=ph===null?"—":ph.toFixed(1)+" mW";
  $("he").textContent=lastSample?lastSample.p.toFixed(1)+" mW":"—";
  $("hn").textContent=(ph&&lastSample)?(lastSample.p/ph*100).toFixed(1)+" %":"—";
}

/* ---------- build static tables ---------- */
$("accBody").innerHTML=[0,1,2].map(function(k){
  return "<tr><td class='num'>"+(k+1)+"</td><td class='num' id='ai"+k+"'>—</td><td><button class='btn' type='button' data-acc='"+k+"'>Ambil</button></td>"+
  "<td><input id='am"+k+"' type='number' step='0.01' min='0' inputmode='decimal' aria-label='Multimeter uji "+(k+1)+" (V)'></td>"+
  "<td class='num' id='ae"+k+"'>—</td><td><span id='as"+k+"' class='pill'>—</span></td></tr>"}).join("");
$("capBody").innerHTML=capKeys.map(function(c){var key=c[0];
  return "<tr><td>"+c[1]+"</td><td class='num' id='c_v_"+key+"'>—</td><td class='num' id='c_i_"+key+"'>—</td><td class='num' id='c_p_"+key+"'>—</td>"+
  "<td><input id='c_nl_"+key+"' type='number' step='0.01' min='0' inputmode='decimal' aria-label='V_gen tanpa beban "+c[1]+"'></td>"+
  "<td><input id='c_out_"+key+"' type='number' step='0.01' min='0' inputmode='decimal' aria-label='V_out Step-Up "+c[1]+"'></td>"+
  "<td><button class='btn' type='button' data-cap='"+key+"'>Catat</button></td></tr>"}).join("");

/* ---------- events ---------- */
function setMode(m){
  mode=m; $("mSim").setAttribute("aria-pressed",m==="sim"); $("mLive").setAttribute("aria-pressed",m==="live");
  $("liveBar").hidden=m!=="live";
  $("httpsNote").hidden=!(m==="live"&&location.protocol==="https:");
  $("valve").disabled=(m==="live"); $("drop").disabled=(m==="live");
  document.querySelectorAll("[data-pre]").forEach(function(b){b.disabled=(m==="live")});
  $("valveNote").textContent=m==="sim"?"Kontrol ini menggerakkan data simulasi. Pada mode ESP32, putar katup pada alat.":"Mode ESP32: putar katup pada alat. Catat bukaan di tabel kinerja.";
  samples=[];stamps=[];lastSample=null;fails=0;connected=false;max={v:0,i:0,p:0};energy=0;
  render();
}
$("mSim").onclick=function(){setMode("sim")};
$("mLive").onclick=function(){setMode("live")};
$("base").addEventListener("change",save);
$("valve").addEventListener("input",function(){valve=+this.value;$("vOut").textContent=valve;$("fValve").textContent=valve+"%"});
document.querySelectorAll("[data-pre]").forEach(function(b){b.onclick=function(){valve=+b.dataset.pre;$("valve").value=valve;$("vOut").textContent=valve}});
document.querySelectorAll("[data-m]").forEach(function(b){b.onclick=function(){
  metric=b.dataset.m;document.querySelectorAll("[data-m]").forEach(function(x){x.setAttribute("aria-pressed",x===b)});renderChart()}});
var svg=$("chart");
svg.addEventListener("pointermove",function(e){
  var r=svg.getBoundingClientRect(), x=(e.clientX-r.left)/r.width*640, len=samples.length;
  var ix=Math.round((x-46)/582*(N-1))-(N-len); hover=(ix>=0&&ix<len)?ix:null; renderChart()});
svg.addEventListener("pointerleave",function(){hover=null;renderChart()});

$("runBtn").onclick=function(){
  if(run.on){run.on=false;this.textContent="Mulai uji 10 menit";renderRun();renderSummary();return}
  run={on:true,start:Date.now(),logs:[],broken:false,done:false};disc=0;
  this.textContent="Hentikan uji";
  if(lastSample)run.logs.push({t:0,v:lastSample.v,i:lastSample.i,p:lastSample.p});
  renderRun();renderSummary();
};
$("accBody").addEventListener("click",function(e){var k=e.target.getAttribute("data-acc");if(k===null||!lastSample)return;acc[+k].ina=lastSample.v;save();renderAcc()});
$("accBody").addEventListener("input",function(e){var id=e.target.id;if(id&&id.indexOf("am")===0){acc[+id.slice(2)].mm=e.target.value;save();renderAcc()}});
$("capBody").addEventListener("click",function(e){var key=e.target.getAttribute("data-cap");if(!key||!lastSample)return;
  var r=cap[key];r.v=lastSample.v;r.i=lastSample.i;r.p=lastSample.p;save();renderCap()});
$("capBody").addEventListener("input",function(e){var id=e.target.id||"";
  var m=id.match(/^c_(nl|out)_(\w+)$/);if(m){cap[m[2]][m[1]]=e.target.value;save();renderSummary()}});
$("hq").addEventListener("input",function(){save();renderHyd()});
$("hh").addEventListener("input",function(){save();renderHyd()});

$("copyBtn").onclick=function(){
  var L=["PLTA Monitor - ringkasan data","Waktu,"+new Date().toLocaleString("id-ID"),"Sumber,"+(mode==="sim"?"simulasi":"ESP32"),"",
    "Uji kalibrasi INA219","uji,INA219_V,multimeter_V,galat_persen"];
  acc.forEach(function(a,k){var e=accErr(a);L.push((k+1)+","+(a.ina===null?"":a.ina.toFixed(3))+","+(a.mm||"")+","+(e===null?"":e.toFixed(2)))});
  L.push("","Variasi bukaan katup","bukaan,V_V,I_mA,P_mW,Vgen_tanpa_beban_V,Vout_stepup_V");
  capKeys.forEach(function(c){var r=cap[c[0]];L.push([c[1],r.v===undefined?"":r.v.toFixed(3),r.i===undefined?"":r.i.toFixed(2),r.p===undefined?"":r.p.toFixed(2),r.nl||"",r.out||""].join(","))});
  L.push("","Uji kontinu 10 menit","waktu_menit,V_V,I_mA,P_mW");
  run.logs.forEach(function(l){L.push([l.t/60,l.v.toFixed(3),l.i.toFixed(2),l.p.toFixed(2)].join(","))});
  L.push("","Putus koneksi,"+disc);
  var text=L.join("\n"), msg=$("copyMsg"), ta=$("exp");
  function fallback(){ta.hidden=false;ta.value=text;ta.focus();ta.select();msg.textContent="Salin manual dengan Ctrl+C."}
  if(navigator.clipboard&&navigator.clipboard.writeText){
    navigator.clipboard.writeText(text).then(function(){msg.textContent="Tersalin. Tempel ke Excel atau laporan.";ta.hidden=true},fallback)
  }else fallback();
};

load();
function chkRender(){
  var boxes=document.querySelectorAll("[data-chk]"),n=0;
  boxes.forEach(function(b){b.checked=!!chk[b.dataset.chk];if(b.checked)n++});
  $("chkN").textContent=n;$("chkBar").style.width=(n/boxes.length*100)+"%";
}
document.querySelectorAll("[data-chk]").forEach(function(b){b.addEventListener("change",function(){chk[b.dataset.chk]=b.checked;save();chkRender()})});
document.querySelectorAll("[data-tab]").forEach(function(b){b.onclick=function(){
  document.querySelectorAll("[data-tab]").forEach(function(x){x.setAttribute("aria-pressed",x===b);$(x.dataset.tab).hidden=(x!==b)})}});
$("guideBtn").onclick=function(){$("panduan").scrollIntoView()};
$("resetStat").onclick=function(){max={v:0,i:0,p:0};energy=0;render()};
chkRender();
acc.forEach(function(a,k){$("am"+k).value=a.mm||""});
capKeys.forEach(function(c){$("c_nl_"+c[0]).value=cap[c[0]].nl||"";$("c_out_"+c[0]).value=cap[c[0]].out||""});
renderAcc();renderCap();
setMode(mode);
tick();
})();
</script>
</html>)rawliteral";

void handleRoot() { server.send_P(200, "text/html; charset=utf-8", INDEX_HTML); }

void handleData() {
  char buf[128];
  snprintf(buf, sizeof(buf), "{\"v\":%.3f,\"i\":%.2f,\"p\":%.2f,\"up\":%lu,\"rssi\":0}",
           busV, curmA, pmW, millis() / 1000);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", buf);
}

// Satu baris LCD 16 karakter: dipotong atau diisi spasi agar sisa tulisan lama terhapus
void lcdLine(uint8_t row, const char* s) {
  char b[17];
  snprintf(b, sizeof(b), "%-16.16s", s);
  lcd.setCursor(0, row);
  lcd.print(b);
}

// Tata letak sama dengan cermin LCD di halaman web
void lcdShow() {
  if (!inaOk) {
    lcdLine(0, "INA219 tidak ada");
    lcdLine(1, "(alamat 0x40)");
    return;
  }
  char l1[24], l2[24];
  snprintf(l1, sizeof(l1), "V:%.2fV I:%.0fmA", busV, curmA);
  snprintf(l2, sizeof(l2), "P:%.1fmW", pmW);
  lcdLine(0, l1);
  lcdLine(1, l2);
}

void lcdMsg(const char* a, const char* b) { lcdLine(0, a); lcdLine(1, b); }

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("=== PLTA Monitor ===");

  // 1) Wi-Fi Access Point lebih dulu (IP bawaan 192.168.4.1)
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.setTxPower(WIFI_POWER_15dBm);   // arus puncak lebih rendah, aman untuk catu baterai
  bool apOk = false;
  for (int k = 0; k < 3 && !apOk; k++) { apOk = WiFi.softAP(AP_SSID, AP_PASS); delay(300); }
  Serial.print("Access Point: "); Serial.println(apOk ? "AKTIF" : "GAGAL");
  Serial.print("SSID: "); Serial.println(AP_SSID);
  Serial.print("IP  : "); Serial.println(WiFi.softAPIP());

  if (MDNS.begin(HOST_NAME)) MDNS.addService("http", "tcp", 80);

  // 2) Web server
  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.begin();

  // 3) LCD dan INA219: kegagalan hanya dilaporkan, tidak menghentikan program
  Wire.begin(21, 22);
  Wire.beginTransmission(LCD_ADDR);
  lcdOk = (Wire.endTransmission() == 0);
  if (lcdOk) {
    lcd.init();
    lcd.backlight();
    lcdMsg("PLTA Monitor", "Memulai...");
  }
  Serial.println(lcdOk ? "LCD: OK" : "LCD: TIDAK TERDETEKSI (cek SDA/SCL, VCC 5 V, alamat 0x27/0x3F)");
  inaOk = ina.begin();
  if (inaOk) ina.setCalibration_32V_1A();   // kalibrasi 32 V / 1 A, shunt 0,1 ohm
  Serial.println(inaOk ? "INA219: OK" : "INA219: TIDAK TERDETEKSI (cek SDA/SCL, alamat 0x40)");

  if (lcdOk) {
    char ssid16[17];
    snprintf(ssid16, sizeof(ssid16), "%.16s", AP_SSID);
    lcdMsg(ssid16, WiFi.softAPIP().toString().c_str());
    delay(3000);
  }
}

void loop() {
  server.handleClient();

  if (!inaOk && millis() - lastRetry >= 5000) {   // coba lagi bila INA219 belum terbaca
    lastRetry = millis();
    inaOk = ina.begin();
    if (inaOk) ina.setCalibration_32V_1A();
  }

  if (millis() - lastRead >= 500) {          // LCD dan data diperbarui 2x per detik
    lastRead = millis();
    if (inaOk) {
      busV  = ina.getBusVoltage_V();
      curmA = ina.getCurrent_mA(); if (curmA < 0) curmA = 0;
      pmW   = busV * curmA;                  // mW = V x mA
    }
    if (lcdOk) lcdShow();
  }
}