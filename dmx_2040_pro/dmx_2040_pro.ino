/*
  ESP32 DMX Console kiểu Tiger Touch 2 - giao diện web
  - Tầng Playback: 6 playback (fader + GO + FLASH) + MAIN A/B chuyển mượt, HTP/LTP, Fader TỔNG + fader NHÁY (chớp tổng)
  - Nút GỌI ĐÈN (Locate) tất cả / từng nhóm, nút DỪNG PRESET (đứng im), chạm fader kênh thì giữ 5s rồi tự trượt về preset
  - Fader luôn chuyển động mượt khi gọi preset / chạy hiệu ứng
  - Vòng tròn màu chọn nhanh, 31 hiệu ứng kiểu WLED (9 hiệu ứng theo nhạc), 16 palette, tốc độ/cường độ/độ sáng/3 màu
  - Mic I2S INMP441 (6 chân) + FFT 16 dải + dò beat/BPM; chỉnh riêng BASS / TREBLE: nháy sáng hoặc đổi màu theo màu bạn chọn
  - Patch 8 nhóm đèn tự khai báo kênh (Dim/R/G/B/W/Strobe/Pan/Tilt/giá trị cố định)
  - 100 preset (có sẵn ~60 preset mẫu), Playlist (ngẫu nhiên), RDM tự động/thủ công, 8 nút GPIO tùy gán

  Thư viện: ESPAsyncWebServer + AsyncTCP (me-no-dev). Board: ESP32 hoặc ESP32-S3, partition mặc định.

  DMX (MAX485):  DI <- GPIO17 | RO -> GPIO16 | DE+RE (nối chung) <- GPIO4 | VCC 5V | GND chung
                 A -> XLR3 (Data+) | B -> XLR2 (Data-) | GND -> XLR1
  Mic INMP441 (6 chân):  VDD -> 3V3 | GND -> GND | L/R -> GND | SCK -> GPIO18 | WS -> GPIO19 | SD -> GPIO23
  Nút bấm: nối GPIO xuống GND (mặc định GPIO32, 33, 25, 26 = DJ, Rọi, Bolero, Nhảy)
  WiFi: "DMX-2040-PRO" / "12345678"  ->  http://192.168.4.1
*/
#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <Preferences.h>
#include <LittleFS.h>
#include "driver/gpio.h"
#include "driver/i2s.h"

#ifndef CONFIG_IDF_TARGET_ESP32S3
#define CONFIG_IDF_TARGET_ESP32S3 0
#endif

#if CONFIG_IDF_TARGET_ESP32S3
#define DMX_TX 17
#define DMX_RX 16
#define DMX_DE 4
#else
#define DMX_TX 17
#define DMX_RX 16
#define DMX_DE 4
#endif
#define NPRESET 100
#define MAXDEV 32
#define NBTN 8
#define NGRP 8
#define NPB 8        // 0..5 = playback, 6/7 = MAIN A/B
#define MAXPIX 128
#define FAC_VER 4

const char* AP_SSID = "DMX-2040-PRO";
const char* AP_PASS = "12345678";

// ======================= GIAO DIỆN WEB =======================
const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DMX 2040 Pro</title><style>
[hidden]{display:none!important}
body{margin:0;background:#111;color:#eee;font-family:sans-serif;user-select:none;touch-action:manipulation}
header,.row{display:flex;flex-wrap:wrap;gap:8px;padding:8px;align-items:center}
header{background:#222}
button{background:#333;color:#eee;border:1px solid #555;border-radius:6px;padding:8px 10px;font-size:14px;transition:background .25s,border-color .25s,transform .1s,box-shadow .25s}
button:active{transform:scale(.95)}
button.on{background:#0a7;border-color:#0fa;box-shadow:0 0 10px #0fa6}button.red.on{background:#c22;box-shadow:0 0 10px #f44a}
button.sy.on{background:#a0c;border-color:#e6f;box-shadow:0 0 10px #e6fa}button.loc.on{background:#e80;border-color:#fc4;box-shadow:0 0 12px #fc4a}
input,select{background:#222;color:#eee;border:1px solid #555;border-radius:4px;padding:5px}
input[type=color]{padding:0;width:38px;height:38px;border-radius:50%;border:2px solid #fff6;background:none}
label{font-size:13px}
#toast{position:fixed;top:8px;left:50%;transform:translateX(-50%);background:#a30;padding:8px 14px;border-radius:8px;z-index:9}
#vuw{display:inline-block;width:80px;height:10px;background:#333;vertical-align:middle}
#vu{display:block;height:100%;width:0;background:#0f8;transition:width .08s}
#bank{display:flex;flex-wrap:wrap;gap:6px;padding:8px;background:#181818;border-bottom:1px solid #333}
.bk{display:flex;flex-direction:column;align-items:center;gap:4px;width:76px}
.bk button,.bk select{width:100%;font-size:12px;padding:6px 2px}.bk .nm{height:34px;overflow:hidden}
.vf{writing-mode:vertical-lr;direction:rtl;height:150px;width:30px;padding:0}
.bk span{font-size:11px;color:#8cf}
#dots{display:flex;flex-wrap:wrap;gap:6px;padding:8px;align-items:center}
.dot{width:34px;height:34px;border-radius:50%;border:2px solid #fff6;padding:0}.dot:active{transform:scale(.8)}
#quick{display:grid;grid-template-columns:repeat(4,1fr);gap:6px;padding:8px}
#tabs{display:flex;flex-wrap:wrap;gap:4px;padding:0 8px}
#faders{display:flex;flex-wrap:wrap;justify-content:center;gap:4px;padding:8px}
.f{display:flex;flex-direction:column;align-items:center;width:44px}
.f input{writing-mode:vertical-lr;direction:rtl;height:220px;width:30px;padding:0}
.f input.hold{outline:2px solid #fa0;border-radius:6px}
.f span{font-size:12px;color:#8cf}.f b{font-size:11px}
#pages{display:flex;flex-wrap:wrap;gap:4px;padding:4px 8px}
#pl{display:grid;grid-template-columns:repeat(auto-fill,minmax(220px,1fr));gap:6px;padding:8px}
.card{background:#1c1c1c;border:1px solid #fa0;border-radius:8px;padding:8px}
table{border-collapse:collapse;margin:8px;font-size:12px}td,th{border:1px solid #444;padding:3px 5px}
.pt input{width:44px}.pt select{max-width:150px}.sc{overflow-x:auto}
#dv tr{cursor:pointer}pre{margin:8px;background:#000;color:#9f9;padding:8px;height:150px;overflow:auto;font-size:12px}
.n{font-size:12px;color:#999;padding:0 8px}
#spec{display:flex;align-items:flex-end;gap:3px;height:100px;padding:8px;margin:8px;background:#000}
#spec div{flex:1;background:#0c8;min-height:2px;transition:height .08s}
.mt{display:inline-block;width:120px;height:10px;background:#333;vertical-align:middle}.mt i{display:block;height:100%;width:0;transition:width .08s}
</style></head><body>
<div id="toast" hidden></div>
<header><b>DMX 2040 PRO</b>
<button id="bo" class="red" onclick="send('b,'+(bl?0:1))">BLACKOUT</button>
<button id="locb" class="loc" onclick="send('J,'+(loc?0:255))">GỌI ĐÈN</button>
<button id="syb" class="sy" onclick="send('y,'+(gsy?0:1))">♪ ĐỒNG BỘ NHẠC</button>
<button onclick="send('h')">■ DỪNG PRESET</button>
<span id="vuw"><span id="vu"></span></span> <b id="bpm">—</b>
<label>Fade(s) <input id="fd" type="number" step="0.1" min="0" value="1" style="width:60px" onchange="send('f,'+Math.round(this.value*1000))"></label>
<label>PL(s) <input id="cr" type="number" step="0.5" min="0.5" value="8" style="width:60px" onchange="plc()"></label>
<label><input type="checkbox" id="shf" onchange="plc()"> Ngẫu nhiên</label>
<button id="chb" onclick="send('k,'+(co?0:1))">PLAYLIST</button>
<button onclick="if(confirm('Tắt hết và đưa về 0?'))send('z')">CLEAR</button></header>
<div id="bank"></div>
<div id="dots"></div>
<div id="quick"></div>
<div id="tabs"><button onclick="tab('f')">Fader</button><button onclick="tab('e')">Hiệu ứng</button><button onclick="tab('p')">Preset</button><button onclick="tab('a')">Âm thanh</button><button onclick="tab('g')">Patch</button><button onclick="tab('r')">RDM</button><button onclick="tab('h')">GPIO</button></div>
<section id="t_f"><div id="pages"></div><div id="faders"></div>
<p class="n">Chạm vào fader kênh khi preset đang chạy: fader đứng yên ở vị trí bạn kéo khoảng 5 giây (viền cam) rồi tự trượt về theo preset. Bấm "DỪNG PRESET" để mọi thứ đứng im.</p></section>
<section id="t_e" hidden>
<div class="row"><label>Đang sửa <select id="sls" onchange="send('B,'+this.value+',5,0')"><option value="6">MAIN</option><option value="0">PB1</option><option value="1">PB2</option><option value="2">PB3</option><option value="3">PB4</option><option value="4">PB5</option><option value="5">PB6</option></select></label>
<label>Hiệu ứng <select id="fxs" onchange="scin()"></select></label>
<label>Palette <select id="pls" onchange="scin()"></select></label></div>
<div class="row"><label>Tốc độ <input id="sps" type="range" min="0" max="255" oninput="scin()"></label><b id="bpmv"></b>
<label>Cường độ <input id="ins" type="range" min="0" max="255" oninput="scin()"></label>
<label>Độ sáng <input id="brs" type="range" min="0" max="255" oninput="scin()"></label></div>
<div class="row">Màu 1 <input type="color" id="cc0" oninput="scin()"> Màu 2 <input type="color" id="cc1" oninput="scin()"> Màu 3 <input type="color" id="cc2" oninput="scin()"></div>
<div class="row"><label><input type="checkbox" id="rv" onchange="scin()"> Đảo chiều</label>
<label><input type="checkbox" id="mr" onchange="scin()"> Đối xứng</label>
<label><input type="checkbox" id="sy" onchange="scin()"> Đồng bộ nhạc</label>
<label>Di chuyển (moving head) <select id="mv" onchange="scin()"><option value="0">Tắt</option><option value="1">Quét</option><option value="2">Tròn</option><option value="3">Quạt</option><option value="4">Ngẫu nhiên</option></select></label>
<label>Biên độ <input id="ma" type="range" min="10" max="127" oninput="scin()"></label></div>
<div class="row">Nhóm đèn chạy hiệu ứng: <span id="gmw"></span></div>
<div class="row"><button onclick="rnew()">+ Lưu thành preset</button></div>
<p class="n">Tốc độ = BPM nội bộ (10-240) khi không có nhạc. Bật "Đồng bộ nhạc" thì nhịp lấy từ mic; hiệu ứng ♪ luôn dùng mic. Mất tiếng thì tự chạy nhịp nội bộ. Chọn PB1..PB6 để sửa riêng từng playback.</p></section>
<section id="t_p" hidden>
<div class="row"><button onclick="rnew()">+ Lưu preset mới</button><input id="q" placeholder="Tìm preset..." oninput="rp()">
<button onclick="send('u')">Khôi phục preset mẫu</button><button onclick="if(confirm('Xóa TẤT CẢ preset?'))send('D')">Xóa tất cả</button><span id="pc"></span></div>
<div id="pl"></div>
<p class="n">"Gọi" = chạy preset ở MAIN (chuyển mượt). Gán preset vào PB1..PB6 bằng ô chọn dưới mỗi playback. Ô "PL" = đưa vào Playlist. Preset lưu cả hiệu ứng, palette, màu, tốc độ, cờ đồng bộ nhạc.</p></section>
<section id="t_a" hidden>
<div class="row"><label>Độ nhạy mic (tổng) <input id="sn" type="range" min="1" max="100" value="50" oninput="aud(0)" onchange="aud(1)"></label>
<label><input type="checkbox" id="agc" onchange="aud(1)"> Tự chỉnh mức (AGC)</label><b id="ast">—</b></div>
<div id="spec"></div>
<div class="row"><b>BASS</b> <span class="mt"><i id="bbar" style="background:#f55"></i></span>
<label>Độ nhạy <input id="bg" type="range" min="1" max="100" oninput="s2in(0)" onchange="s2in(1)"></label>
<label>Hiệu ứng <select id="bm" onchange="s2in(1)"><option value="0">Tắt</option><option value="1">Nháy sáng</option><option value="2">Đổi màu</option><option value="3">Nháy + đổi màu</option></select></label>
Màu bass <span id="bdots" class="row" style="padding:0"></span></div>
<div class="row"><b>TREBLE</b> <span class="mt"><i id="tbar" style="background:#5af"></i></span>
<label>Độ nhạy <input id="tg" type="range" min="1" max="100" oninput="s2in(0)" onchange="s2in(1)"></label>
<label>Hiệu ứng <select id="tm" onchange="s2in(1)"><option value="0">Tắt</option><option value="1">Nháy sáng</option><option value="2">Đổi màu</option><option value="3">Nháy + đổi màu</option></select></label>
Màu treble <span id="tdots" class="row" style="padding:0"></span></div>
<div class="row"><label>Nháy mau ↔ chậm <input id="fs" type="range" min="1" max="100" oninput="s2in(0)" onchange="s2in(1)"></label>
<label>Độ tối nền khi nháy <input id="fl" type="range" min="0" max="100" oninput="s2in(0)" onchange="s2in(1)"></label>
<label>Mức pha màu <input id="ca" type="range" min="0" max="100" oninput="s2in(0)" onchange="s2in(1)"></label></div>
<p class="n">Lớp "theo nhạc" chạy đè lên MỌI preset/hiệu ứng. Bass = tiếng trống (dưới ~260Hz), treble = tiếng cao (trên ~1.7kHz). "Nháy sáng": đèn tối đi rồi bật sáng theo nhịp; "Đổi màu": đèn nhuộm sang màu bạn chọn theo cường độ bass/treble. Nháy mau = tăng thanh trượt. Mic INMP441: VDD→3V3, GND, L/R→GND, SCK→GPIO18, WS→GPIO19, SD→GPIO23.</p></section>
<section id="t_g" hidden>
<div class="row"><button onclick="gsave()">Lưu patch</button><span id="gtot"></span></div>
<div class="sc"><table class="pt" id="gtb"></table></div>
<p class="n">Mỗi nhóm = các đèn giống nhau nối tiếp địa chỉ. Chọn "mẫu" để điền sẵn kênh, hoặc tự nhập vị trí kênh trong đèn (1 = kênh đầu, 0 = không dùng). Số đèn = 0 là xóa nhóm. Đèn chỉ có dimmer (đèn trắng) vẫn chạy hiệu ứng theo độ sáng. Strobe tắt/bật = giá trị DMX kênh strobe lúc không chớp / chớp. F1..F3 = kênh giữ giá trị cố định (macro, tốc độ...). Fader TỔNG chỉ tác động kênh sáng, không làm hỏng Pan/Tilt. Nút "Gọi" ở dưới fader: đưa nhóm đèn về sáng trắng + Pan/Tilt giữa để tìm đèn.</p></section>
<section id="t_r" hidden>
<div class="row"><button onclick="rx(1)">AUTO: Dò thiết bị</button><button onclick="rx(2)">AUTO: Đặt địa chỉ tuần tự</button><button onclick="rx(8)">Xóa danh sách</button></div>
<div class="row"><b>Thủ công</b> UID <input id="uid" placeholder="7FF0:12345678" size="16">
<button onclick="rx(3)">Đọc / Thêm</button><button onclick="rx(4,1)">Identify ON</button><button onclick="rx(4,0)">Identify OFF</button></div>
<div class="row">Địa chỉ <input id="ad" type="number" min="1" max="512" value="1" style="width:70px"><button onclick="rx(5,$('ad').value)">Đặt</button>
Nhãn <input id="lb" maxlength="30"><button onclick="rx(6,0,$('lb').value)">Đặt</button>
Personality <input id="pe" type="number" min="1" value="1" style="width:55px"><button onclick="rx(7,$('pe').value)">Đặt</button></div>
<table><thead><tr><th>UID</th><th>Địa chỉ</th><th>Footprint</th><th>Personality</th><th>Nhãn</th></tr></thead><tbody id="dv"></tbody></table>
<p class="n">Bấm vào một dòng để điền UID cho phần thủ công.</p><pre id="lg"></pre></section>
<section id="t_h" hidden>
<table id="gpt"></table>
<div class="row"><button onclick="gsv()">Lưu cấu hình GPIO</button></div>
<p class="n">Mic INMP441: SCK và WS chọn chân xuất được, SD chọn chân bất kỳ trong danh sách; đặt "—" để tắt mic. Nút bấm nối chân xuống GND; chân 34/35/36/39 không có điện trở kéo lên nội bộ nên cần thêm 10k lên 3V3. Chân 4, 16, 17 dành cho DMX nên không có trong danh sách.</p></section>
<script>
const N=512,PER=24,NP=100,QN=['DJ','ĐÈN RỌI','BOLERO','NHẢY'];
const EF={0:'Tắt (fader tay)',1:'Solid',2:'Blink',3:'Breathe',4:'Colorloop',5:'Rainbow',6:'Chase',7:'Scan',8:'Dual Scan',9:'Theater',10:'Twinkle',11:'Fire',12:'Strobe (strobe cứng)',13:'Police',14:'Wipe',15:'Gradient',16:'Running',17:'Fireworks',18:'Meteor',19:'Lightning',20:'Fade',21:'Random Colors',22:'Sparkle',30:'♪ GEQ Spectrum',31:'♪ VU Meter',32:'♪ Volume Pulse',33:'♪ Beat Pulse',34:'♪ Bass-Mid-High',35:'♪ Freqmap',36:'♪ Beat Chase',37:'♪ Bass Flash',38:'♪ Rain'};
const PALN=['Màu 1-2-3','Cầu vồng','Party','Đại dương','Lava','Rừng','Hoàng hôn','Lửa','Băng','Neon','Pastel','Ấm (Bolero)','Cưới','Police','Tết','Disco'];
const POUT=[13,14,18,19,21,22,23,25,26,27,32,33,5,7,8,9,10,11,12,15,38,39,40,41,42],PIN=[13,14,18,19,21,22,23,25,26,27,32,33,34,35,36,39,5,7,8,9,10,11,12,15,38,39,40,41,42];
const ACT=['— Không dùng —','Chế độ nhanh','Gọi preset (MAIN)','Blackout','Đồng bộ nhạc (bật/tắt)','Dừng preset (đứng im)','Playlist (bật/tắt)','Flash tất cả (giữ nút)','Gọi đèn (bật/tắt)'];
const COLS=['#ff0000','#ff5a00','#ffc800','#a0ff00','#00ff00','#00ff9c','#00ffff','#0080ff','#0000ff','#8c00ff','#ff28a0','#ff00ff','#ffebc8','#c8dcff','#ffffff','#000000'];
const GF=['start','count','fp','dim','r','g','b','w','st','pan','tilt','stOff','stOn','f1','v1','f2','v2','f3','v3'];
const GH=['Địa chỉ đầu','Số đèn','Kênh/đèn','Dim','R','G','B','W','Strobe','Pan','Tilt','Str tắt','Str bật','F1 kênh','F1 giá trị','F2 kênh','F2 giá trị','F3 kênh','F3 giá trị'];
const PROF=[['RGB 3 kênh',3,0,1,2,3,0,0,0,0,0,200,0,0,0,0,0,0],['RGBW 4 kênh',4,0,1,2,3,4,0,0,0,0,200,0,0,0,0,0,0],
['Dimmer + RGB 4 kênh',4,1,2,3,4,0,0,0,0,0,200,0,0,0,0,0,0],['Dimmer + RGBW 5 kênh',5,1,2,3,4,5,0,0,0,0,200,0,0,0,0,0,0],
['PAR 5 kênh (D,R,G,B,Strobe)',5,1,2,3,4,0,5,0,0,0,200,0,0,0,0,0,0],['PAR 7 kênh (D,R,G,B,Strobe,Mode,Speed)',7,1,2,3,4,0,5,0,0,0,200,6,0,7,0,0,0],
['PAR 8 kênh (D,R,G,B,W,Strobe,Mode,Speed)',8,1,2,3,4,5,6,0,0,0,200,7,0,8,0,0,0],['Đèn trắng / dimmer 1 kênh',1,1,0,0,0,0,0,0,0,0,200,0,0,0,0,0,0],
['Strobe 2 kênh (Dimmer, Tốc độ)',2,1,0,0,0,0,2,0,0,0,200,0,0,0,0,0,0],['Đầu di động cơ bản (Pan,Tilt,Dimmer)',3,3,0,0,0,0,0,1,2,0,200,0,0,0,0,0,0]];
let page=0,v=new Array(N).fill(0),disp=new Array(N).fill(0),heldAt=new Array(N).fill(0),drag=-1,pdrag=-1;
let co=false,bl=false,gsy=0,loc=0,ws,pr=[],qa=[255,255,255,255],aq=-1,devs=[],lastB=0,tt,_t,sel=6,mainL=6;
let pb=[],pbd=[];for(let i=0;i<8;i++){pb.push({pre:-1,tgt:0,cur:0,fl:0});pbd.push(0)}
let gc={sck:18,ws:19,sd:23,b:[]},gg=[],sc={fx:0,pal:1,speed:128,inten:128,bri:255,opts:0,sync:0,move:0,mamp:100,gmask:255,c:[255,0,0,0,0,255,255,255,255]};
let s2={bg:50,tg:50,bm:1,tm:2,fs:50,fl:25,ca:80,bc:[255,0,0],tc:[0,120,255]};
for(let i=0;i<8;i++)gg.push([1,0,1,0,0,0,0,0,0,0,0,0,200,0,0,0,0,0,0]);
const $=i=>document.getElementById(i);
const esc=s=>String(s).replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
const cn=s=>s.replace(/[,;:|]/g,' ').trim().slice(0,24);
const hex=a=>'#'+a.map(x=>(+x).toString(16).padStart(2,'0')).join('');
const rgb=h=>[1,3,5].map(i=>parseInt(h.substr(i,2),16));
function rst(){pr=[];for(let i=0;i<NP;i++)pr.push({ok:0,fx:0,sync:0,pl:0,name:''})}rst();
const lastTx={},ECHO={S:'s',M:'m',V:'v',T:'E',F:'f',c:'c',K:'r'};
function send(s){lastTx[s[0]]=Date.now();if(ws&&ws.readyState==1)ws.send(s)}
function toast(t){const d=$('toast');d.textContent=t;d.hidden=false;clearTimeout(tt);tt=setTimeout(()=>d.hidden=true,3500)}
function conn(){ws=new WebSocket('ws://'+location.host+'/ws');ws.onclose=()=>setTimeout(conn,1000);ws.onmessage=onm}
function onm(e){const p=e.data.split(',');
 if(ECHO[p[0]]&&Date.now()-(lastTx[ECHO[p[0]]]||0)<500)return;
 switch(p[0]){
 case 'A':for(let i=0;i<N;i++)v[i]=parseInt(p[1].substr(i*2,2),16);break;
 case 'c':v[p[1]-1]=+p[2];break;
 case 'M':$('gmf').value=p[1];$('gmt').textContent=Math.round(p[1]/2.55)+'%';break;
 case 'V':$('nyf').value=p[1];$('nyt').textContent=+p[1]?(1+p[1]/255*24).toFixed(1)+'Hz':'Tắt';break;
 case 'B':bl=p[1]==1;$('bo').classList.toggle('on',bl);break;
 case 'Y':gsy=+p[1];$('syb').classList.toggle('on',!!gsy);break;
 case 'J':loc=+p[1];$('locb').classList.toggle('on',loc==255);locg();break;
 case 'K':co=p[1]==1;$('chb').classList.toggle('on',co);$('cr').value=p[2]/1000;$('shf').checked=p[3]==1;break;
 case 'F':$('fd').value=p[1]/1000;break;
 case 'W':sel=+p[1];mainL=+p[2];for(let i=0;i<8;i++){const a=(p[3+i]||'-1:0:0:0').split(':').map(Number);pb[i]={pre:a[0],tgt:a[1],cur:a[2],fl:a[3]}}pbui();break;
 case 'S':sel=+p[1];sc={fx:+p[2],pal:+p[3],speed:+p[4],inten:+p[5],bri:+p[6],opts:+p[7],sync:+p[8],move:+p[9],mamp:+p[10],gmask:+p[11],c:p.slice(12,21).map(Number)};scui();break;
 case 'T':s2={bg:+p[1],tg:+p[2],bm:+p[3],tm:+p[4],fs:+p[5],fl:+p[6],ca:+p[7],bc:p.slice(8,11).map(Number),tc:p.slice(11,14).map(Number)};s2ui();break;
 case 'G':p.slice(1).join(',').split(';').forEach((s,i)=>{if(i<8)gg[i]=s.split(':').map(Number)});gtb();locg();break;
 case 'I':gc.sck=+p[1];gc.ws=+p[2];gc.sd=+p[3];$('sn').value=p[4];$('agc').checked=p[5]==1;gc.b=[];
  for(let i=0;i<8;i++)gc.b.push({pin:+p[6+3*i],act:+p[7+3*i],arg:+p[8+3*i]});gpr();break;
 case 'L':$('vu').style.width=p[1]+'%';$('bpm').textContent=+p[2]?p[2]+' BPM':'—';
  $('ast').textContent=(+p[4]?'Có tiếng':'Không có tín hiệu')+' | '+$('bpm').textContent;
  for(let k=0;k<16;k++){const b=$('spec').children[k];if(b)b.style.height=Math.max(2,+p[5+k])+'%'}
  $('bbar').style.width=p[21]+'%';$('tbar').style.width=p[22]+'%';
  if(+p[3]!=lastB){lastB=+p[3];$('bpm').style.color='#ff0';setTimeout(()=>$('bpm').style.color='',90)}break;
 case 'N':toast(p.slice(1).join(','));break;
 case 'PL':rst();p.slice(1).join(',').split(';').forEach(s=>{if(!s)return;const a=s.split(':');
  pr[+a[0]]={ok:1,fx:+a[1],sync:+a[2],pl:+a[3],name:a.slice(4).join(':')}});rp();break;
 case 'P':pr[+p[1]]={ok:+p[2],fx:+p[3],sync:+p[4],pl:+p[5],name:p.slice(6).join(',')};rp();break;
 case 'Q':qa=p.slice(1).map(Number);qk();break;
 case 'E':aq=+p[1];qk();break;
 case 'R':lg(p.slice(1).join(','));break;
 case 'DC':devs=[];rd();break;
 case 'D':devs.push({uid:p[1],addr:+p[2],fp:+p[3],model:+p[4],pers:p[5],label:p.slice(6).join(',')});rd();break;
 }}
// ---- bank (playback) ----
function bank(){let h=`<div class="bk"><b>TỔNG</b><input type="range" id="gmf" class="vf" min="0" max="255" value="255" oninput="send('m,'+this.value);$('gmt').textContent=Math.round(this.value/2.55)+'%'"><span id="gmt">100%</span></div>
<div class="bk"><b>NHÁY</b><input type="range" id="nyf" class="vf" min="0" max="255" value="0" oninput="send('v,'+this.value);$('nyt').textContent=+this.value?(1+this.value/255*24).toFixed(1)+'Hz':'Tắt'"><span id="nyt">Tắt</span></div>`;
 for(let i=0;i<6;i++)h+=`<div class="bk"><button class="nm" id="pn${i}" onclick="send('B,${i},5,0')">PB${i+1}</button>
 <input type="range" class="vf" id="pf${i}" min="0" max="255" value="0"><span id="pt${i}">0%</span>
 <button onclick="send('B,${i},1,0')">GO</button><button id="pfl${i}">FLASH</button>
 <select id="ps${i}" onchange="send('B,${i},4,'+this.value)"></select></div>`;
 h+=`<div class="bk" style="width:96px"><b>GỌI NHÓM</b><div id="locg" style="display:flex;flex-wrap:wrap;gap:3px"></div></div>`;
 $('bank').innerHTML=h;
 for(let i=0;i<6;i++){const r=$('pf'+i);
  r.addEventListener('pointerdown',()=>{pdrag=i});
  r.oninput=()=>{pdrag=i;pbd[i]=+r.value;send('B,'+i+',0,'+r.value)};
  const f=$('pfl'+i);f.addEventListener('pointerdown',()=>{send('B,'+i+',2,0')});
  ['pointerup','pointerleave','pointercancel'].forEach(e=>f.addEventListener(e,()=>send('B,'+i+',3,0')))}}
function pbui(){for(let i=0;i<6;i++){const n=$('pn'+i);if(!n)continue;const p=pb[i].pre>=0?pr[pb[i].pre]:null;
  n.textContent=p&&p.ok?p.name:'PB'+(i+1);n.classList.toggle('on',sel==i);
  $('pfl'+i).classList.toggle('on',!!pb[i].fl)}
 $('sls').value=sel>=6?6:sel}
function pbs(){for(let i=0;i<6;i++){const s=$('ps'+i);if(!s||document.activeElement==s)continue;
  let o='<option value="255">— trống —</option>';pr.forEach((p,j)=>{if(p.ok)o+=`<option value="${j}">${esc(p.name)}</option>`});
  s.innerHTML=o;s.value=pb[i].pre>=0?pb[i].pre:255}}
function locg(){const d=$('locg');if(!d)return;d.innerHTML='';
 gg.forEach((g,i)=>{if(!(g[1]>0))return;const b=document.createElement('button');b.textContent='N'+(i+1);
  b.className=(loc>>i&1)?'loc on':'loc';b.style.width='38px';b.onclick=()=>send('J,'+(loc^(1<<i)));d.appendChild(b)})}
function dots(){const d=$('dots');d.innerHTML='<b>MÀU:</b>';
 COLS.forEach(c=>{const b=document.createElement('button');b.className='dot';b.style.background=c;b.title=c;
  b.onclick=()=>send('C,'+rgb(c).join(',')+','+($('keepfx').checked?1:0));d.appendChild(b)});
 d.insertAdjacentHTML('beforeend','<label><input type="checkbox" id="keepfx"> giữ hiệu ứng</label>')}
function sdots(id,who){const d=$(id);d.innerHTML='';
 COLS.forEach(c=>{const b=document.createElement('button');b.className='dot';b.style.background=c;
  b.onclick=()=>{s2[who]=rgb(c);s2ui();s2send(1)};d.appendChild(b)})}
// ---- faders kênh (mượt) ----
function draw(){const f=$('faders');f.innerHTML='';
 for(let i=page*PER;i<Math.min(N,page*PER+PER);i++){
  const d=document.createElement('div');d.className='f';
  d.innerHTML=`<b>${i+1}</b><input id="r${i}" type="range" min="0" max="255" value="${Math.round(disp[i])}"><span id="v${i}">${Math.round(disp[i])}</span>`;
  f.appendChild(d);const r=d.querySelector('input');
  r.addEventListener('pointerdown',()=>{drag=i;heldAt[i]=Date.now()+5000;send('c,'+(i+1)+','+Math.round(disp[i]))});
  r.oninput=()=>{drag=i;v[i]=disp[i]=+r.value;heldAt[i]=Date.now()+5000;$('v'+i).textContent=r.value;send('c,'+(i+1)+','+r.value)}}
 const pg=$('pages');pg.innerHTML='';
 for(let p=0;p<Math.ceil(N/PER);p++){const b=document.createElement('button');
  b.textContent=(p*PER+1)+'-'+Math.min(N,p*PER+PER);b.className=p==page?'on':'';
  b.onclick=()=>{page=p;draw()};pg.appendChild(b)}}
addEventListener('pointerup',()=>{drag=-1;pdrag=-1});addEventListener('pointercancel',()=>{drag=-1;pdrag=-1});
function anim(){const t=Date.now();
 for(let i=page*PER;i<Math.min(N,page*PER+PER);i++){const r=$('r'+i);if(!r)continue;
  if(drag!=i){const d=disp[i],g=v[i];disp[i]=Math.abs(g-d)>0.4?d+(g-d)*0.35:g;
   const k=Math.round(disp[i]);if(+r.value!=k){r.value=k;$('v'+i).textContent=k}}
  r.classList.toggle('hold',heldAt[i]>t)}
 for(let i=0;i<6;i++){const r=$('pf'+i);if(!r)continue;
  if(pdrag!=i){const d=pbd[i],g=pb[i].cur;pbd[i]=Math.abs(g-d)>0.6?d+(g-d)*0.3:g;r.value=Math.round(pbd[i])}
  $('pt'+i).textContent=Math.round(pbd[i]/2.55)+'%'}
 requestAnimationFrame(anim)}
// ---- quick / preset ----
function qk(){const q=$('quick');q.innerHTML='';
 for(let i=0;i<4;i++){const d=document.createElement('div');
  let o=`<option value="255">Mặc định (${QN[i]})</option>`;
  pr.forEach((p,j)=>{if(p.ok)o+=`<option value="${j}" ${qa[i]==j?'selected':''}>${esc(p.name)}</option>`});
  d.innerHTML=`<button class="${aq==i?'on':''}" style="width:100%;height:64px;font-size:16px" onclick="send('q,${i}')">${QN[i]}</button><select style="width:100%" onchange="send('a,${i},'+this.value)">${o}</select>`;
  q.appendChild(d)}}
function rp(){const g=$('pl');g.innerHTML='';const k=($('q').value||'').toLowerCase();let n=0;
 pr.forEach((p,i)=>{if(!p.ok)return;n++;if(k&&!p.name.toLowerCase().includes(k))return;
  const d=document.createElement('div');d.className='card';
  d.innerHTML=`<b>${esc(p.name)}</b> <small>${p.fx?'['+esc(EF[p.fx]||p.fx)+']':'[ảnh chụp]'}${p.sync?' ♪':''}</small><br>
  <button onclick="send('p,${i}')">Gọi</button> <button onclick="rov(${i})">Ghi đè</button> <button onclick="rrn(${i})">Tên</button> <button onclick="send('d,${i}')">Xóa</button>
  <label><input type="checkbox" ${p.pl?'checked':''} onchange="send('l,${i},'+(this.checked?1:0))"> PL</label>`;
  g.appendChild(d)});
 $('pc').textContent=n+'/'+NP+' preset';qk();pbs();pbui();gpr()}
function rnew(){const n=prompt('Tên preset mới','Preset mới');if(n===null)return;send('w,255,'+cn(n))}
function rov(i){if(confirm('Ghi đè "'+pr[i].name+'" bằng trạng thái hiện tại?'))send('w,'+i+','+cn(pr[i].name))}
function rrn(i){const n=prompt('Đổi tên',pr[i].name);if(n===null)return;send('n,'+i+','+cn(n))}
function plc(){send('r,'+Math.round($('cr').value*1000)+','+($('shf').checked?1:0))}
// ---- hiệu ứng ----
function scin(){sc.fx=+$('fxs').value;sc.pal=+$('pls').value;sc.speed=+$('sps').value;sc.inten=+$('ins').value;sc.bri=+$('brs').value;
 sc.opts=($('rv').checked?1:0)|($('mr').checked?2:0);sc.sync=$('sy').checked?1:0;sc.move=+$('mv').value;sc.mamp=+$('ma').value;
 let m=0;for(let i=0;i<8;i++)if($('gm'+i).checked)m|=1<<i;sc.gmask=m;
 sc.c=[].concat(rgb($('cc0').value),rgb($('cc1').value),rgb($('cc2').value));
 $('bpmv').textContent=Math.round(10+sc.speed*0.9)+' BPM';
 clearTimeout(_t);_t=setTimeout(()=>send('s,'+[sc.fx,sc.pal,sc.speed,sc.inten,sc.bri,sc.opts,sc.sync,sc.move,sc.mamp,sc.gmask].concat(sc.c).join(',')),40)}
function scui(){$('fxs').value=sc.fx;$('pls').value=sc.pal;$('sps').value=sc.speed;$('ins').value=sc.inten;$('brs').value=sc.bri;
 $('rv').checked=!!(sc.opts&1);$('mr').checked=!!(sc.opts&2);$('sy').checked=!!sc.sync;$('mv').value=sc.move;$('ma').value=sc.mamp;
 for(let i=0;i<8;i++)$('gm'+i).checked=!!(sc.gmask>>i&1);
 for(let i=0;i<3;i++)$('cc'+i).value=hex(sc.c.slice(i*3,i*3+3));
 $('bpmv').textContent=Math.round(10+sc.speed*0.9)+' BPM';$('sls').value=sel>=6?6:sel}
function initFx(){const g1=[],g2=[];
 Object.keys(EF).forEach(k=>{const o=`<option value="${k}">${EF[k]}</option>`;(k>=30?g2:g1).push(o)});
 $('fxs').innerHTML='<optgroup label="Hiệu ứng">'+g1.join('')+'</optgroup><optgroup label="Theo nhạc (mic)">'+g2.join('')+'</optgroup>';
 $('pls').innerHTML=PALN.map((n,i)=>`<option value="${i}">${n}</option>`).join('');
 let m='';for(let i=0;i<8;i++)m+=`<label><input type="checkbox" id="gm${i}" checked onchange="scin()">N${i+1}</label> `;$('gmw').innerHTML=m;
 let s='';for(let i=0;i<16;i++)s+='<div></div>';$('spec').innerHTML=s;scui()}
// ---- âm thanh / bass-treble ----
function aud(s){send('e,'+$('sn').value+','+($('agc').checked?1:0)+','+s)}
function s2send(save){send('E,'+[s2.bg,s2.tg,s2.bm,s2.tm,s2.fs,s2.fl,s2.ca].concat(s2.bc,s2.tc).join(',')+','+save)}
function s2in(save){s2.bg=+$('bg').value;s2.tg=+$('tg').value;s2.bm=+$('bm').value;s2.tm=+$('tm').value;s2.fs=+$('fs').value;s2.fl=+$('fl').value;s2.ca=+$('ca').value;s2send(save)}
function s2ui(){$('bg').value=s2.bg;$('tg').value=s2.tg;$('bm').value=s2.bm;$('tm').value=s2.tm;$('fs').value=s2.fs;$('fl').value=s2.fl;$('ca').value=s2.ca;
 $('bbar').style.background=hex(s2.bc);$('tbar').style.background=hex(s2.tc)}
// ---- patch ----
function gtb(){const t=$('gtb');if(t.contains(document.activeElement))return;
 let h='<tr><th>Nhóm</th><th>Mẫu đèn</th>'+GH.map(x=>`<th>${x}</th>`).join('')+'</tr>';
 for(let i=0;i<8;i++){h+=`<tr><td>${i+1}</td><td><select onchange="gprof(${i},this.value)"><option value="-1">— chọn mẫu —</option>${PROF.map((p,k)=>`<option value="${k}">${p[0]}</option>`).join('')}</select></td>`;
  for(let k=0;k<19;k++)h+=`<td><input type="number" id="gq${i}_${k}" value="${gg[i][k]||0}"></td>`;h+='</tr>'}
 t.innerHTML=h;let tot=0;gg.forEach(x=>tot+=x[1]||0);$('gtot').textContent='Tổng '+tot+' đèn (tối đa 128)'}
function gprof(i,k){k=+k;if(k<0)return;const P=PROF[k];for(let f=2;f<19;f++)$('gq'+i+'_'+f).value=P[f-1]}
function gsave(){for(let i=0;i<8;i++){const a=[];for(let k=0;k<19;k++)a.push($('gq'+i+'_'+k).value||0);send('g,'+i+','+a.join(','))}}
// ---- GPIO ----
function gpr(){const t=$('gpt');if(!t||t.contains(document.activeElement))return;
 const so=(l,cur)=>`<option value="-1">—</option>`+l.map(p=>`<option ${cur==p?'selected':''}>${p}</option>`).join('');
 let h=`<tr><td>Mic I2S: SCK</td><td><select id="gk">${so(POUT,gc.sck)}</select></td><td>WS</td><td><select id="gw">${so(POUT,gc.ws)}</select></td><td>SD</td><td><select id="gd">${so(PIN,gc.sd)}</select></td></tr>`;
 for(let i=0;i<8;i++){const b=gc.b[i]||{pin:-1,act:0,arg:0};
  h+=`<tr><td>Nút ${i+1}</td><td><select id="gp${i}">${so(PIN,b.pin)}</select></td>
  <td colspan="4"><select id="ga${i}" onchange="gar(${i})">${ACT.map((a,k)=>`<option value="${k}" ${b.act==k?'selected':''}>${a}</option>`).join('')}</select> <span id="gg${i}"></span></td></tr>`}
 t.innerHTML=h;for(let i=0;i<8;i++)gar(i,gc.b[i]?gc.b[i].arg:0)}
function gar(i,arg){const a=+$('ga'+i).value,s=$('gg'+i);if(arg===undefined)arg=0;
 if(a==1)s.innerHTML=`<select id="gr${i}">${QN.map((n,k)=>`<option value="${k}" ${arg==k?'selected':''}>${n}</option>`).join('')}</select>`;
 else if(a==2)s.innerHTML=`<select id="gr${i}">${pr.map((p,k)=>p.ok?`<option value="${k}" ${arg==k?'selected':''}>${esc(p.name)}</option>`:'').join('')}</select>`;
 else s.innerHTML=''}
function gsv(){const a=['o',$('gk').value,$('gw').value,$('gd').value];
 for(let i=0;i<8;i++)a.push($('gp'+i).value,$('ga'+i).value,$('gr'+i)?$('gr'+i).value:0);send(a.join(','))}
// ---- RDM ----
function rd(){const b=$('dv');b.innerHTML='';
 devs.forEach(d=>{const r=document.createElement('tr');
  r.innerHTML=`<td>${d.uid.slice(0,4)}:${d.uid.slice(4)}</td><td>${d.addr}</td><td>${d.fp}</td><td>${esc(d.pers)}</td><td>${esc(d.label)}</td>`;
  r.onclick=()=>{$('uid').value=d.uid.slice(0,4)+':'+d.uid.slice(4);$('ad').value=d.addr;$('lb').value=d.label};b.appendChild(r)})}
function gu(){const u=$('uid').value.replace(/[^0-9a-f]/gi,'').toUpperCase();
 if(u.length!=12){alert('UID gồm 12 ký tự hex, ví dụ 7FF0:12345678');return null}return u}
function rx(op,val,txt){let u='000000000000';if(op>=3&&op<=7){u=gu();if(!u)return}
 send(`x,${op},${u},${val||0},${(txt||'').replace(/,/g,' ')}`)}
function lg(t){const l=$('lg');l.textContent+=t+'\n';l.scrollTop=l.scrollHeight}
function tab(n){['f','e','p','a','g','r','h'].forEach(k=>$('t_'+k).hidden=k!=n)}
bank();dots();sdots('bdots','bc');sdots('tdots','tc');initFx();s2ui();gtb();locg();qk();rp();draw();conn();anim();
</script></body></html>)HTML";

// ======================= KIỂU DỮ LIỆU =======================
struct Scene { uint8_t fx, pal, speed, inten, bri, opts, sync, move, mamp, gmask; uint8_t c[9]; };
struct Preset { char name[64]; Scene sc; uint8_t data[512]; };
struct Group { uint16_t start; uint8_t count, fp, dim, r, g, b, w, st, pan, tilt, stOff, stOn, fo[3], fv[3]; };
struct S2LCfg { uint8_t bGain, tGain, bMode, tMode, fSpeed, floorL, cAmt; uint8_t bc[3], tc[3]; };
struct Btn { int8_t pin; uint8_t act; uint8_t arg; };
struct GCfg { int8_t sck, ws, sd; Btn b[NBTN]; };
struct Layer {
  Scene sc; int16_t pre; bool snap, run, fl, wasFl; float tgt, cur, ramp;
  uint8_t data[512]; float st[MAXPIX], col[MAXPIX]; float lgNext; int prevHead; long lastBi; double bpAcc;
};

AsyncWebServer server(80);
AsyncWebSocket ws("/ws");
Preferences prefs;
SemaphoreHandle_t nvsMux, layMux;
struct Lock { Lock() { xSemaphoreTake(nvsMux, portMAX_DELAY); } ~Lock() { xSemaphoreGive(nvsMux); } };
struct LLock { LLock() { xSemaphoreTakeRecursive(layMux, portMAX_DELAY); } ~LLock() { xSemaphoreGiveRecursive(layMux); } };

Group grp[NGRP];
uint8_t chFlag[513], chAux[513];  // flag: 1 cường độ | 2 strobe | 4 giá trị cố định | 8 pan/tilt
Layer L[NPB];
int mainL = 6, selL = 6;
int pbPre[6] = {-1, -1, -1, -1, -1, -1};
uint8_t live[512], lastLive[512];
uint8_t master = 255, nayRate = 0;
bool blackout = false, globalSync = false, chaseOn = false, plShuffle = false, anyActive = false;
volatile uint8_t locateMask = 0;
volatile bool flashOn = false;
uint32_t fadeMs = 1000, chaseMs = 8000, nextStep = 0;
int chaseIdx = -1;
int8_t activeQuick = -1;
uint32_t holdT[512]; uint8_t holdV[512]; float glideA[512];
S2LCfg s2l = {50, 50, 0, 0, 50, 25, 80, {255, 0, 0}, {0, 120, 255}};
GCfg gcfg;
uint8_t qa[4] = {255, 255, 255, 255};  // 255 = chế độ mặc định, 0.. = preset
char pName[NPRESET][64];
uint8_t pOk[NPRESET], pFx[NPRESET], pSync[NPRESET], pPl[NPRESET];
Preset gP;
uint8_t micSens = 50, micAgc = 1;

// ---- âm thanh (mic task ghi, các task khác đọc) ----
volatile float aVol = 0, aBass = 0, aMid = 0, aTreb = 0, aFreq = 0, micPeriod = 468, bEnv = 0, tEnv = 0;
volatile float aBand[16];
volatile uint32_t lastBeat = 0, beatCount = 0;
volatile bool micOk = false, audioLive = false;

// ======================= VAI TRÒ KÊNH =======================
void rebuildRoles() {
  memset(chFlag, 0, sizeof chFlag); memset(chAux, 0, sizeof chAux);
  for (int gi = 0; gi < NGRP; gi++) {
    const Group& g = grp[gi]; if (!g.count) continue;
    for (int j = 0; j < g.count; j++) {
      int base = g.start - 1 + j * g.fp;
      auto setRole = [&](uint8_t off, uint8_t fl, uint8_t aux) {
        if (off && off <= g.fp) { int c = base + off; if (c >= 1 && c <= 512) { chFlag[c] |= fl; if (fl == 2) chAux[c] = aux; } }
      };
      setRole(g.dim, 1, 0); setRole(g.r, 1, 0); setRole(g.g, 1, 0); setRole(g.b, 1, 0); setRole(g.w, 1, 0);
      setRole(g.st, 2, g.stOff); setRole(g.pan, 8, 0); setRole(g.tilt, 8, 0);
      for (int k = 0; k < 3; k++) setRole(g.fo[k], 4, 0);
    }
  }
}
static inline bool isInt(int c0) { uint8_t f = chFlag[c0 + 1]; return (f & 1) || f == 0; }

// ======================= DMX / RDM (UART2) =======================
uint8_t frame[513];
uint32_t lastDmx = 0;
uint8_t myUid[6];
uint8_t rdmTN = 0;

struct RdmDev { uint8_t uid[6]; uint16_t model, footprint, addr; uint8_t pers, persCnt; char label[33]; };
RdmDev devs[MAXDEV];
int devCount = 0;
struct RdmReq { uint8_t op; uint8_t uid[6]; uint16_t val; char text[33]; };
struct RdmMsg { char s[128]; };
QueueHandle_t rdmReqQ, rdmResQ;

void rlog(const char* f, ...) {
  RdmMsg m; strcpy(m.s, "R,");
  va_list a; va_start(a, f); vsnprintf(m.s + 2, sizeof(m.s) - 2, f, a); va_end(a);
  xQueueSend(rdmResQ, &m, pdMS_TO_TICKS(50));
}
void qpush(const char* s) { RdmMsg m; strlcpy(m.s, s, sizeof m.s); xQueueSend(rdmResQ, &m, pdMS_TO_TICKS(50)); }

void uartBreak(uint32_t baud) {  // 90000 baud ~100us break (DMX), 45000 baud ~200us break (RDM)
  Serial2.updateBaudRate(baud);
  Serial2.write((uint8_t)0);
  Serial2.flush();
  Serial2.updateBaudRate(250000);
}
static inline float fr(float x) { return x - floorf(x); }
static inline float cl1(float x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }
static inline uint8_t u8(float v) { return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v)); }

// Lớp phủ theo nhạc (bass/treble) + chớp tổng (fader NHÁY), áp dụng lên khung DMX cuối cùng
void applyOverlay() {
  uint32_t ms = millis();
  float chop = 1;
  if (nayRate > 0) { float f = 1.0f + nayRate / 255.0f * 24.0f; chop = fmodf((ms % 3600000UL) / 1000.0f * f, 1.0f) < 0.5f ? 1.0f : 0.0f; }
  bool au = audioLive;  // không có tiếng thì không phủ gì (đèn sáng bình thường)
  float bE = au ? bEnv : 0, tE = au ? tEnv : 0;
  bool fm = au && ((s2l.bMode & 1) || (s2l.tMode & 1));
  float flashAmt = 0;
  if (s2l.bMode & 1) flashAmt = fmaxf(flashAmt, bE);
  if (s2l.tMode & 1) flashAmt = fmaxf(flashAmt, tE);
  float floorL = s2l.floorL / 100.0f, cAmt = s2l.cAmt / 100.0f, gmf = master / 255.0f;
  float kb = (s2l.bMode & 2) ? bE * cAmt * gmf : 0, kt = (s2l.tMode & 2) ? tE * cAmt * gmf : 0;
  if (blackout) { kb = 0; kt = 0; }
  float fb = chop * (fm ? floorL + (1 - floorL) * flashAmt : 1.0f);
  if (fb >= 0.999f && kb <= 0.001f && kt <= 0.001f) return;
  for (int gi = 0; gi < NGRP; gi++) {
    const Group& g = grp[gi]; if (!g.count) continue;
    for (int j = 0; j < g.count; j++) {
      int base = g.start - 1 + j * g.fp;
      auto P = [&](uint8_t off) -> uint8_t* { return (off && off <= g.fp && base + off <= 512 && base + off >= 1) ? &frame[base + off] : nullptr; };
      uint8_t *pr = P(g.r), *pg = P(g.g), *pb = P(g.b), *pw = P(g.w), *pd = P(g.dim);
      bool rgb = pr && pg && pb;
      if (rgb && (kb > 0.001f || kt > 0.001f)) {
        float r = *pr, gg = *pg, bb = *pb;
        if (kb > 0.001f) { r += (s2l.bc[0] - r) * kb; gg += (s2l.bc[1] - gg) * kb; bb += (s2l.bc[2] - bb) * kb; if (pw) *pw = u8(*pw * (1 - kb)); }
        if (kt > 0.001f) { r += (s2l.tc[0] - r) * kt; gg += (s2l.tc[1] - gg) * kt; bb += (s2l.tc[2] - bb) * kt; if (pw) *pw = u8(*pw * (1 - kt)); }
        *pr = u8(r); *pg = u8(gg); *pb = u8(bb);
      }
      if (fb < 0.999f) {
        if (rgb) { *pr = u8(*pr * fb); *pg = u8(*pg * fb); *pb = u8(*pb * fb); }
        else if (pd) *pd = u8(*pd * fb);
        if (pw) *pw = u8(*pw * fb);
      }
    }
  }
}
// Gọi đèn (Locate) từng nhóm / tất cả và Flash: ghi đè lên cuối cùng, không bị Master/Blackout cản
void applyLocate() {
  uint8_t lm = locateMask; bool fl = flashOn;
  if (!lm && !fl) return;
  for (int gi = 0; gi < NGRP; gi++) {
    const Group& g = grp[gi]; if (!g.count) continue;
    bool loc = (lm >> gi) & 1;
    if (!loc && !fl) continue;
    for (int j = 0; j < g.count; j++) {
      int base = g.start - 1 + j * g.fp;
      auto S = [&](uint8_t off, uint8_t v) { if (off && off <= g.fp && base + off <= 512 && base + off >= 1) frame[base + off] = v; };
      S(g.dim, 255); S(g.r, 255); S(g.g, 255); S(g.b, 255); S(g.w, 255); S(g.st, g.stOff);
      if (loc) {
        S(g.pan, 128); S(g.tilt, 128);
        for (int k = 0; k < 3; k++) if (g.fo[k]) S(g.fo[k], g.fv[k]);
      }
    }
  }
}
void sendDmxFrame() {
  frame[0] = 0;
  for (int i = 0; i < 512; i++) {
    uint8_t fl = chFlag[i + 1], v = live[i];
    if ((fl & 1) || fl == 0) v = blackout ? 0 : (uint8_t)((v * master) / 255);
    else if (fl & 2) v = blackout ? chAux[i + 1] : v;
    frame[i + 1] = v;
  }
  applyOverlay();
  applyLocate();
  digitalWrite(DMX_DE, HIGH);
  uartBreak(90000);
  Serial2.write(frame, 513);
  Serial2.flush();
  lastDmx = millis();
}
void keepAlive() { if (millis() - lastDmx > 100) sendDmxFrame(); }

void rdmSendRaw(const uint8_t* b, size_t n) {
  digitalWrite(DMX_DE, HIGH);
  uartBreak(45000);
  Serial2.write(b, n);
  Serial2.flush();
}
size_t rdmReceive(uint8_t* out, size_t maxn, uint32_t firstTimeoutUs) {
  digitalWrite(DMX_DE, LOW);  // bật chế độ nhận
  while (Serial2.available()) Serial2.read();
  uint32_t t0 = micros(), last = t0;
  size_t n = 0;
  for (;;) {
    uint32_t now = micros();
    if (Serial2.available()) {
      while (Serial2.available() && n < maxn) out[n++] = Serial2.read();
      last = micros();
    } else if (n == 0 && now - t0 > firstTimeoutUs) break;
    else if (n > 0 && now - last > 2000) break;
    delayMicroseconds(40);
  }
  digitalWrite(DMX_DE, HIGH);
  return n;
}
size_t rdmBuild(uint8_t* b, const uint8_t* dest, uint8_t cc, uint16_t pid, const uint8_t* pd, uint8_t pdl) {
  b[0] = 0xCC; b[1] = 0x01; b[2] = 24 + pdl;
  memcpy(b + 3, dest, 6); memcpy(b + 9, myUid, 6);
  b[15] = rdmTN++; b[16] = 1; b[17] = 0; b[18] = 0; b[19] = 0;
  b[20] = cc; b[21] = pid >> 8; b[22] = pid & 0xFF; b[23] = pdl;
  if (pdl) memcpy(b + 24, pd, pdl);
  uint16_t cs = 0; for (int i = 0; i < 24 + pdl; i++) cs += b[i];
  b[24 + pdl] = cs >> 8; b[25 + pdl] = cs & 0xFF;
  return 26 + pdl;
}
int rdmParse(const uint8_t* b, size_t n, uint8_t* pdOut, uint8_t* respType) {
  size_t i = 0;
  while (i + 1 < n && !(b[i] == 0xCC && b[i + 1] == 0x01)) i++;
  if (n < i + 26) return -1;
  const uint8_t* p = b + i; size_t rem = n - i;
  uint8_t len = p[2];
  if (len < 24 || (size_t)len + 2 > rem) return -1;
  uint16_t cs = 0; for (int k = 0; k < len; k++) cs += p[k];
  if (cs != (uint16_t)((p[len] << 8) | p[len + 1])) return -1;
  uint8_t pdl = p[23];
  if (pdl > len - 24) return -1;
  *respType = p[16];
  memcpy(pdOut, p + 24, pdl);
  return pdl;
}
// >=0: ACK (độ dài PD) | -1: không phản hồi | -2: NACK
int rdmCmd(const uint8_t* uid, uint8_t cc, uint16_t pid, const uint8_t* pd, uint8_t pdl, uint8_t* out) {
  static uint8_t tx[64], rx[300];
  size_t l = rdmBuild(tx, uid, cc, pid, pd, pdl);
  for (int a = 0; a < 3; a++) {
    keepAlive();
    rdmSendRaw(tx, l);
    size_t n = rdmReceive(rx, sizeof rx, 8000);
    if (!n) continue;
    uint8_t rt; int pl = rdmParse(rx, n, out, &rt);
    if (pl < 0) continue;
    if (rt == 0) return pl;
    if (rt == 2) return -2;
    vTaskDelay(pdMS_TO_TICKS(50));  // ACK_TIMER: thiết bị bận, thử lại
  }
  return -1;
}
void rdmBroadcast(uint16_t pid) {
  static uint8_t tx[40]; const uint8_t bc[6] = {255, 255, 255, 255, 255, 255};
  size_t l = rdmBuild(tx, bc, 0x10, pid, nullptr, 0);
  keepAlive(); rdmSendRaw(tx, l); vTaskDelay(pdMS_TO_TICKS(5));
}
void u64ToUid(uint64_t v, uint8_t* u) { for (int i = 0; i < 6; i++) u[i] = (v >> (40 - 8 * i)) & 0xFF; }
int findDev(const uint8_t* u) { for (int i = 0; i < devCount; i++) if (!memcmp(devs[i].uid, u, 6)) return i; return -1; }

// 0 = không có thiết bị, 1 = đúng 1 thiết bị (uidOut), 2 = đụng độ
int discBranch(uint64_t lo, uint64_t hi, uint8_t* uidOut) {
  static uint8_t tx[40], rx[64];
  uint8_t pd[12]; u64ToUid(lo, pd); u64ToUid(hi, pd + 6);
  const uint8_t bc[6] = {255, 255, 255, 255, 255, 255};
  size_t l = rdmBuild(tx, bc, 0x10, 0x0001, pd, 12);
  keepAlive(); rdmSendRaw(tx, l);
  size_t n = rdmReceive(rx, sizeof rx, 6000);
  if (!n) return 0;
  size_t i = 0;
  while (i < n && i < 9 && rx[i] != 0xAA) i++;
  if (i >= n || rx[i] != 0xAA || n - i - 1 < 16) return 2;
  const uint8_t* e = rx + i + 1;
  uint16_t sum = 0;
  for (int k = 0; k < 6; k++) { uidOut[k] = e[2 * k] & e[2 * k + 1]; sum += uidOut[k]; }
  uint16_t cs = ((e[12] & e[13]) << 8) | (e[14] & e[15]);
  return cs == sum ? 1 : 2;
}
bool discMute(const uint8_t* uid) {
  uint8_t o[40];
  for (int i = 0; i < 3; i++) if (rdmCmd(uid, 0x10, 0x0002, nullptr, 0, o) >= 0) return true;
  return false;
}
bool fetchInfo(int i) {
  RdmDev& d = devs[i]; uint8_t o[256];
  int n = rdmCmd(d.uid, 0x20, 0x0060, nullptr, 0, o);  // DEVICE_INFO
  if (n < 19) return false;
  d.model = (o[2] << 8) | o[3]; d.footprint = (o[10] << 8) | o[11];
  d.pers = o[12]; d.persCnt = o[13]; d.addr = (o[14] << 8) | o[15];
  d.label[0] = 0;
  n = rdmCmd(d.uid, 0x20, 0x0082, nullptr, 0, o);      // DEVICE_LABEL
  if (n > 0) {
    int l = n < 32 ? n : 32;
    for (int k = 0; k < l; k++) d.label[k] = (o[k] >= 32 && o[k] < 127 && o[k] != ',') ? o[k] : ' ';
    d.label[l] = 0;
  }
  return true;
}
void discSearch(uint64_t lo, uint64_t hi, int depth) {
  if (devCount >= MAXDEV || depth > 60) return;
  uint8_t u[6];
  int r = discBranch(lo, hi, u);
  if (r == 0) return;
  if (r == 1) {
    if (findDev(u) >= 0) return;
    if (discMute(u)) {
      memset(&devs[devCount], 0, sizeof(RdmDev)); memcpy(devs[devCount].uid, u, 6); devCount++;
      discSearch(lo, hi, depth + 1);  // tìm tiếp trong cùng khoảng
    }
    return;
  }
  if (lo == hi) {
    u64ToUid(lo, u);
    if (findDev(u) < 0 && discMute(u)) { memset(&devs[devCount], 0, sizeof(RdmDev)); memcpy(devs[devCount].uid, u, 6); devCount++; }
    return;
  }
  uint64_t mid = (lo + hi) / 2;
  discSearch(lo, mid, depth + 1);
  discSearch(mid + 1, hi, depth + 1);
}
void sendDevs() {
  qpush("DC");
  for (int i = 0; i < devCount; i++) {
    RdmDev& d = devs[i]; RdmMsg m;
    snprintf(m.s, sizeof m.s, "D,%02X%02X%02X%02X%02X%02X,%u,%u,%u,%u/%u,%s", d.uid[0], d.uid[1], d.uid[2], d.uid[3], d.uid[4], d.uid[5],
             d.addr, d.footprint, d.model, d.pers, d.persCnt, d.label);
    xQueueSend(rdmResQ, &m, pdMS_TO_TICKS(50));
  }
}
void report(const char* what, int r) {
  rlog("%s: %s", what, r >= 0 ? "OK" : (r == -2 ? "thiết bị từ chối (NACK)" : "không phản hồi"));
}
void handleRdm(const RdmReq& q) {
  uint8_t o[256];
  int idx = findDev(q.uid);
  switch (q.op) {
    case 1: {  // AUTO: dò thiết bị
      rlog("Đang dò RDM..."); devCount = 0;
      for (int i = 0; i < 3; i++) rdmBroadcast(0x0003);  // DISC_UN_MUTE
      discSearch(0, 0xFFFFFFFFFFFEULL, 0);
      for (int i = 0; i < devCount; i++) fetchInfo(i);
      sendDevs();
      rlog("Dò xong: %d thiết bị", devCount);
    } break;
    case 2: {  // AUTO: đặt địa chỉ tuần tự theo footprint
      if (!devCount) { rlog("Chưa có thiết bị, hãy dò trước"); break; }
      uint16_t addr = 1;
      for (int i = 0; i < devCount; i++) {
        if (!devs[i].footprint) continue;
        if (addr + devs[i].footprint - 1 > 512) { rlog("Hết kênh DMX, dừng ở thiết bị %d", i + 1); break; }
        uint8_t pd[2] = {(uint8_t)(addr >> 8), (uint8_t)(addr & 0xFF)};
        int r = rdmCmd(devs[i].uid, 0x30, 0x00F0, pd, 2, o);
        if (r >= 0) { devs[i].addr = addr; addr += devs[i].footprint; }
        else rlog("Đèn %d: đặt địa chỉ lỗi", i + 1);
      }
      sendDevs();
      rlog("Đã đặt địa chỉ tuần tự, tổng %u kênh", addr - 1);
    } break;
    case 3: {  // đọc / thêm thủ công
      bool fresh = idx < 0;
      if (fresh) {
        if (devCount >= MAXDEV) { rlog("Danh sách đầy"); break; }
        idx = devCount++; memset(&devs[idx], 0, sizeof(RdmDev)); memcpy(devs[idx].uid, q.uid, 6);
      }
      if (fetchInfo(idx)) rlog("Đã đọc thiết bị");
      else { rlog("Không phản hồi"); if (fresh) devCount--; }
      sendDevs();
    } break;
    case 4: { uint8_t v = q.val ? 1 : 0; report("Identify", rdmCmd(q.uid, 0x30, 0x1000, &v, 1, o)); } break;
    case 5: {
      if (q.val < 1 || q.val > 512) { rlog("Địa chỉ phải 1..512"); break; }
      uint8_t pd[2] = {(uint8_t)(q.val >> 8), (uint8_t)(q.val & 0xFF)};
      int r = rdmCmd(q.uid, 0x30, 0x00F0, pd, 2, o);
      report("Đặt địa chỉ", r);
      if (r >= 0 && idx >= 0) { devs[idx].addr = q.val; sendDevs(); }
    } break;
    case 6: {
      int r = rdmCmd(q.uid, 0x30, 0x0082, (const uint8_t*)q.text, strlen(q.text), o);
      report("Đặt nhãn", r);
      if (r >= 0 && idx >= 0) { strlcpy(devs[idx].label, q.text, sizeof devs[idx].label); sendDevs(); }
    } break;
    case 7: {
      uint8_t v = q.val;
      int r = rdmCmd(q.uid, 0x30, 0x00E0, &v, 1, o);
      report("Đặt personality", r);
      if (r >= 0 && idx >= 0) { fetchInfo(idx); sendDevs(); }
    } break;
    case 8: devCount = 0; sendDevs(); break;
    case 9: sendDevs(); break;
  }
}
void dmxTask(void*) {
  pinMode(DMX_DE, OUTPUT); digitalWrite(DMX_DE, HIGH);
  Serial2.setRxBufferSize(512);
  Serial2.begin(250000, SERIAL_8N2, DMX_RX, DMX_TX);
  gpio_set_pull_mode((gpio_num_t)DMX_RX, GPIO_PULLUP_ONLY);
  for (;;) {
    sendDmxFrame();
    RdmReq rq;
    if (xQueueReceive(rdmReqQ, &rq, 0) == pdTRUE) handleRdm(rq);
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}

// ======================= MIC INMP441 (I2S) + FFT + BEAT (core 0) =======================
#define FFT_N 512
#define I2S_PORT I2S_NUM_0
static float fre[FFT_N], fim[FFT_N], hannW[FFT_N], twc[FFT_N / 2], tws[FFT_N / 2];
static int32_t i2sRaw[FFT_N];
static const uint8_t BE[17] = {1, 2, 3, 4, 6, 8, 11, 15, 21, 29, 40, 55, 76, 105, 145, 200, 255};

void fftRun() {
  for (int i = 1, j = 0; i < FFT_N; i++) {
    int bit = FFT_N >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { float t = fre[i]; fre[i] = fre[j]; fre[j] = t; t = fim[i]; fim[i] = fim[j]; fim[j] = t; }
  }
  for (int len = 2; len <= FFT_N; len <<= 1) {
    int step = FFT_N / len, half = len >> 1;
    for (int i = 0; i < FFT_N; i += len)
      for (int k = 0; k < half; k++) {
        float wr = twc[k * step], wi = -tws[k * step];
        int a = i + k, b = a + half;
        float tr = fre[b] * wr - fim[b] * wi, ti = fre[b] * wi + fim[b] * wr;
        fre[b] = fre[a] - tr; fim[b] = fim[a] - ti; fre[a] += tr; fim[a] += ti;
      }
  }
}
bool i2sStart(int s, int w, int d) {
  i2s_config_t c; memset(&c, 0, sizeof c);
  c.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX); c.sample_rate = 22050;
  c.bits_per_sample = (decltype(c.bits_per_sample))I2S_BITS_PER_SAMPLE_32BIT;
  c.channel_format = (decltype(c.channel_format))I2S_CHANNEL_FMT_ONLY_LEFT;
#if !defined(ESP_ARDUINO_VERSION_MAJOR) || ESP_ARDUINO_VERSION_MAJOR < 4
  c.communication_format = (decltype(c.communication_format))I2S_COMM_FORMAT_STAND_I2S;
#endif
  c.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1; c.dma_buf_count = 4; c.dma_buf_len = 256;
  if (i2s_driver_install(I2S_PORT, &c, 0, nullptr) != ESP_OK) return false;
  i2s_pin_config_t p; memset(&p, 0, sizeof p);
  p.mck_io_num = I2S_PIN_NO_CHANGE; p.bck_io_num = s; p.ws_io_num = w; p.data_out_num = I2S_PIN_NO_CHANGE; p.data_in_num = d;
  if (i2s_set_pin(I2S_PORT, &p) != ESP_OK) { i2s_driver_uninstall(I2S_PORT); return false; }
  i2s_zero_dma_buffer(I2S_PORT);
  return true;
}
void micTask(void*) {
  for (int i = 0; i < FFT_N; i++) hannW[i] = 0.5f - 0.5f * cosf(6.2831853f * i / (FFT_N - 1));
  for (int i = 0; i < FFT_N / 2; i++) { twc[i] = cosf(6.2831853f * i / FFT_N); tws[i] = sinf(6.2831853f * i / FFT_N); }
  float avg = 0.05f, prevEnv = 0, agcRef = 1500; int miss = 0;
  bool inst = false; int cs = -2, cw = -2, cd = -2; uint32_t lastSound = 0;
  for (;;) {
    int s = gcfg.sck, w = gcfg.ws, d = gcfg.sd;
    if (s < 0 || w < 0 || d < 0) {
      if (inst) { i2s_driver_uninstall(I2S_PORT); inst = false; }
      audioLive = false; micOk = false; aVol = 0; vTaskDelay(pdMS_TO_TICKS(200)); continue;
    }
    if (!inst || s != cs || w != cw || d != cd) {
      if (inst) { i2s_driver_uninstall(I2S_PORT); inst = false; }
      if (i2sStart(s, w, d)) { inst = true; cs = s; cw = w; cd = d; } else { vTaskDelay(pdMS_TO_TICKS(500)); continue; }
    }
    size_t br = 0;
    i2s_read(I2S_PORT, i2sRaw, sizeof i2sRaw, &br, pdMS_TO_TICKS(200));
    uint32_t now = millis();
    if (br < sizeof i2sRaw) { audioLive = false; micOk = (now - lastBeat) < 2500; continue; }
    float mean = 0;
    for (int i = 0; i < FFT_N; i++) mean += (float)(i2sRaw[i] >> 16);
    mean /= FFT_N;
    float sq = 0;
    for (int i = 0; i < FFT_N; i++) { float y = (float)(i2sRaw[i] >> 16) - mean; sq += y * y; fre[i] = y * hannW[i]; fim[i] = 0; }
    float rms = sqrtf(sq / FFT_N);
    float ref;
    if (micAgc) { agcRef = fmaxf(agcRef * 0.9993f, fmaxf(rms, 150.0f)); ref = agcRef * 0.85f; }
    else ref = 12000.0f / (0.2f + micSens * 0.1f);
    float gate = 12.0f + (100 - micSens) * 0.3f;
    bool gated = rms < gate;
    if (!gated) lastSound = now;
    audioLive = (now - lastSound) < 1500;
    float lvl = gated ? 0 : cl1(rms / ref);
    aVol = fmaxf(lvl, aVol * 0.9f);
    fftRun();
    float xn[16];
    for (int b = 0; b < 16; b++) {
      int cnt = BE[b + 1] - BE[b]; float sum = 0, mx = 0;
      for (int k = BE[b]; k < BE[b + 1]; k++) { float m = sqrtf(fre[k] * fre[k] + fim[k] * fim[k]); sum += m; mx = fmaxf(mx, m); }
      float v = 0.6f * mx + 0.4f * sum / cnt;
      xn[b] = gated ? 0 : v / (ref * 181.0f) * (1.5f + b * 0.22f);
      float x = sqrtf(xn[b]); if (x > 1) x = 1;
      aBand[b] = fmaxf(x, aBand[b] * 0.82f);
    }
    float bs = 0, ms = 0, ts = 0;
    for (int b = 0; b < 4; b++) bs += aBand[b];
    for (int b = 4; b < 10; b++) ms += aBand[b];
    for (int b = 10; b < 16; b++) ts += aBand[b];
    aBass = bs / 4; aMid = ms / 6; aTreb = ts / 6;
    int pk = 2; float pm = 0;
    for (int k = 2; k < 255; k++) { float m = fre[k] * fre[k] + fim[k] * fim[k]; if (m > pm) { pm = m; pk = k; } }
    aFreq = gated ? 0 : pk * 22050.0f / FFT_N;
    float env = cl1(sqrtf((xn[0] + xn[1] + xn[2] + xn[3]) / 4));
    avg += (env - avg) * 0.04f;
    if (env > avg * 1.35f + 0.04f && env > 0.12f && env > prevEnv && now - lastBeat > 260) {
      uint32_t iv = now - lastBeat;
      if (iv >= 300 && iv <= 1000) {
        if (fabsf((float)iv - micPeriod) < micPeriod * 0.3f) { micPeriod = 0.8f * micPeriod + 0.2f * iv; miss = 0; }
        else if (++miss >= 4) { micPeriod = (float)iv; miss = 0; }
      }
      lastBeat = now; beatCount = beatCount + 1;
    }
    prevEnv = env;
    micOk = (now - lastBeat) < 2500;
  }
}
// bass/treble envelope cho lớp phủ (gọi ở loop)
void updateS2L(float dt) {
  float dec = expf(-dt * (2.0f + s2l.fSpeed * 0.2f));
  float xb = cl1(aBass * (0.25f + s2l.bGain * 0.04f)), xt = cl1(aTreb * (0.25f + s2l.tGain * 0.04f));
  float eb = audioLive ? cl1((xb - 0.3f) / 0.5f) : 0, et = audioLive ? cl1((xt - 0.3f) / 0.5f) : 0;
  bEnv = fmaxf(eb, bEnv * dec); tEnv = fmaxf(et, tEnv * dec);
}

// ======================= ENGINE HIỆU ỨNG (kiểu WLED) =======================
struct RGB { float r, g, b; };
static inline RGB mkc(float r, float g, float b) { RGB c = {r, g, b}; return c; }
static inline RGB mixc(RGB a, RGB b, float t) { return mkc(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t); }
static inline RGB scl(RGB a, float s) { return mkc(a.r * s, a.g * s, a.b * s); }
static float hashf(uint32_t k) { k = (k ^ 61u) ^ (k >> 16); k *= 9u; k ^= k >> 4; k *= 0x27d4eb2du; k ^= k >> 15; return (k & 0xFFFFFFu) / 16777216.0f; }
static float frnd() { return (esp_random() & 0xFFFFFFu) / 16777216.0f; }

void hsv2rgb(float h, float s, float v, uint8_t& r, uint8_t& g, uint8_t& b) {
  h = fmodf(h, 360.0f); if (h < 0) h += 360.0f;
  float c = v * s, x = c * (1 - fabsf(fmodf(h / 60.0f, 2) - 1)), m = v - c, rr, gg, bb;
  if (h < 60) { rr = c; gg = x; bb = 0; } else if (h < 120) { rr = x; gg = c; bb = 0; }
  else if (h < 180) { rr = 0; gg = c; bb = x; } else if (h < 240) { rr = 0; gg = x; bb = c; }
  else if (h < 300) { rr = x; gg = 0; bb = c; } else { rr = c; gg = 0; bb = x; }
  r = (rr + m) * 255; g = (gg + m) * 255; b = (bb + m) * 255;
}
// palette 2..15, mỗi cái 6 điểm màu (nội suy vòng)
const uint8_t PAL[14][6][3] = {
  {{85, 0, 170}, {255, 0, 130}, {0, 40, 255}, {255, 0, 40}, {170, 0, 255}, {0, 120, 255}},       // 2 Party
  {{0, 40, 160}, {0, 120, 255}, {0, 220, 220}, {0, 160, 200}, {20, 60, 180}, {0, 20, 100}},      // 3 Đại dương
  {{0, 0, 0}, {120, 0, 0}, {255, 60, 0}, {255, 160, 0}, {255, 255, 120}, {180, 20, 0}},          // 4 Lava
  {{0, 70, 0}, {20, 150, 20}, {120, 220, 40}, {0, 110, 30}, {0, 60, 20}, {60, 180, 60}},         // 5 Rừng
  {{255, 90, 0}, {255, 30, 80}, {200, 0, 160}, {90, 0, 180}, {20, 0, 100}, {255, 140, 20}},      // 6 Hoàng hôn
  {{0, 0, 0}, {160, 10, 0}, {255, 70, 0}, {255, 150, 0}, {255, 230, 60}, {255, 255, 255}},       // 7 Lửa
  {{255, 255, 255}, {160, 230, 255}, {0, 190, 255}, {0, 90, 255}, {0, 50, 200}, {120, 200, 255}},// 8 Băng
  {{255, 0, 200}, {0, 255, 255}, {140, 0, 255}, {255, 0, 90}, {0, 180, 255}, {200, 0, 255}},     // 9 Neon
  {{255, 170, 200}, {190, 220, 255}, {200, 255, 200}, {255, 240, 170}, {230, 190, 255}, {255, 210, 180}}, // 10 Pastel
  {{255, 60, 0}, {255, 20, 60}, {200, 0, 110}, {255, 110, 10}, {255, 40, 40}, {150, 0, 90}},     // 11 Ấm (Bolero)
  {{255, 150, 170}, {255, 230, 200}, {255, 190, 110}, {255, 120, 150}, {255, 245, 225}, {255, 170, 90}}, // 12 Cưới
  {{255, 0, 0}, {255, 0, 0}, {0, 0, 255}, {0, 0, 255}, {255, 255, 255}, {0, 0, 255}},            // 13 Police
  {{255, 0, 0}, {255, 190, 0}, {210, 0, 0}, {255, 140, 0}, {255, 0, 20}, {255, 215, 60}},        // 14 Tết
  {{255, 0, 0}, {255, 200, 0}, {0, 255, 0}, {0, 255, 255}, {0, 0, 255}, {255, 0, 255}},          // 15 Disco
};
Layer* CL = nullptr;
#define SC (CL->sc)
static inline RGB colN(int i) { return mkc(SC.c[i * 3], SC.c[i * 3 + 1], SC.c[i * 3 + 2]); }
RGB palC(float x) {
  x = fr(x);
  if (SC.pal == 1) { uint8_t r, g, b; hsv2rgb(x * 360.0f, 1, 1, r, g, b); return mkc(r, g, b); }
  if (SC.pal == 0) {
    RGB s[3] = {colN(0), colN(1), colN(2)};
    float pos = x * 3; int i = (int)pos; float f = pos - i;
    return mixc(s[i % 3], s[(i + 1) % 3], f);
  }
  int pi = SC.pal; if (pi > 15) pi = 15;
  float pos = x * 6; int i = (int)pos; float f = pos - i;
  const uint8_t* a = PAL[pi - 2][i % 6]; const uint8_t* b = PAL[pi - 2][(i + 1) % 6];
  return mkc(a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f, a[2] + (b[2] - a[2]) * f);
}

// góc nhìn âm thanh + đồng hồ cho 1 khung
float rt = 0, bp = 0, ph = 0, kick = 0, vol = 0, vBass = 0, vMid = 0, vHigh = 0, vFreq = 0, vBnd[16], inten = 0;
long bi = 0;
void updateView() {
  if (audioLive) {
    vol = aVol; for (int b = 0; b < 16; b++) vBnd[b] = aBand[b];
    vBass = aBass; vMid = aMid; vHigh = aTreb; vFreq = aFreq;
  } else {  // mất tiếng: mô phỏng nhẹ cho hiệu ứng ♪ vẫn "sống"
    float k = expf(-fr(rt * 2.0f) * 3.5f);
    vol = 0.25f + 0.25f * k;
    for (int b = 0; b < 16; b++) vBnd[b] = 0.15f + 0.25f * (0.5f + 0.5f * sinf(rt * 2.5f + b * 0.8f));
    vBass = 0.2f + 0.4f * k; vMid = 0.25f; vHigh = 0.2f; vFreq = 200.0f + 150.0f * sinf(rt);
  }
}
void updateClock(Layer& y, float dt) {
  uint32_t now = millis();
  bool lock = micOk && (globalSync || y.sc.sync || y.sc.fx >= 30);
  if (lock) {
    float p = (now - lastBeat) / micPeriod; if (p > 1) p = 1;
    y.bpAcc = (double)beatCount + p;
  } else y.bpAcc += dt * (10.0 + y.sc.speed * 0.9) / 60.0;
  bi = (long)y.bpAcc; ph = (float)(y.bpAcc - bi); bp = (float)fmod(y.bpAcc, 960.0);
  kick = expf(-ph * 3.5f);
}
void layerReset(Layer& y) {
  memset(y.st, 0, sizeof y.st); memset(y.col, 0, sizeof y.col);
  y.lgNext = 0; y.prevHead = -1; y.lastBi = -1;
}
void fxStep(Layer& y, int n, float dt) {
  switch (y.sc.fx) {
    case 10: case 22: {
      float dec = expf(-dt * (y.sc.fx == 10 ? 2.0f : 6.0f));
      for (int p = 0; p < n; p++) y.st[p] *= dec;
      float rate = (0.5f + inten * 6.0f) * n * dt * (y.sc.fx == 10 ? 0.4f : 0.6f);
      int k = (int)rate; if (frnd() < rate - k) k++;
      for (int i = 0; i < k; i++) { int p = esp_random() % n; y.st[p] = 1; y.col[p] = frnd(); }
    } break;
    case 17: {
      float dec = expf(-dt * 2.2f);
      for (int p = 0; p < n; p++) y.st[p] *= dec;
      float rate = (0.3f + inten * 2.0f) * dt; int k = (int)rate; if (frnd() < rate - k) k++;
      for (int i = 0; i < k; i++) {
        int c = esp_random() % n; float cc = frnd();
        for (int d = -2; d <= 2; d++) { int p = c + d; if (p < 0 || p >= n) continue; float v = 1.0f - 0.35f * abs(d); if (v > y.st[p]) { y.st[p] = v; y.col[p] = cc; } }
      }
    } break;
    case 18: {
      float dec = expf(-dt * (1.0f + (1.0f - inten) * 6.0f));
      for (int p = 0; p < n; p++) y.st[p] *= dec;
      float len = fmaxf(2.0f, n * 0.5f);
      int head = (int)(fr(bp / len) * n) % n;
      if (y.prevHead < 0 || y.prevHead >= n) y.prevHead = head;
      int p = y.prevHead, guard = 0;
      while (p != head && guard++ < n) { y.st[p] = 1; y.col[p] = fr(bp / 16.0f); p = (p + 1) % n; }
      y.st[head] = 1; y.col[head] = fr(bp / 16.0f); y.prevHead = head;
    } break;
    case 19: {
      for (int p = 0; p < n; p++) y.st[p] *= expf(-dt * 9.0f);
      if (y.lgNext > rt + 10) y.lgNext = rt;
      if (rt >= y.lgNext) {
        int w = 1 + esp_random() % (n / 2 + 1), c0 = esp_random() % n;
        for (int p = c0 - w / 2; p <= c0 + w / 2; p++) if (p >= 0 && p < n) y.st[p] = 1;
        y.lgNext = rt + ((esp_random() & 3) == 0 ? 0.07f + frnd() * 0.1f : 0.4f + frnd() * (2.5f * (1 - inten) + 0.3f));
      }
    } break;
    case 38: {
      for (int p = 0; p < n; p++) y.st[p] *= expf(-dt * 2.5f);
      if (bi != y.lastBi) {
        y.lastBi = bi; int k = 1 + (int)(inten * 3);
        for (int i = 0; i < k; i++) { int p = esp_random() % n; y.st[p] = 1; y.col[p] = frnd(); }
      }
    } break;
  }
}
RGB fxPixel(int p, int n, float x) {
  RGB c1 = colN(0), c2 = colN(1), c3 = colN(2), blk = mkc(0, 0, 0);
  switch (SC.fx) {
    case 1: return SC.pal == 0 ? c1 : palC(x);
    case 2: { float duty = 0.15f + 0.7f * inten; return fr(bp) < duty ? (SC.pal ? palC(bp / 32) : c1) : c2; }
    case 3: { float v = 0.5f - 0.5f * cosf(6.2832f * bp / 4.0f); RGB c = SC.pal ? palC(bp / 48 + x * inten * 0.3f) : c1; return scl(c, 0.08f + 0.92f * v); }
    case 4: return palC(bp / 32 + x * inten * 0.6f);
    case 5: return palC(x * (0.3f + inten * 2.2f) - bp / 16);
    case 6: {
      float len = fmaxf(2.0f, n * 0.5f), q = fr(bp / len) * n, d = fmodf(q - p + n, (float)n), Ln = 1 + inten * n * 0.6f;
      float v = d < Ln ? 1 - d / Ln : 0; RGB fg = SC.pal ? palC(bp / 32 + x * 0.3f) : c1; return mixc(c2, fg, v * v);
    }
    case 7: case 8: {
      float per = fmaxf(4.0f, n * 0.5f), q = (0.5f - 0.5f * cosf(6.2832f * bp / per)) * (n - 1), w = 1 + inten * n * 0.35f;
      float v = cl1(1 - fabsf(p - q) / w);
      if (SC.fx == 8) v = fmaxf(v, cl1(1 - fabsf(p - ((n - 1) - q)) / w));
      RGB fg = SC.pal ? palC(bp / 32) : c1; return mixc(c2, fg, v);
    }
    case 9: { long k = (long)floorf(bp * 2.0f); if ((((p + k) % 3) + 3) % 3 == 0) return SC.pal ? palC(x + bp / 32) : c1; return c2; }
    case 10: case 17: case 18: case 22: case 38: {
      float s = cl1(CL->st[p]); RGB c = SC.fx == 22 ? mkc(255, 255, 255) : palC(CL->col[p]); return mixc(blk, c, s);
    }
    case 19: return mixc(blk, c1, cl1(CL->st[p]));
    case 11: {
      float n1 = sinf(rt * 5.3f + p * 1.9f), n2 = sinf(rt * 11.7f + p * 3.7f + 1.3f), n3 = sinf(rt * 2.1f - p * 0.8f);
      float v = cl1(0.55f + 0.25f * n1 + 0.15f * n2 + 0.1f * n3 + (inten - 0.5f) * 0.4f);
      return scl(palC(v * 0.8f), 0.25f + 0.75f * v);
    }
    case 12: { float f = 1 + SC.speed / 255.0f * 19.0f; return fr(rt * f) < 0.2f ? c1 : c2; }
    case 13: {
      bool left = p < n / 2; long side = ((long)floorf(bp * 2.0f)) & 1; float fl = fr(bp * 8.0f) < 0.55f ? 1.0f : 0.0f;
      bool on = (left == (side == 0)); return on ? scl(left ? c1 : c2, fl) : blk;
    }
    case 14: {
      float per = n * 0.5f + 4, ph2 = fr(bp / per) * 2;
      if (ph2 < 1) return p < ph2 * n ? c1 : c2;
      return p < (ph2 - 1) * n ? c2 : c1;
    }
    case 15: return palC(x + bp / 64);
    case 16: { float v = 0.5f + 0.5f * sinf(6.2832f * (x * (1 + inten * 5) - bp / 4.0f)); return scl(palC(bp / 32 + x * 0.2f), 0.05f + 0.95f * v); }
    case 20: return mixc(c1, c2, 0.5f - 0.5f * cosf(6.2832f * bp / 8.0f));
    case 21: {
      long k = (long)floorf(bp / 4.0f); float f = fr(bp / 4.0f); f = f * f * (3 - 2 * f);
      return mixc(palC(hashf(k) + x * inten * 0.3f), palC(hashf(k + 1) + x * inten * 0.3f), f);
    }
    case 30: {
      float fb = x * 15, v; int i0 = (int)fb; if (i0 > 14) i0 = 14;
      v = vBnd[i0] + (vBnd[i0 + 1] - vBnd[i0]) * (fb - i0); return scl(palC(x), cl1(v));
    }
    case 31: { float lit = vol * n; return scl(palC(x), cl1(lit - p)); }
    case 32: return scl(palC(bp / 32 + x * inten * 0.5f), 0.1f + 0.9f * vol);
    case 33: return scl(palC(bi * 0.13f + x * inten * 0.8f), 0.12f + 0.88f * kick);
    case 34: {
      int z = (int)(x * 2.999f); float v = z == 0 ? vBass : (z == 1 ? vMid : vHigh);
      RGB c = SC.pal == 0 ? (z == 0 ? c1 : (z == 1 ? c2 : c3)) : palC(z * 0.33f + bp / 64);
      return scl(c, 0.1f + 0.9f * cl1(v * 1.3f));
    }
    case 35: { float h = log2f(fmaxf(vFreq, 40.0f) / 40.0f) / 6.3f; return scl(palC(h + x * inten * 0.3f), 0.12f + 0.88f * vol); }
    case 36: {
      long head = bi % n; long d = ((head - p) % n + n) % n; float Ln = 1 + inten * n * 0.5f;
      float v = d < Ln ? 1 - d / Ln : 0; v *= 0.5f + 0.5f * kick; return mixc(c2, palC(bi * 0.06f), v);
    }
    case 37: { float k = expf(-ph * 9.0f); return mixc(c2, SC.pal ? palC(bi * 0.2f + x * 0.5f) : c1, k); }
  }
  return blk;
}
static inline void put(const Group& g, int j, uint8_t off, float v, uint8_t* lo, uint8_t* lm) {
  int base = g.start - 1 + j * g.fp;
  if (!off || off > g.fp || base + off > 512 || base + off < 1) return;
  lo[base + off - 1] = u8(v); lm[base + off - 1] = 1;
}
void writeFix(const Group& g, int j, RGB c, float B, bool hw, uint8_t* lo, uint8_t* lm) {
  float r = c.r * B, gg = c.g * B, b = c.b * B;
  if (g.r || g.g || g.b) {
    float w = 0;
    if (g.w) { w = fminf(r, fminf(gg, b)); r -= w; gg -= w; b -= w; }
    put(g, j, g.r, r, lo, lm); put(g, j, g.g, gg, lo, lm); put(g, j, g.b, b, lo, lm); put(g, j, g.w, w, lo, lm); put(g, j, g.dim, 255, lo, lm);
  } else {
    float l = fmaxf(r, fmaxf(gg, b));
    put(g, j, g.dim, l, lo, lm); put(g, j, g.w, l, lo, lm);
  }
  if (g.st) put(g, j, g.st, hw ? g.stOn : g.stOff, lo, lm);
  for (int k = 0; k < 3; k++) if (g.fo[k]) put(g, j, g.fo[k], g.fv[k], lo, lm);
}
void moveFix(const Group& g, int j, uint8_t* lo, uint8_t* lm) {
  float amp = SC.mamp, a = 6.2832f * bp / 16.0f, pan = 128, tilt = 128; int cnt = g.count;
  switch (SC.move) {
    case 1: pan = 128 + amp * sinf(a); tilt = 128 + amp * 0.3f * sinf(a * 0.5f); break;
    case 2: { float th = a + j * 6.2832f / cnt; pan = 128 + amp * sinf(th); tilt = 128 + amp * 0.7f * cosf(th); } break;
    case 3: { float off = cnt > 1 ? (float)j / (cnt - 1) - 0.5f : 0; pan = 128 + off * amp * 2 * (0.5f + 0.5f * sinf(a)); tilt = 128 + amp * 0.5f * sinf(a * 0.5f); } break;
    case 4: {
      long k = (long)floorf(bp / 2.0f); float f = fr(bp / 2.0f); f = f * f * (3 - 2 * f);
      float p0 = hashf(k * 7 + j) * 2 - 1, p1 = hashf((k + 1) * 7 + j) * 2 - 1, t0 = hashf(k * 13 + j + 5) * 2 - 1, t1 = hashf((k + 1) * 13 + j + 5) * 2 - 1;
      pan = 128 + amp * (p0 + (p1 - p0) * f); tilt = 128 + amp * (t0 + (t1 - t0) * f);
    } break;
  }
  put(g, j, g.pan, pan, lo, lm); put(g, j, g.tilt, tilt, lo, lm);
}
void renderEffect(Layer& y, float dt, uint8_t* lo, uint8_t* lm) {
  CL = &y;
  int n = 0;
  for (int gi = 0; gi < NGRP; gi++) if (((SC.gmask >> gi) & 1) && grp[gi].count) n += grp[gi].count;
  if (n > MAXPIX) n = MAXPIX;
  if (!n) return;
  updateClock(y, dt);
  inten = SC.inten / 255.0f;
  fxStep(y, n, dt);
  bool hw = (SC.fx == 12), au = SC.fx >= 30;
  float pulse = (micOk && (globalSync || SC.sync) && !au) ? 0.45f + 0.55f * kick : 1.0f;
  float B = SC.bri / 255.0f * pulse * y.cur;
  int px = 0;
  for (int gi = 0; gi < NGRP; gi++) {
    const Group& g = grp[gi];
    if (!g.count || !((SC.gmask >> gi) & 1)) continue;
    for (int j = 0; j < g.count && px < MAXPIX; j++, px++) {
      int pp = px, nn = n;
      if (SC.opts & 2) { int half = (n + 1) / 2; pp = px < half ? px : n - 1 - px; nn = half; }
      if (SC.opts & 1) pp = nn - 1 - pp;
      float x = nn > 1 ? (float)pp / (nn - 1) : 0;
      RGB c = fxPixel(pp, nn, x);
      if (hw && g.st) c = colN(0);
      writeFix(g, j, c, B, hw, lo, lm);
      if (SC.move && (g.pan || g.tilt)) moveFix(g, j, lo, lm);
    }
  }
}

// ======================= TRỘN CÁC PLAYBACK (HTP cho đèn sáng, LTP cho pan/tilt/strobe) =======================
void applyHolds(float dt, uint32_t now) {
  for (int c = 0; c < 512; c++) {
    if (holdT[c]) {
      if ((int32_t)(now - holdT[c]) < 0) { live[c] = holdV[c]; continue; }
      holdT[c] = 0; glideA[c] = 1.0f;  // hết 5s: trượt mượt về giá trị của preset
    }
    if (glideA[c] > 0) {
      live[c] = u8(live[c] + ((int)holdV[c] - (int)live[c]) * glideA[c]);
      glideA[c] -= dt; if (glideA[c] < 0) glideA[c] = 0;
    }
  }
}
void composeFrame(uint32_t now) {
  static uint32_t lastC = 0;
  float dt = (now - lastC) / 1000.0f; lastC = now;
  if (dt > 0.2f) dt = 0.2f;
  if (dt < 0.001f) dt = 0.001f;
  rt = fmodf((now % 3600000UL) / 1000.0f, 3600.0f);
  updateView(); updateS2L(dt);
  LLock lk;
  static uint8_t out[512], lo[512], lm[512];
  for (int c = 0; c < 512; c++) { uint8_t fl = chFlag[c + 1]; out[c] = (fl & 1 || fl == 0) ? 0 : ((fl & 2) ? chAux[c + 1] : live[c]); }
  bool any = false;
  for (int l = 0; l < NPB; l++) {
    Layer& y = L[l];
    if (y.fl) { y.cur = 1; y.wasFl = true; }
    else {
      float rate = y.wasFl ? dt * 8.0f : (y.ramp > 0.01f ? dt / y.ramp : 1.0f);
      if (y.cur < y.tgt) y.cur = fminf(y.cur + rate, y.tgt); else if (y.cur > y.tgt) y.cur = fmaxf(y.cur - rate, y.tgt);
      if (y.cur <= y.tgt + 0.001f) y.wasFl = false;
    }
    bool want = y.fl || y.tgt > 0.001f || y.cur > 0.001f;
    if (!want && !y.run) continue;
    y.run = true; any = true;
    memset(lo, 0, 512); memset(lm, 0, 512);
    if (y.snap) {
      for (int c = 0; c < 512; c++) {
        uint8_t v = y.data[c]; if (!v) continue;
        lo[c] = isInt(c) ? (uint8_t)(v * y.cur) : v; lm[c] = 1;
      }
    } else if (y.sc.fx) renderEffect(y, dt, lo, lm);
    for (int c = 0; c < 512; c++) {
      if (!lm[c]) continue;
      uint8_t fl = chFlag[c + 1];
      if ((fl & 1) || fl == 0) { if (lo[c] > out[c]) out[c] = lo[c]; }
      else if (fl & 2) { if (lo[c] != chAux[c + 1]) out[c] = lo[c]; }
      else out[c] = lo[c];
    }
    if (!want) y.run = false;
  }
  anyActive = any;
  if (any) { memcpy(live, out, 512); applyHolds(dt, now); }
  else { memset(holdT, 0, sizeof holdT); memset(glideA, 0, sizeof glideA); }
}

// ======================= PRESET (LittleFS, tối đa 100) =======================
struct Fac { const char* name; uint8_t fx, pal, spd, inten, bri, sync, opts; uint8_t c[9]; };
#define C_NONE {255, 0, 0, 0, 0, 255, 255, 255, 255}
#define C_WHITE {255, 255, 255, 0, 0, 0, 0, 0, 0}
#define C_WARM {255, 235, 200, 0, 0, 0, 0, 0, 0}
const Fac FAC[] = {
  {"DJ Beat Pulse Party", 33, 2, 131, 170, 255, 1, 0, C_NONE}, {"DJ Spectrum Cầu vồng", 30, 1, 122, 128, 255, 1, 0, C_NONE},
  {"DJ Bass Flash Trắng", 37, 0, 131, 128, 255, 1, 0, C_WHITE}, {"DJ Bass Flash Đỏ", 37, 0, 131, 128, 255, 1, 0, {255, 0, 0, 0, 0, 0, 0, 0, 0}},
  {"DJ Beat Chase Neon", 36, 9, 131, 110, 255, 1, 0, C_NONE}, {"DJ Rain Disco", 38, 15, 131, 140, 255, 1, 0, C_NONE},
  {"DJ Bass-Mid-High", 34, 0, 122, 128, 255, 1, 0, {255, 0, 60, 0, 255, 80, 40, 80, 255}}, {"DJ Freqmap Màu Theo Nhạc", 35, 1, 122, 120, 255, 1, 0, C_NONE},
  {"DJ Volume Meter", 31, 15, 122, 128, 255, 1, 0, C_NONE}, {"DJ Strobe Trắng", 12, 0, 180, 128, 255, 0, 0, C_WHITE},
  {"Nhảy Rainbow Nhanh", 5, 1, 150, 160, 255, 0, 0, C_NONE}, {"Nhảy Chase Cầu vồng", 6, 1, 144, 120, 255, 1, 0, C_NONE},
  {"Nhảy Scan Neon", 7, 9, 144, 110, 255, 0, 0, C_NONE}, {"Nhảy Dual Scan Party", 8, 2, 144, 110, 255, 0, 0, C_NONE},
  {"Nhảy Theater Disco", 9, 15, 144, 128, 255, 0, 0, C_NONE}, {"Nhảy Twinkle Sao", 10, 2, 122, 160, 255, 0, 0, C_NONE},
  {"Nhảy Sparkle Trắng", 22, 0, 122, 170, 255, 1, 0, C_WHITE}, {"Nhảy Police", 13, 0, 144, 128, 255, 0, 0, {255, 0, 0, 0, 0, 255, 0, 0, 0}},
  {"Nhảy Random Colors", 21, 1, 131, 128, 255, 1, 0, C_NONE}, {"Nhảy Mirror Rainbow", 5, 15, 131, 160, 255, 1, 2, C_NONE},
  {"Bolero Ấm Dịu", 4, 11, 22, 100, 190, 0, 0, C_NONE}, {"Bolero Thở Hồng Đỏ", 3, 11, 20, 60, 230, 0, 0, C_NONE},
  {"Bolero Hoàng Hôn", 16, 6, 22, 80, 220, 0, 0, C_NONE}, {"Bolero Sao Đêm", 10, 0, 11, 60, 200, 0, 0, {255, 190, 110, 255, 150, 80, 255, 120, 60}},
  {"Bolero Nến Lung Linh", 11, 7, 30, 100, 200, 0, 0, C_NONE}, {"Bolero Theo Nhạc Dịu", 32, 11, 44, 100, 230, 1, 0, C_NONE},
  {"Bolero Gradient Hoàng Kim", 15, 12, 11, 0, 220, 0, 0, C_NONE},
  {"Cưới Hồng Vàng", 4, 12, 20, 90, 230, 0, 0, C_NONE}, {"Cưới Lấp Lánh", 10, 12, 22, 120, 230, 0, 0, C_NONE},
  {"Cưới Thở Trắng Ấm", 3, 0, 20, 0, 220, 0, 0, C_WARM}, {"Cưới Gradient Pastel", 15, 10, 15, 0, 230, 0, 0, C_NONE},
  {"Cưới Pháo Hoa", 17, 12, 30, 130, 255, 0, 0, C_NONE},
  {"Tết Đỏ Vàng", 4, 14, 22, 100, 255, 0, 0, C_NONE}, {"Tết Pháo Hoa", 17, 14, 40, 160, 255, 0, 0, C_NONE},
  {"Tết Chase Đỏ Vàng", 6, 14, 100, 120, 255, 0, 0, C_NONE}, {"Tết Lấp Lánh Vàng", 10, 0, 22, 120, 255, 0, 0, {255, 200, 40, 255, 60, 0, 255, 230, 120}},
  {"Rọi Trắng Ấm", 1, 0, 100, 0, 255, 0, 0, C_WARM}, {"Rọi Trắng Lạnh", 1, 0, 100, 0, 255, 0, 0, {200, 220, 255, 0, 0, 0, 0, 0, 0}},
  {"Rọi Nháy Theo Nhạc", 32, 0, 122, 0, 255, 1, 0, C_WARM}, {"Sân Khấu Xanh Biển", 1, 0, 100, 0, 255, 0, 0, {0, 80, 255, 0, 0, 0, 0, 0, 0}},
  {"Sân Khấu Đỏ", 1, 0, 100, 0, 255, 0, 0, {255, 0, 0, 0, 0, 0, 0, 0, 0}}, {"Tắt Đèn", 1, 0, 100, 0, 255, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0, 0}},
  {"Xanh Lá", 1, 0, 100, 0, 255, 0, 0, {0, 255, 0, 0, 0, 0, 0, 0, 0}}, {"Vàng", 1, 0, 100, 0, 255, 0, 0, {255, 200, 0, 0, 0, 0, 0, 0, 0}},
  {"Cyan", 1, 0, 100, 0, 255, 0, 0, {0, 255, 255, 0, 0, 0, 0, 0, 0}}, {"Hồng", 1, 0, 100, 0, 255, 0, 0, {255, 40, 140, 0, 0, 0, 0, 0, 0}},
  {"Cam", 1, 0, 100, 0, 255, 0, 0, {255, 90, 0, 0, 0, 0, 0, 0, 0}}, {"Tím", 1, 0, 100, 0, 255, 0, 0, {140, 0, 255, 0, 0, 0, 0, 0, 0}},
  {"Lửa Cháy", 11, 7, 40, 128, 255, 0, 0, C_NONE}, {"Lava", 11, 4, 30, 160, 255, 0, 0, C_NONE},
  {"Sét Đánh", 19, 0, 60, 128, 255, 0, 0, C_WHITE}, {"Sao Băng", 18, 8, 100, 110, 255, 0, 0, C_NONE},
  {"Đại Dương", 16, 3, 30, 100, 255, 0, 0, C_NONE}, {"Rừng Xanh", 5, 5, 15, 60, 230, 0, 0, C_NONE},
  {"Fade Đỏ-Xanh", 20, 0, 44, 0, 255, 0, 0, {255, 0, 0, 0, 0, 255, 0, 0, 0}}, {"Wipe Đỏ-Xanh", 14, 0, 60, 0, 255, 0, 0, {255, 0, 0, 0, 0, 255, 0, 0, 0}},
  {"Gradient Đỏ-Xanh", 15, 0, 0, 0, 255, 0, 0, {255, 0, 0, 0, 0, 255, 255, 0, 255}}, {"Cầu Vồng Chậm", 5, 1, 40, 100, 230, 0, 0, C_NONE},
  {"Blink Cảnh Báo", 2, 0, 122, 128, 255, 0, 0, {255, 120, 0, 0, 0, 0, 0, 0, 0}},
};
const int NFAC = sizeof(FAC) / sizeof(FAC[0]);

Scene facScene(const Fac& f) {
  Scene s; memset(&s, 0, sizeof s);
  s.fx = f.fx; s.pal = f.pal; s.speed = f.spd; s.inten = f.inten; s.bri = f.bri; s.sync = f.sync; s.opts = f.opts; s.mamp = 100; s.gmask = 255;
  memcpy(s.c, f.c, 9);
  return s;
}
Scene mkScene(uint8_t fx, uint8_t pal, uint8_t spd, uint8_t inten, uint8_t bri, uint8_t sync) {
  Scene s; memset(&s, 0, sizeof s);
  s.fx = fx; s.pal = pal; s.speed = spd; s.inten = inten; s.bri = bri; s.sync = sync; s.mamp = 100; s.gmask = 255;
  s.c[0] = 255; s.c[5] = 255; s.c[6] = 255; s.c[7] = 255; s.c[8] = 255;
  return s;
}
Scene quickScene(int q) {  // 4 chế độ mặc định: DJ, Đèn rọi, Bolero, Nhảy
  Scene s;
  if (q == 0) s = mkScene(33, 2, 131, 170, 255, 1);        // DJ: Beat Pulse theo nhạc, palette Party
  else if (q == 1) { s = mkScene(1, 0, 100, 0, 255, 0); s.c[0] = 255; s.c[1] = 235; s.c[2] = 200; s.c[3] = s.c[4] = s.c[5] = 0; }  // Đèn rọi trắng ấm
  else if (q == 2) s = mkScene(4, 11, 22, 100, 190, 0);    // Bolero: Colorloop ấm, chậm
  else s = mkScene(36, 1, 144, 110, 255, 1);               // Nhảy: Beat Chase cầu vồng
  return s;
}
String ppath(int i) { return "/p" + String(i) + ".bin"; }
void cleanName(String& s) { s.replace(",", " "); s.replace(";", " "); s.replace(":", " "); s.replace("|", " "); s.trim(); if (s.length() > 40) s = s.substring(0, 40); }
String pMsg(int i) { return "P," + String(i) + "," + String((int)pOk[i]) + "," + String((int)pFx[i]) + "," + String((int)pSync[i]) + "," + String((int)pPl[i]) + "," + String(pName[i]); }
String plMsg() {
  String s = "PL,"; bool first = true;
  for (int i = 0; i < NPRESET; i++) if (pOk[i]) {
    if (!first) s += ";";
    first = false;
    s += String(i) + ":" + String((int)pFx[i]) + ":" + String((int)pSync[i]) + ":" + String((int)pPl[i]) + ":" + String(pName[i]);
  }
  return s;
}
// gọi khi đã giữ Lock
void writePreset(int i, const Preset& p) {
  File f = LittleFS.open(ppath(i), "w");
  if (f) { f.write((const uint8_t*)&p, sizeof(Preset)); f.close(); }
  strlcpy(pName[i], p.name, sizeof pName[i]); pFx[i] = p.sc.fx; pSync[i] = p.sc.sync; pOk[i] = 1;
}
bool readPreset(int i) {  // gọi khi đã giữ Lock, kết quả trong gP
  File f = LittleFS.open(ppath(i), "r");
  if (!f) return false;
  bool ok = f.size() == sizeof(Preset) && f.read((uint8_t*)&gP, sizeof(Preset)) == sizeof(Preset);
  f.close(); gP.name[63] = 0;
  return ok;
}
void loadMeta() {
  Lock l;
  for (int i = 0; i < NPRESET; i++) {
    pName[i][0] = 0; pFx[i] = 0; pSync[i] = 0; pOk[i] = 0;
    if (readPreset(i)) { strlcpy(pName[i], gP.name, sizeof pName[i]); pFx[i] = gP.sc.fx; pSync[i] = gP.sc.sync; pOk[i] = 1; }
  }
}
int freeSlot() { for (int i = 0; i < NPRESET; i++) if (!pOk[i]) return i; return -1; }
bool hasName(const char* n) { for (int i = 0; i < NPRESET; i++) if (pOk[i] && !strcmp(pName[i], n)) return true; return false; }
int findName(const char* n) { for (int i = 0; i < NPRESET; i++) if (pOk[i] && !strcmp(pName[i], n)) return i; return -1; }
void note(const String& s) { ws.textAll("N," + s); }
void saveBlob(const char* k, const void* p, size_t n) { Lock l; prefs.putBytes(k, p, n); }

void makeFactory() {  // chỉ thêm các preset mẫu còn thiếu
  Lock l;
  for (int k = 0; k < NFAC; k++) {
    if (hasName(FAC[k].name)) continue;
    int s = freeSlot(); if (s < 0) break;
    memset(&gP, 0, sizeof gP);
    strlcpy(gP.name, FAC[k].name, sizeof gP.name);
    gP.sc = facScene(FAC[k]);
    writePreset(s, gP);
  }
}
void savePl() { saveBlob("pl", pPl, NPRESET); }

// ---- điều khiển lớp (layer) ----
void sendAll(AsyncWebSocketClient* c = nullptr) {
  String s = "A,"; s.reserve(1030); char h[3];
  for (int i = 0; i < 512; i++) { sprintf(h, "%02x", live[i]); s += h; }
  if (c) c->text(s); else ws.textAll(s);
}
String sceneMsg() {
  Scene s = L[selL].sc; if (L[selL].snap) s.fx = 0;
  String m = "S," + String(selL) + "," + String((int)s.fx) + "," + String((int)s.pal) + "," + String((int)s.speed) + "," + String((int)s.inten) + "," + String((int)s.bri) + "," +
             String((int)s.opts) + "," + String((int)s.sync) + "," + String((int)s.move) + "," + String((int)s.mamp) + "," + String((int)s.gmask);
  for (int i = 0; i < 9; i++) m += "," + String((int)s.c[i]);
  return m;
}
String wMsg() {
  String s = "W," + String(selL) + "," + String(mainL);
  for (int l = 0; l < NPB; l++) s += "," + String((int)L[l].pre) + ":" + String((int)(L[l].tgt * 255)) + ":" + String((int)(L[l].cur * 255)) + ":" + String(L[l].fl ? 1 : 0);
  return s;
}
String qMsg() { return "Q," + String((int)qa[0]) + "," + String((int)qa[1]) + "," + String((int)qa[2]) + "," + String((int)qa[3]); }
String tMsg() {
  String s = "T," + String((int)s2l.bGain) + "," + String((int)s2l.tGain) + "," + String((int)s2l.bMode) + "," + String((int)s2l.tMode) + "," + String((int)s2l.fSpeed) + "," + String((int)s2l.floorL) + "," + String((int)s2l.cAmt);
  for (int i = 0; i < 3; i++) s += "," + String((int)s2l.bc[i]);
  for (int i = 0; i < 3; i++) s += "," + String((int)s2l.tc[i]);
  return s;
}
String gMsg() {
  String s = "G,";
  for (int i = 0; i < NGRP; i++) {
    const Group& g = grp[i];
    if (i) s += ";";
    s += String((int)g.start) + ":" + String((int)g.count) + ":" + String((int)g.fp) + ":" + String((int)g.dim) + ":" + String((int)g.r) + ":" + String((int)g.g) + ":" + String((int)g.b) + ":" + String((int)g.w) + ":" +
         String((int)g.st) + ":" + String((int)g.pan) + ":" + String((int)g.tilt) + ":" + String((int)g.stOff) + ":" + String((int)g.stOn);
    for (int k = 0; k < 3; k++) s += ":" + String((int)g.fo[k]) + ":" + String((int)g.fv[k]);
  }
  return s;
}
String iMsg() {
  String s = "I," + String((int)gcfg.sck) + "," + String((int)gcfg.ws) + "," + String((int)gcfg.sd) + "," + String((int)micSens) + "," + String((int)micAgc);
  for (int i = 0; i < NBTN; i++) s += "," + String((int)gcfg.b[i].pin) + "," + String((int)gcfg.b[i].act) + "," + String((int)gcfg.b[i].arg);
  return s;
}
void setQuick(int q) { activeQuick = q; ws.textAll("E," + String(q)); }
void setSync(bool on) { globalSync = on; ws.textAll("Y," + String(on ? 1 : 0)); }
void setChase(bool on) {
  if (on) { bool any = false; for (int i = 0; i < NPRESET; i++) if (pOk[i] && pPl[i]) any = true; if (!any) { note("Chưa chọn preset nào cho Playlist (tích ô PL)"); return; } }
  chaseOn = on; chaseIdx = -1; nextStep = 0;
  ws.textAll("K," + String(on ? 1 : 0) + "," + String((int)chaseMs) + "," + String(plShuffle ? 1 : 0));
}
void layerClear(Layer& y) {
  memset(&y.sc, 0, sizeof y.sc); y.sc.mamp = 100; y.sc.gmask = 255; memset(y.data, 0, 512);
  y.snap = true; y.pre = -1; layerReset(y);
}
bool loadLayer(int l, int pre) {
  if (l < 0 || l >= NPB || pre < 0 || pre >= NPRESET || !pOk[pre]) return false;
  Scene s; static uint8_t tmp[512];
  { Lock lk; if (!readPreset(pre)) return false; s = gP.sc; memcpy(tmp, gP.data, 512); }
  LLock k; Layer& y = L[l];
  y.sc = s; memcpy(y.data, tmp, 512); y.snap = (s.fx == 0); y.pre = pre; layerReset(y);
  return true;
}
// đưa scene/preset lên MAIN, chuyển mượt A/B
void mainStart(const Scene& s, const uint8_t* data, int pre, float ramp) {
  LLock k;
  int nl = (mainL == 6) ? 7 : 6;
  Layer& o = L[mainL]; o.tgt = 0; o.ramp = ramp; o.fl = false;
  Layer& y = L[nl];
  y.sc = s; y.snap = (s.fx == 0); y.pre = pre; layerReset(y);
  if (data) memcpy(y.data, data, 512); else memset(y.data, 0, 512);
  y.cur = 0; y.tgt = 1; y.fl = false; y.wasFl = false; y.run = true; y.ramp = ramp; y.bpAcc = 0;
  if (selL == mainL) selL = nl;
  mainL = nl;
}
bool mainPreset(int pre) {
  if (pre < 0 || pre >= NPRESET || !pOk[pre]) return false;
  Scene s; static uint8_t tmp[512];
  { Lock lk; if (!readPreset(pre)) return false; s = gP.sc; memcpy(tmp, gP.data, 512); }
  mainStart(s, tmp, pre, fadeMs / 1000.0f);
  return true;
}
void triggerQuick(int q) {
  if (q < 0 || q > 3) return;
  if (chaseOn) setChase(false);
  if (!(qa[q] != 255 && mainPreset(qa[q]))) { Scene s = quickScene(q); mainStart(s, nullptr, -1, fadeMs / 1000.0f); }
  setQuick(q);
  ws.textAll(sceneMsg());
}
void assignQuick(int slot, int val) {
  if (slot < 0 || slot > 3) return;
  if (val != 255 && (val < 0 || val >= NPRESET || !pOk[val])) return;
  qa[slot] = val; saveBlob("qa", qa, 4); ws.textAll(qMsg());
}
void assignPb(int i, int val) {
  if (i < 0 || i >= 6) return;
  { LLock k;
    if (val == 255 || val < 0) { pbPre[i] = -1; layerClear(L[i]); L[i].tgt = 0; }
    else if (loadLayer(i, val)) pbPre[i] = val;
  }
  saveBlob("pb", pbPre, sizeof pbPre);
}
void pbOp(int i, int op, int val) {
  if (i >= 6 && i < NPB) { if (op == 5) { selL = mainL; ws.textAll(sceneMsg()); } return; }
  if (i < 0 || i >= 6) return;
  if (op == 4) { assignPb(i, val); ws.textAll(wMsg()); return; }
  LLock k; Layer& y = L[i];
  switch (op) {
    case 0: y.tgt = cl1(val / 255.0f); y.ramp = 0.08f; break;
    case 1: if (y.tgt > 0.01f) { y.tgt = 0; y.ramp = fadeMs / 1000.0f; } else { y.tgt = 1; y.ramp = fadeMs / 1000.0f; } break;
    case 2: y.fl = true; break;
    case 3: y.fl = false; break;
    case 5: selL = i; break;
  }
  if (op == 5) ws.textAll(sceneMsg());
}
void freezeAll() {  // DỪNG PRESET: mọi thứ đứng im ở giá trị hiện tại, fader tay điều khiển lại bình thường
  LLock k;
  for (int l = 0; l < NPB; l++) { L[l].tgt = 0; L[l].cur = 0; L[l].run = false; L[l].fl = false; L[l].wasFl = false; }
  memset(holdT, 0, sizeof holdT); memset(glideA, 0, sizeof glideA); anyActive = false;
}
void savePreset(int i, String name) {
  cleanName(name);
  if (!name.length()) name = "Preset";
  {
    Lock l;
    if (i < 0 || i >= NPRESET) { i = freeSlot(); if (i < 0) { note("Đã đầy 100 preset, hãy xóa bớt"); return; } }
    memset(&gP, 0, sizeof gP);
    strlcpy(gP.name, name.c_str(), sizeof gP.name);
    const Layer& y = L[selL];
    if (y.run && !y.snap && y.sc.fx) gP.sc = y.sc; else { memset(&gP.sc, 0, sizeof gP.sc); gP.sc.mamp = 100; gP.sc.gmask = 255; }
    memcpy(gP.data, live, 512);
    writePreset(i, gP);
  }
  ws.textAll(pMsg(i)); note("Đã lưu: " + name);
}
void renamePreset(int i, String name) {
  cleanName(name);
  if (i < 0 || i >= NPRESET || !name.length() || !pOk[i]) return;
  { Lock l; if (!readPreset(i)) return; strlcpy(gP.name, name.c_str(), sizeof gP.name); writePreset(i, gP); }
  ws.textAll(pMsg(i));
}
void deletePreset(int i) {
  if (i < 0 || i >= NPRESET) return;
  bool ch = false, pbch = false;
  { Lock l; LittleFS.remove(ppath(i)); pOk[i] = 0; pName[i][0] = 0; pFx[i] = 0; pSync[i] = 0; pPl[i] = 0;
    for (int q = 0; q < 4; q++) if (qa[q] == i) { qa[q] = 255; ch = true; }
    for (int p = 0; p < 6; p++) if (pbPre[p] == i) { pbPre[p] = -1; pbch = true; } }
  if (ch) saveBlob("qa", qa, 4);
  if (pbch) { saveBlob("pb", pbPre, sizeof pbPre); for (int p = 0; p < 6; p++) if (pbPre[p] < 0 && L[p].pre == i) { LLock k; layerClear(L[p]); L[p].tgt = 0; } }
  savePl();
  ws.textAll(pMsg(i)); if (ch) ws.textAll(qMsg()); if (pbch) ws.textAll(wMsg());
}
void deleteAll() {
  { Lock l; for (int i = 0; i < NPRESET; i++) if (pOk[i]) { LittleFS.remove(ppath(i)); pOk[i] = 0; pPl[i] = 0; pName[i][0] = 0; }
    for (int q = 0; q < 4; q++) qa[q] = 255;
    for (int p = 0; p < 6; p++) pbPre[p] = -1; }
  saveBlob("qa", qa, 4); saveBlob("pb", pbPre, sizeof pbPre); savePl();
  { LLock k; for (int p = 0; p < 6; p++) { layerClear(L[p]); L[p].tgt = 0; } }
  ws.textAll(plMsg()); ws.textAll(qMsg()); ws.textAll(wMsg());
}
void defaultPb() {  // gán sẵn PB1..PB6 bằng vài preset mẫu
  const char* nm[6] = {"Rọi Trắng Ấm", "Bolero Ấm Dịu", "Nhảy Rainbow Nhanh", "DJ Beat Pulse Party", "DJ Strobe Trắng", "Nhảy Police"};
  for (int i = 0; i < 6; i++) pbPre[i] = findName(nm[i]);
  saveBlob("pb", pbPre, sizeof pbPre);
}
int nextPlaylist() {
  int cand[NPRESET], nc = 0;
  for (int i = 0; i < NPRESET; i++) if (pOk[i] && pPl[i]) cand[nc++] = i;
  if (!nc) return -1;
  if (plShuffle) { if (nc == 1) return cand[0]; int k; do { k = cand[esp_random() % nc]; } while (k == chaseIdx); return k; }
  for (int t = 1; t <= NPRESET; t++) { int i = ((chaseIdx + t) % NPRESET + NPRESET) % NPRESET; if (pOk[i] && pPl[i]) return i; }
  return cand[0];
}

// ======================= CẤU HÌNH GPIO / PATCH / S2L =======================
#if CONFIG_IDF_TARGET_ESP32S3
const int8_t OKOUT[] = {5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 18, 21, 38, 39, 40, 41, 42};
const int8_t OKIN[] = {5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 18, 21, 38, 39, 40, 41, 42};
#else
const int8_t OKOUT[] = {13, 14, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33};
const int8_t OKIN[] = {13, 14, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33, 34, 35, 36, 39};
#endif
bool inList(const int8_t* l, size_t n, int p) { for (size_t i = 0; i < n; i++) if (l[i] == p) return true; return false; }
void applyGpio() { for (int i = 0; i < NBTN; i++) if (gcfg.b[i].pin >= 0) pinMode(gcfg.b[i].pin, INPUT_PULLUP); }
void defaultGpio() {
#if CONFIG_IDF_TARGET_ESP32S3
  gcfg.sck = 18; gcfg.ws = 19; gcfg.sd = 23;
  const int8_t dp[4] = {12, 13, 14, 15};
#else
  gcfg.sck = 18; gcfg.ws = 19; gcfg.sd = 23;
  const int8_t dp[4] = {32, 33, 25, 26};
#endif
  for (int i = 0; i < NBTN; i++) { gcfg.b[i].pin = -1; gcfg.b[i].act = 0; gcfg.b[i].arg = 0; }
  for (int i = 0; i < 4; i++) { gcfg.b[i].pin = dp[i]; gcfg.b[i].act = 1; gcfg.b[i].arg = i; }
}
void setGpioFromMsg(String* f, int nf) {
  if (nf < 4 + NBTN * 3) return;
  GCfg n; n.sck = f[1].toInt(); n.ws = f[2].toInt(); n.sd = f[3].toInt();
  if (n.sck != -1 && !inList(OKOUT, sizeof OKOUT, n.sck)) { note("SCK không hợp lệ cho bo mạch đang nạp"); return; }
  if (n.ws != -1 && !inList(OKOUT, sizeof OKOUT, n.ws)) { note("WS không hợp lệ cho bo mạch đang nạp"); return; }
  if (n.sd != -1 && !inList(OKIN, sizeof OKIN, n.sd)) { note("Chân SD không hợp lệ"); return; }
  if (n.sck >= 0 && (n.sck == n.ws || n.sck == n.sd || n.ws == n.sd)) { note("Ba chân mic không được trùng nhau"); return; }
  for (int i = 0; i < NBTN; i++) {
    n.b[i].pin = f[4 + 3 * i].toInt(); n.b[i].act = f[5 + 3 * i].toInt(); n.b[i].arg = f[6 + 3 * i].toInt();
    if (n.b[i].pin != -1 && !inList(OKIN, sizeof OKIN, n.b[i].pin)) { note("Chân GPIO không hợp lệ cho nút " + String(i + 1)); return; }
    if (n.b[i].pin == -1 || n.b[i].act > 8) n.b[i].act = 0;
    if (n.b[i].pin >= 0 && (n.b[i].pin == n.sck || n.b[i].pin == n.ws || n.b[i].pin == n.sd)) { note("Nút " + String(i + 1) + " trùng chân mic"); return; }
    for (int j = 0; j < i; j++) if (n.b[i].pin >= 0 && n.b[i].pin == n.b[j].pin) { note("Nút " + String(i + 1) + " trùng chân với nút " + String(j + 1)); return; }
  }
  gcfg = n; applyGpio(); saveBlob("gp", &gcfg, sizeof gcfg);
  ws.textAll(iMsg()); note("Đã lưu cấu hình GPIO");
}
void setGroup(String* f, int nf) {
  if (nf < 21) return;
  int i = f[1].toInt(); if (i < 0 || i >= NGRP) return;
  Group g; memset(&g, 0, sizeof g);
  long start = f[2].toInt(), cnt = f[3].toInt(), fp = f[4].toInt();
  if (cnt > 0) {
    long tot = cnt; for (int k = 0; k < NGRP; k++) if (k != i) tot += grp[k].count;
    if (start < 1 || start > 512 || fp < 1 || fp > 64 || tot > MAXPIX || start - 1 + cnt * fp > 512) { note("Nhóm " + String(i + 1) + ": vượt 512 kênh hoặc 128 đèn"); return; }
    g.start = start; g.count = cnt; g.fp = fp;
    uint8_t* pf[10] = {&g.dim, &g.r, &g.g, &g.b, &g.w, &g.st, &g.pan, &g.tilt, &g.stOff, &g.stOn};
    for (int k = 0; k < 10; k++) { long v = f[5 + k].toInt(); if (v < 0) v = 0; if (v > 255) v = 255; *pf[k] = v; }
    for (int k = 0; k < 8; k++) if (*pf[k] > g.fp) *pf[k] = 0;   // kênh vượt footprint thì bỏ
    for (int k = 0; k < 3; k++) { long o = f[15 + 2 * k].toInt(), v = f[16 + 2 * k].toInt(); g.fo[k] = (o > 0 && o <= fp) ? o : 0; g.fv[k] = constrain(v, 0, 255); }
  }
  { LLock k; grp[i] = g; rebuildRoles(); }
  saveBlob("grp", grp, sizeof grp);
  ws.textAll(gMsg());
}

// ======================= WEBSOCKET =======================
bool hexUid(const String& s, uint8_t* u) {
  int n = 0; uint8_t cur = 0;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i]; int v;
    if (c >= '0' && c <= '9') v = c - '0'; else if (c >= 'a' && c <= 'f') v = c - 'a' + 10; else if (c >= 'A' && c <= 'F') v = c - 'A' + 10; else continue;
    if (n >= 12) return false;
    if (n % 2 == 0) cur = v << 4; else u[n / 2] = cur | v;
    n++;
  }
  return n == 12;
}
void sendState(AsyncWebSocketClient* c) {
  sendAll(c);
  c->text("M," + String((int)master)); c->text("V," + String((int)nayRate)); c->text("B," + String(blackout ? 1 : 0));
  c->text("K," + String(chaseOn ? 1 : 0) + "," + String((int)chaseMs) + "," + String(plShuffle ? 1 : 0));
  c->text("F," + String((int)fadeMs)); c->text(sceneMsg()); c->text("Y," + String(globalSync ? 1 : 0)); c->text(gMsg()); c->text(iMsg());
  c->text(tMsg()); c->text(wMsg()); c->text("J," + String((int)locateMask)); c->text(qMsg()); c->text("E," + String((int)activeQuick)); c->text(plMsg());
  RdmReq rq; memset(&rq, 0, sizeof rq); rq.op = 9; xQueueSend(rdmReqQ, &rq, 0);  // gửi lại danh sách RDM
}
void onWs(AsyncWebSocket*, AsyncWebSocketClient* c, AwsEventType type, void* arg, uint8_t* data, size_t len) {
  if (type == WS_EVT_CONNECT) { sendState(c); return; }
  if (type != WS_EVT_DATA) return;
  AwsFrameInfo* info = (AwsFrameInfo*)arg;
  if (!info->final || info->index != 0 || info->len != len || info->opcode != WS_TEXT) return;
  String m; m.reserve(len);
  for (size_t i = 0; i < len; i++) m += (char)data[i];
  String f[32]; int nf = 0, s = 0;
  while (nf < 32) { int p = m.indexOf(',', s); if (p < 0) { f[nf++] = m.substring(s); break; } f[nf++] = m.substring(s, p); s = p + 1; }
  auto I = [&](int i) -> long { return nf > i ? f[i].toInt() : 0; };
  switch (f[0][0]) {
    case 'c': {  // fader kênh: chạm vào thì giữ 5s rồi trượt về preset
      long ch = I(1) - 1; if (ch < 0 || ch > 511) break;
      uint8_t v = constrain(I(2), 0, 255);
      live[ch] = v;
      if (anyActive) { holdT[ch] = millis() + 5000; if (!holdT[ch]) holdT[ch] = 1; holdV[ch] = v; glideA[ch] = 0; }
      ws.textAll("c," + String(I(1)) + "," + String((int)v));
    } break;
    case 'm': master = constrain(I(1), 0, 255); ws.textAll("M," + String((int)master)); break;
    case 'v': nayRate = constrain(I(1), 0, 255); ws.textAll("V," + String((int)nayRate)); break;
    case 'b': blackout = I(1); ws.textAll("B," + String(blackout ? 1 : 0)); break;
    case 'f': fadeMs = I(1); ws.textAll("F," + String((int)fadeMs)); break;
    case 'r': chaseMs = max(500L, I(1)); plShuffle = I(2); if (chaseOn) { ws.textAll("K,1," + String((int)chaseMs) + "," + String(plShuffle ? 1 : 0)); } break;
    case 'k': setChase(I(1)); break;
    case 'y': setSync(I(1)); if (globalSync && !anyActive) triggerQuick(0); break;
    case 'e': micSens = constrain(I(1), 1, 100); micAgc = I(2) ? 1 : 0; if (I(3)) { Lock l; prefs.putUChar("sens", micSens); prefs.putUChar("agc", micAgc); } break;
    case 'E':
      if (nf >= 14) {
        s2l.bGain = constrain(I(1), 1, 100); s2l.tGain = constrain(I(2), 1, 100); s2l.bMode = constrain(I(3), 0, 3); s2l.tMode = constrain(I(4), 0, 3);
        s2l.fSpeed = constrain(I(5), 1, 100); s2l.floorL = constrain(I(6), 0, 100); s2l.cAmt = constrain(I(7), 0, 100);
        for (int i = 0; i < 3; i++) { s2l.bc[i] = constrain(I(8 + i), 0, 255); s2l.tc[i] = constrain(I(11 + i), 0, 255); }
        if (I(14)) saveBlob("s2l", &s2l, sizeof s2l);
        ws.textAll(tMsg());
      } break;
    case 'z': freezeAll(); memset(live, 0, 512); if (chaseOn) setChase(false); sendAll(); setQuick(-1); ws.textAll(wMsg()); break;
    case 'h': freezeAll(); if (chaseOn) setChase(false); setQuick(-1); ws.textAll(wMsg()); break;
    case 'J': locateMask = (uint8_t)constrain(I(1), 0, 255); ws.textAll("J," + String((int)locateMask)); break;
    case 'B': pbOp(I(1), I(2), I(3)); break;
    case 'C': {  // vòng tròn màu nhanh
      uint8_t r = constrain(I(1), 0, 255), g = constrain(I(2), 0, 255), b = constrain(I(3), 0, 255);
      bool keep = I(4);
      if (chaseOn) setChase(false);
      Layer& y = L[mainL];
      if (keep && !y.snap && y.sc.fx >= 1 && y.sc.fx < 30 && y.sc.fx != 1 && y.run) {
        LLock k; y.sc.pal = 0; y.sc.c[0] = r; y.sc.c[1] = g; y.sc.c[2] = b; y.sc.c[3] = 0; y.sc.c[4] = 0; y.sc.c[5] = 0; y.sc.c[6] = r; y.sc.c[7] = g; y.sc.c[8] = b;
      } else {
        Scene sc; memset(&sc, 0, sizeof sc); sc.fx = 1; sc.pal = 0; sc.speed = 100; sc.bri = 255; sc.mamp = 100; sc.gmask = 255;
        sc.c[0] = r; sc.c[1] = g; sc.c[2] = b;
        mainStart(sc, nullptr, -1, 0.25f);
      }
      setQuick(-1); ws.textAll(sceneMsg());
    } break;
    case 's':
      if (nf >= 20) {  // sửa scene của playback đang chọn
        LLock k; Layer& y = L[selL];
        Scene n; n.fx = I(1); n.pal = I(2); n.speed = I(3); n.inten = I(4); n.bri = I(5); n.opts = I(6); n.sync = I(7); n.move = I(8); n.mamp = I(9); n.gmask = I(10);
        for (int i = 0; i < 9; i++) n.c[i] = constrain(I(11 + i), 0, 255);
        if (n.fx != y.sc.fx || y.snap) layerReset(y);
        y.sc = n; y.snap = (n.fx == 0);
        if (n.fx && y.tgt < 0.01f) { y.tgt = 1; y.ramp = 0.2f; }
        if (chaseOn) { /* giữ playlist chạy, nhưng lần chuyển sau sẽ đè */ }
        ws.textAll(sceneMsg());
      } break;
    case 'p': if (chaseOn) setChase(false); mainPreset(I(1)); setQuick(-1); ws.textAll(sceneMsg()); break;
    case 'w': savePreset(I(1) == 255 ? -1 : (int)I(1), f[2]); break;
    case 'n': renamePreset(I(1), f[2]); break;
    case 'd': deletePreset(I(1)); break;
    case 'D': deleteAll(); break;
    case 'u': makeFactory(); ws.textAll(plMsg()); note("Đã khôi phục preset mẫu còn thiếu"); break;
    case 'l': if (I(1) >= 0 && I(1) < NPRESET && pOk[I(1)]) { pPl[I(1)] = I(2) ? 1 : 0; savePl(); ws.textAll(pMsg(I(1))); } break;
    case 'q': triggerQuick(I(1)); break;
    case 'a': assignQuick(I(1), I(2)); break;
    case 'o': setGpioFromMsg(f, nf); break;
    case 'g': setGroup(f, nf); break;
    case 'x': {
      RdmReq q; memset(&q, 0, sizeof q); q.op = I(1); hexUid(f[2], q.uid); q.val = I(3);
      strlcpy(q.text, f[4].c_str(), sizeof q.text);
      if (xQueueSend(rdmReqQ, &q, 0) != pdTRUE) c->text("R,Đang bận, thử lại sau");
    } break;
  }
}

// ======================= SETUP / LOOP =======================
void doAction(uint8_t act, uint8_t arg) {
  switch (act) {
    case 1: triggerQuick(arg); break;
    case 2: if (chaseOn) setChase(false); mainPreset(arg); setQuick(-1); ws.textAll(sceneMsg()); break;
    case 3: blackout = !blackout; ws.textAll("B," + String(blackout ? 1 : 0)); break;
    case 4: setSync(!globalSync); if (globalSync && !anyActive) triggerQuick(0); break;
    case 5: freezeAll(); if (chaseOn) setChase(false); setQuick(-1); ws.textAll(wMsg()); break;
    case 6: setChase(!chaseOn); break;
    case 8: locateMask = locateMask ? 0 : 255; ws.textAll("J," + String((int)locateMask)); break;
  }
}
void setup() {
  Serial.begin(115200);
  memset(live, 0, sizeof live);
  nvsMux = xSemaphoreCreateMutex(); layMux = xSemaphoreCreateRecursiveMutex();
  prefs.begin("dmx", false);
  LittleFS.begin(true);
  if (prefs.getBytesLength("qa") == 4) prefs.getBytes("qa", qa, 4);
  if (prefs.getBytesLength("grp") == sizeof grp) prefs.getBytes("grp", grp, sizeof grp);
  else { memset(grp, 0, sizeof grp); grp[0].start = 1; grp[0].count = 8; grp[0].fp = 8; grp[0].dim = 1; grp[0].r = 2; grp[0].g = 3; grp[0].b = 4; grp[0].stOn = 200; }
  if (prefs.getBytesLength("gp") == sizeof gcfg) prefs.getBytes("gp", &gcfg, sizeof gcfg); else defaultGpio();
  if (prefs.getBytesLength("s2l") == sizeof s2l) prefs.getBytes("s2l", &s2l, sizeof s2l);
  if (prefs.getBytesLength("pb") == sizeof pbPre) prefs.getBytes("pb", pbPre, sizeof pbPre);
  if (prefs.getBytesLength("pl") == NPRESET) prefs.getBytes("pl", pPl, NPRESET);
  micSens = prefs.getUChar("sens", 50); micAgc = prefs.getUChar("agc", 1);
  rebuildRoles();
  applyGpio();
  for (int l = 0; l < NPB; l++) { layerClear(L[l]); L[l].tgt = 0; L[l].cur = 0; L[l].ramp = 1.0f; }
  if (prefs.getUChar("fv", 0) != FAC_VER) {  // phiên bản mới: xóa preset cũ, tạo lại preset mẫu
    for (int i = 0; i < NPRESET; i++) LittleFS.remove(ppath(i));
    memset(pPl, 0, sizeof pPl);
    loadMeta(); makeFactory(); defaultPb();
    prefs.putUChar("fv", FAC_VER);
  } else loadMeta();
  for (int i = 0; i < 6; i++) if (pbPre[i] >= 0 && !loadLayer(i, pbPre[i])) pbPre[i] = -1;

  uint32_t id = (uint32_t)(ESP.getEfuseMac() >> 16);  // UID của bàn: 7FF0 (mã thử nghiệm) + số từ MAC
  myUid[0] = 0x7F; myUid[1] = 0xF0; myUid[2] = id >> 24; myUid[3] = id >> 16; myUid[4] = id >> 8; myUid[5] = id;
  rdmReqQ = xQueueCreate(4, sizeof(RdmReq));
  rdmResQ = xQueueCreate(48, sizeof(RdmMsg));

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  ws.onEvent(onWs);
  server.addHandler(&ws);
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* r) { r->send_P(200, "text/html", PAGE); });
  server.begin();

  xTaskCreatePinnedToCore(dmxTask, "dmx", 12288, nullptr, 3, nullptr, 1);
  xTaskCreatePinnedToCore(micTask, "mic", 8192, nullptr, 1, nullptr, 0);
}

void loop() {
  uint32_t now = millis();

  // Kết quả RDM -> web (tối đa 3 tin / vòng để không tràn hàng đợi WebSocket)
  RdmMsg m; for (int i = 0; i < 3 && xQueueReceive(rdmResQ, &m, 0) == pdTRUE; i++) ws.textAll(m.s);

  // Nút bấm theo cấu hình GPIO
  static bool prev[NBTN]; static uint32_t tPress[NBTN];
  bool fl = false;
  for (int i = 0; i < NBTN; i++) {
    if (gcfg.b[i].pin < 0 || !gcfg.b[i].act) { prev[i] = false; continue; }
    bool p = !digitalRead(gcfg.b[i].pin);
    if (gcfg.b[i].act == 7) { if (p) fl = true; }
    else if (p && !prev[i] && now - tPress[i] > 250) { tPress[i] = now; doAction(gcfg.b[i].act, gcfg.b[i].arg); }
    prev[i] = p;
  }
  flashOn = fl;

  // Engine 40 Hz
  static uint32_t lastFx = 0;
  if (now - lastFx >= 25) { lastFx = now; composeFrame(now); }

  // Fader / playback trượt mượt trên web (~12 Hz, chỉ gửi khi thay đổi)
  static uint32_t lastA = 0; static String lastW;
  if (now - lastA >= 80 && ws.count()) {
    lastA = now;
    if (memcmp(live, lastLive, 512)) { sendAll(); memcpy(lastLive, live, 512); }
    String w = wMsg(); if (w != lastW) { lastW = w; ws.textAll(w); }
  }

  // Mức âm thanh + BPM + bass/treble lên web
  static uint32_t lastL = 0;
  if (now - lastL > 100 && ws.count()) {
    lastL = now; char b[200];
    int o = snprintf(b, sizeof b, "L,%d,%d,%u,%d", (int)(aVol * 100), micOk ? (int)(60000.0f / micPeriod) : 0, (unsigned)beatCount, audioLive ? 1 : 0);
    for (int k = 0; k < 16; k++) o += snprintf(b + o, sizeof b - o, ",%d", (int)(aBand[k] * 99));
    snprintf(b + o, sizeof b - o, ",%d,%d", (int)(bEnv * 100), (int)(tEnv * 100));
    ws.textAll(b);
  }

  // Playlist: tự chuyển preset (chuyển mượt A/B)
  if (chaseOn && now >= nextStep) {
    int nx = nextPlaylist();
    if (nx >= 0) { chaseIdx = nx; mainPreset(nx); ws.textAll(sceneMsg()); }
    nextStep = now + chaseMs;
  }
  ws.cleanupClients();
  delay(5);
}
