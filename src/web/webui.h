#pragma once
// Embedded Web UI — single page, no external deps
#include "../Version.h"
const char webUiHtml[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>BMS Collector</title>
<style>
:root{
  --bg:#0b1220; --panel:#131d31; --panel2:#18243c; --border:#263652;
  --accent:#5aa9ff; --accent2:#7c5cff; --text:#e9f0fb; --muted:#8ea3c2;
  --ok:#2f9e66; --ok-bg:#123a2a; --warn:#d69e2e; --danger:#e05252;
}
*{box-sizing:border-box;margin:0;padding:0}
html{background:var(--bg)}
body{
  font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,Helvetica,Arial,sans-serif;
  background:radial-gradient(1100px 420px at 50% -180px,#16294a 0,var(--bg) 62%) fixed;
  color:var(--text);font-size:14px;line-height:1.45;min-height:100vh
}
.container{max-width:1040px;margin:0 auto;padding:18px 16px 40px}
header{
  position:sticky;top:0;z-index:20;display:flex;align-items:center;gap:10px;flex-wrap:wrap;
  padding:11px 18px;background:rgba(11,18,32,.86);border-bottom:1px solid var(--border);
  backdrop-filter:blur(12px)
}
.brand{display:flex;align-items:center;gap:9px;margin-right:auto}
.logo{width:26px;height:26px;border-radius:8px;background:linear-gradient(135deg,var(--accent),var(--accent2));
  display:flex;align-items:center;justify-content:center;font-size:14px;font-weight:800;color:#fff}
header h1{font-size:17px;font-weight:700;letter-spacing:.2px}
.ver{font-size:10px;font-weight:800;letter-spacing:.4px;color:var(--muted);background:var(--panel);
  border:1px solid var(--border);padding:2px 7px;border-radius:999px;font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace}
.device-name{font-size:12px;font-weight:700;color:var(--accent);background:rgba(90,169,255,.1);
  border:1px solid rgba(90,169,255,.35);padding:2px 8px;border-radius:999px;max-width:220px;
  overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.device-name:empty{display:none}
.badge{display:inline-flex;align-items:center;gap:5px;padding:3px 10px;border-radius:999px;
  font-size:11px;font-weight:700;text-transform:uppercase;letter-spacing:.4px;background:#33425b;color:#e6eefc}
.badge::before{content:'';width:6px;height:6px;border-radius:50%;background:currentColor;opacity:.9}
.badge-idle{background:#33425b;color:#d5e2f5}
.badge-scanning{background:#173b63;color:#8ec5ff}
.badge-connecting{background:#4a3712;color:#ffd479}
.badge-querying{background:#123a2a;color:#7ee2ae}
.badge-disconnecting{background:#4a1d24;color:#ff9da7}
.wifi-pill{font-size:12px;color:var(--muted);background:var(--panel);border:1px solid var(--border);
  padding:4px 10px;border-radius:999px;max-width:340px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.top-link{color:var(--accent);text-decoration:none;font-size:13px;padding:5px 9px;border-radius:7px;border:1px solid transparent}
.top-link:hover{background:var(--panel);border-color:var(--border)}
section{background:var(--panel);border:1px solid var(--border);border-radius:13px;padding:16px 18px;margin-bottom:16px;
  box-shadow:0 10px 30px rgba(0,0,0,.14)}
section h2{font-size:14px;margin-bottom:12px;color:var(--accent);font-weight:700;letter-spacing:.3px;text-transform:uppercase}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(145px,1fr));gap:10px}
.metric{background:var(--panel2);border:1px solid var(--border);border-radius:10px;padding:11px 8px;text-align:center;min-width:0}
.metric .val{font-size:21px;font-weight:750;color:#fff;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.metric .lbl{font-size:10px;color:var(--muted);margin-top:3px;text-transform:uppercase;letter-spacing:.5px}
.table-wrap{overflow-x:auto;margin:0 -4px;padding:0 4px}
table{width:100%;border-collapse:collapse;font-size:13px;min-width:560px}
th,td{padding:9px 9px;text-align:left;border-bottom:1px solid rgba(38,54,82,.72);vertical-align:middle}
th{color:var(--muted);font-weight:700;font-size:10px;text-transform:uppercase;letter-spacing:.6px;white-space:nowrap}
tbody tr{transition:background .12s ease;cursor:pointer}
tbody tr:hover{background:rgba(90,169,255,.055)}
tbody td.col-del,tbody td.col-query{cursor:default}
tr.row-active td{background:rgba(90,169,255,.09)}
.col-del{width:42px;text-align:center}
.col-query{width:132px;text-align:right;white-space:nowrap}
.col-rssi{width:54px;text-align:right;white-space:nowrap;font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;font-size:11px;color:#9db0cc}
.mac-cell{font-size:11px;color:#8ea3c2;font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;white-space:nowrap}
.name-cell{display:flex;align-items:center;gap:7px;cursor:pointer;min-width:150px}
.name-cell b{font-weight:650}
.proto-tag{display:inline-block;padding:1px 6px;border-radius:5px;font-size:9px;font-weight:800;letter-spacing:.5px;
  text-transform:uppercase;background:#1d2c47;color:#9db8dc;border:1px solid #2e466c;flex:0 0 auto}
.proto-tag.neey{background:#2c1f45;color:#cbb3ff;border-color:#4c3675}
.proto-tag.jk{background:#153a30;color:#8fe8c4;border-color:#286a58}
.proto-tag.daly{background:#3b2a17;color:#ffd08a;border-color:#6b4a26}
.proto-tag.seplos{background:#172f3d;color:#8fd8ff;border-color:#2a566e}
.proto-tag.seplos_v2{background:#1b3240;color:#9fe0d0;border-color:#315b66}
.proto-tag.pace{background:#32203d;color:#e0b3ff;border-color:#5a3a70}
.proto-tag.unknown{background:#232a33;color:#9aa7b4;border-color:#3a4756}
.btn-icon{border:none;background:transparent;color:#7e91ae;width:27px;height:27px;border-radius:7px;
  cursor:pointer;font-size:13px;line-height:1;display:inline-flex;align-items:center;justify-content:center;padding:0}
.btn-icon:hover{background:#4a1d24;color:#ff9da7}
.query-cell{display:flex;align-items:center;justify-content:flex-end;gap:5px;white-space:nowrap}
.q-status{display:inline-flex;align-items:center;justify-content:flex-end;gap:4px;min-width:0}
.q-toggle{display:inline-flex;align-items:center;margin-left:2px;cursor:pointer}
.q-toggle input{width:17px;height:17px;accent-color:var(--accent);cursor:pointer}
.q-badge{display:inline-flex;align-items:center;padding:2px 7px;border-radius:999px;font-size:10px;font-weight:800;line-height:1.4;letter-spacing:.2px}
.q-ok{background:var(--ok-bg);color:#73e0a8;border:1px solid #246b4b}
.q-active{background:#173b63;color:#8ec5ff;border:1px solid #2b629d;animation:pulse 1.3s ease-in-out infinite}
.q-fail{background:#3a1b20;color:#ff9da7;border:1px solid #6b2b36}
@keyframes pulse{0%,100%{opacity:1}50%{opacity:.45}}
.cells-grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(68px,1fr));gap:5px;margin-top:8px}
.cell{background:var(--panel2);border:1px solid var(--border);border-radius:7px;padding:6px 4px;text-align:center;font-size:12px}
.cell .v{font-weight:700;font-size:13px}
.cell .c{font-size:9px;color:var(--muted);margin-top:1px}
.cell .r{font-size:9px;color:#667b99;margin-top:1px}
.cell.bal{border-color:#b7791f;background:#2a2112}
.cell.bal .v{color:#f6c26b}
.protection-grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(155px,1fr));gap:5px;margin-top:8px}
.prot-item{font-size:12px;padding:5px 8px;border-radius:6px;border:1px solid transparent}
.prot-item.active{background:#3a1b20;color:#ffb3bb;font-weight:650;border-color:#6b2b36}
.prot-item.inactive{color:#5d7291;background:rgba(24,36,60,.45)}
input,select{background:#0f1829;border:1px solid var(--border);color:var(--text);padding:7px 10px;border-radius:7px;font-size:13px;width:100%}
input:focus{outline:none;border-color:var(--accent);box-shadow:0 0 0 2px rgba(90,169,255,.15)}
input[type=checkbox]{width:auto;margin:0;box-shadow:none}
label{font-size:11px;color:var(--muted);display:block;margin-bottom:4px;letter-spacing:.2px}
.btn{background:linear-gradient(180deg,#3f8fe8,#2f74c4);color:#fff;border:none;padding:8px 15px;border-radius:8px;font-size:13px;cursor:pointer;font-weight:650}
.btn:hover{filter:brightness(1.08)}
.btn:disabled{opacity:.55;cursor:default}
.btn-danger{background:linear-gradient(180deg,#d4535d,#b93a45)}
.btn-sm{padding:4px 9px;font-size:11px}
.form-row{display:flex;gap:10px;margin-top:9px;flex-wrap:wrap}
.form-row>*{flex:1;min-width:130px}
.tab-btn{padding:7px 13px;border:none;background:transparent;color:var(--muted);cursor:pointer;font-size:13px;
  border-bottom:2px solid transparent;font-weight:600}
.tab-btn.active{color:var(--accent);border-bottom-color:var(--accent)}
#wifi-results{margin-top:8px}
#wifi-results li{list-style:none;padding:5px 9px;font-size:12px;display:flex;justify-content:space-between;border-radius:6px}
#wifi-results li:hover{background:var(--panel2);cursor:pointer}
.hint{font-size:11px;color:var(--muted);margin-top:8px;line-height:1.5}
.diag-title{font-size:12px;color:var(--accent);margin:14px 0 4px;text-transform:uppercase;letter-spacing:.4px}
.diag-links{display:flex;gap:8px;flex-wrap:wrap;margin-top:8px}
.diag-links a.btn{display:inline-block;text-decoration:none;text-align:center}
.legend{display:flex;gap:10px;flex-wrap:wrap;align-items:center;margin-top:8px;font-size:11px;color:var(--muted)}
.legend .q-badge{font-size:9px;padding:1px 5px}
.hidden{display:none}
.detail-head{display:flex;align-items:center;gap:8px;flex-wrap:wrap;margin-bottom:8px}
.detail-head h2{margin:0}
.detail-head .close-detail{margin-left:auto}
.btn-ghost{background:transparent;border:1px solid var(--border);color:var(--muted)}
.btn-ghost:hover{background:var(--panel2);color:var(--text);filter:none}
@media(max-width:640px){
  header{padding:9px 12px}
  .container{padding:12px 10px 30px}
  section{padding:13px 12px;border-radius:11px}
  .wifi-pill{max-width:100%;order:5;width:100%;text-align:center}
  table{min-width:0}
  th,td{padding:8px 5px}
  .col-mac{display:none}
  .name-cell{min-width:0;flex-wrap:wrap;gap:4px}
  .col-del{width:30px}
  .col-query{width:94px}
  .col-rssi{width:44px;font-size:10px}
  .q-badge{padding:2px 5px;font-size:9px}
  .query-cell{gap:3px}
  .legend{gap:6px}
}
</style>
</head>
<body>
<header>
  <div class="brand"><span class="logo">B</span><h1>BMS Collector</h1><span class="device-name" id="device-name"></span><span class="ver" id="app-version">v)rawliteral" BMS_COLLECTOR_VERSION R"rawliteral(</span></div>
  <div><span class="badge" id="state-badge">--</span></div>
  <div class="wifi-pill" id="wifi-info">--</div>
  <a class="top-link" href="/log">&#128203; Log</a>
</header>
<div class="container">

<section>
  <h2>Status</h2>
  <div class="grid" style="margin-bottom:12px">
    <div class="metric"><div class="val" id="m-devices">0</div><div class="lbl">Devices</div></div>
    <div class="metric"><div class="val" id="m-enabled">0</div><div class="lbl">Querying</div></div>
    <div class="metric"><div class="val" id="m-scan">--</div><div class="lbl">Last Scan</div></div>
    <div class="metric"><div class="val" id="m-current-bms">--</div><div class="lbl">Active</div></div>
  </div>
  <button class="btn" onclick="forceScan()" style="width:100%">Scan for devices</button>
</section>

<section>
  <div style="display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap;margin-bottom:12px">
    <h2 style="margin-bottom:0">Devices</h2>
    <button class="btn btn-sm btn-danger" id="btn-unused" onclick="removeUnused()" disabled>Delete unused (0)</button>
  </div>
  <div class="table-wrap">
    <table id="bms-table">
      <thead>
        <tr>
          <th class="col-del" title="Remove permanently"></th>
          <th>Name</th>
          <th>Last Query</th>
          <th class="col-mac">MAC</th>
          <th class="col-rssi" title="Signal strength in dBm">RSSI</th>
          <th class="col-query">Query</th>
        </tr>
      </thead>
      <tbody id="bms-tbody"></tbody>
    </table>
  </div>
  <div class="form-row" style="margin-top:12px">
    <input id="new-mac" placeholder="AA:BB:CC:DD:EE:FF">
    <button class="btn" onclick="addMac()" style="width:auto;flex:0 0 auto;padding:7px 14px">+ Add MAC</button>
  </div>
  <div class="legend">
    <span><span class="q-badge q-active">Q</span> query running</span>
    <span><span class="q-badge q-ok">&#10003; OK</span> valid data received</span>
    <span><span class="q-badge q-fail">&#10007;</span> last query failed</span>
    <span>Checkbox = query &amp; persist</span>
  </div>
  <p class="hint">Click a device row to open its values in the Details panel below. Scanned devices are shown unchecked and are not persisted until checked. The X button removes a device permanently (including NVS).</p>
</section>

<section id="detail-section" class="hidden">
  <div class="detail-head">
    <h2 id="detail-title">Details</h2>
    <span id="detail-proto" class="proto-tag"></span>
    <button class="btn btn-sm btn-ghost close-detail" onclick="closeDetail()">Close</button>
  </div>
  <div id="detail-content"></div>
</section>

<section>
  <h2>Settings</h2>
  <div style="margin-bottom:14px;padding-bottom:12px;border-bottom:1px solid var(--border)">
    <label>Device Name</label>
    <div class="form-row" style="margin-top:0">
      <input id="dev-name" maxlength="32" placeholder="bms-collector">
      <button class="btn" style="flex:0 0 auto" onclick="saveDeviceName(this)">Save Name</button>
    </div>
    <div class="hint">Shown beside &ldquo;BMS Collector&rdquo; and advertised on the network as DHCP hostname and mDNS (<span id="dev-host">bms-collector.local</span>). Saving reconnects WiFi briefly to announce the new name.</div>
  </div>
  <div style="display:flex;gap:4px;margin-bottom:12px;flex-wrap:wrap;border-bottom:1px solid var(--border)">
    <button class="tab-btn active" onclick="showTab('wifi',this)">WiFi</button>
    <button class="tab-btn" onclick="showTab('intervals',this)">Intervals</button>
    <button class="tab-btn" onclick="showTab('mqtt',this)">MQTT</button>
    <button class="tab-btn" onclick="showTab('security',this)">Security</button>
  </div>
  <div id="tab-wifi">
    <div class="form-row">
      <div><label>SSID</label><input id="wifi-ssid"></div>
      <div><label>Password</label><input id="wifi-pw" type="password" placeholder="(unchanged)"></div>
    </div>
    <div class="form-row">
      <button class="btn" onclick="saveWifi(this)">Connect</button>
      <button class="btn" onclick="scanWifi(this)">Scan Networks</button>
    </div>
    <ul id="wifi-results"></ul>
  </div>
  <div id="tab-intervals" class="hidden">
    <div class="form-row">
      <div><label>Query Interval (sec)</label><input id="q-int" type="number" min="5" max="600"></div>
      <div>
        <label>Scan Interval (sec)</label>
        <input id="s-int" type="number" min="0" max="3600">
        <div class="hint" style="margin-top:4px;margin-bottom:0">Set 0 to disable automatic scanning; manual "Scan for devices" still works. Otherwise 10&ndash;3600 sec.</div>
      </div>
    </div>
    <div class="form-row"><button class="btn" onclick="saveIntervals(this)">Save</button></div>
  </div>
  <div id="tab-mqtt" class="hidden">
    <div class="form-row">
      <div><label>Broker</label><input id="mqtt-broker"></div>
      <div><label>Port</label><input id="mqtt-port" type="number" min="1" max="65535"></div>
    </div>
    <div class="form-row">
      <div><label>Portal ID</label><input id="mqtt-pid"></div>
      <div><label>Enabled</label><label style="padding-top:4px;display:flex;align-items:center;gap:6px"><input type="checkbox" id="mqtt-en"> Publish via MQTT</label></div>
    </div>
    <div class="form-row"><button class="btn" onclick="saveMqtt(this)">Save</button></div>
    <p class="hint">Publishes Venus OS battery topics <code>N/&lt;portal&gt;/battery/&lt;instance&gt;/{Soc,Dc/0/Voltage,Dc/0/Current,Dc/0/Power,Dc/0/Temperature,ConsumedAmphours,System/NrOfCellsPerBattery,System/MinCellVoltage,System/MaxCellVoltage,System/MinVoltageCellId,System/MaxVoltageCellId,Voltages/Sum,Voltages/Diff,Voltages/Cell1..N,Balances/Cell1..N}</code> on every query cycle. Neey balancers are not published as battery instances.</p>
    <div class="hint" id="mqtt-status" style="margin-top:4px;margin-bottom:0">MQTT: —</div>
  </div>
  <div id="tab-security" class="hidden">
    <div class="form-row">
      <div><label>Web Username</label><input id="web-user" autocomplete="username"></div>
      <div><label>Web Password (optional)</label><input id="web-pw" type="password" autocomplete="new-password" placeholder="(unchanged)"></div>
    </div>
    <p class="hint">If a password is set, HTTP Basic Auth is required for the Web UI and API. Default: open (no password).</p>
    <div class="form-row">
      <button class="btn" onclick="saveSecurity(this)">Save</button>
      <button class="btn btn-danger" onclick="clearWebAuth(this)">Disable Auth</button>
    </div>
  </div>
</section>

</div>

<script>
let selectedMac = null;
let bmsData = [];
let lastBmsList = [];
let tableSig = '';

function esc(s) {
  return String(s == null ? '' : s).replace(/[&<>"']/g, c => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'
  }[c]));
}

async function api(path, method = 'GET', body = null) {
  if (method === 'POST' && body) {
    let params = new URLSearchParams();
    for (let k in body) params.append(k, body[k]);
    let r = await fetch(path, {method: 'POST', body: params});
    let text = await r.text();
    if (!r.ok) throw new Error(text || ('HTTP ' + r.status));
    return text;
  }
  let r = await fetch(path);
  if (!r.ok) throw new Error('HTTP ' + r.status);
  return r.json();
}

function protoTag(proto) {
  let p = String(proto || 'unknown').toLowerCase();
  let known = ['neey','jk','daly','seplos','seplos_v2','pace','jbd','unknown'];
  let cls = known.includes(p) ? p : '';
  return `<span class="proto-tag ${cls}">${esc(p)}</span>`;
}

async function refreshStatus() {
  try {
    let s = await api('/api/status');
    if (s.version) {
      let ve = document.getElementById('app-version');
      if (ve) ve.textContent = 'v' + s.version;
    }
    if (s.deviceName || s.hostname) {
      let de = document.getElementById('device-name');
      if (de) de.textContent = s.deviceName || s.hostname;
    }
    bmsData = s.devices || [];
    let b = document.getElementById('state-badge');
    b.textContent = s.state;
    b.className = 'badge badge-' + String(s.state).toLowerCase();
    let wifiText = s.wifi.mode === 'sta'
      ? s.wifi.ssid + ' · ' + s.wifi.ip
      : 'AP ' + s.wifi.ssid + ' · ' + s.wifi.ip;
    if (s.wifi.connecting) wifiText += ' (connecting...)';
    if (s.wifi.error) wifiText += ' — ' + s.wifi.error;
    document.getElementById('wifi-info').textContent = wifiText;
    if (s.mqtt) {
      let mq = s.mqtt;
      let mt;
      if (!mq.enabled) mt = 'MQTT: disabled';
      else if (mq.connected) mt = 'MQTT: connected to ' + mq.broker + ':' + mq.port + ' · portal ' + mq.portalId + ' · published ' + (mq.published || 0);
      else mt = 'MQTT: not connected' + (mq.error ? ' — ' + mq.error : '');
      let mel = document.getElementById('mqtt-status');
      if (mel) mel.textContent = mt;
    }
    document.getElementById('m-devices').textContent = bmsData.length;
    document.getElementById('m-enabled').textContent = bmsData.filter(d => d.enabled).length;
    let unused = bmsData.filter(d => !d.enabled).length;
    let ub = document.getElementById('btn-unused');
    if (ub) {
      ub.textContent = 'Delete unused (' + unused + ')';
      ub.disabled = unused === 0;
    }
    document.getElementById('m-scan').textContent = s.lastScan || '--';
    let active = bmsData.find(d => d.querying);
    document.getElementById('m-current-bms').textContent = active ? active.name : '--';
    renderTable(bmsData);
    if (selectedMac && !bmsData.some(d => d.mac === selectedMac)) {
      selectedMac = null;
      document.getElementById('detail-section').classList.add('hidden');
    }
  } catch (e) { console.error('status', e); }
}

function renderTable(devs) {
  let sig = String(selectedMac) + ';' + devs.map(d => [d.mac, d.name, d.protocol, d.enabled, d.online, d.queryOk,
    d.querying, d.lastQuery, d.known, d.rssi].join('|')).join(';');
  if (sig === tableSig) return;
  tableSig = sig;
  lastBmsList = devs;
  let tbody = document.getElementById('bms-tbody');
  if (!devs.length) {
    tbody.innerHTML = '<tr><td colspan="6" style="color:#5d7291;font-size:12px;padding:16px;text-align:center">No devices yet. Add a MAC or start a scan.</td></tr>';
    return;
  }
  let rows = devs.map(d => {
    const mac = esc(d.mac);
    const proto = String(d.protocol || 'unknown').toLowerCase();
    const isActive = d.mac === selectedMac;
    let badges = '';
    if (d.querying) badges += '<span class="q-badge q-active" title="Currently querying">Q</span>';
    if (d.queryOk) {
      badges += '<span class="q-badge q-ok" title="Last query returned valid data">&#10003; OK</span>';
    } else if (d.lastQuery && d.lastQuery !== '--:--:--' && !d.querying) {
      badges += '<span class="q-badge q-fail" title="Last query failed">&#10007;</span>';
    }
    return `<tr class="${isActive ? 'row-active' : ''}" data-mac="${mac}">
      <td class="col-del"><button class="btn-icon" title="Remove permanently" aria-label="Remove ${mac}" onclick="removeMac('${mac}')">&#10005;</button></td>
      <td><div class="name-cell"><b>${esc(d.name || d.mac.substring(0, 8))}</b>${protoTag(proto)}</div></td>
      <td style="white-space:nowrap;color:${d.lastQuery && d.lastQuery !== '--:--:--' ? 'var(--text)' : 'var(--muted)'}">${esc(d.lastQuery || '--')}</td>
      <td class="mac-cell col-mac">${mac}</td>
      <td class="col-rssi" title="${d.rssi != null ? 'RSSI ' + esc(d.rssi) + ' dBm' : 'No RSSI yet (scan to update)'}">${d.rssi != null ? esc(d.rssi) : '--'}</td>
      <td class="col-query"><div class="query-cell">
        <span class="q-status">${badges}</span>
        <label class="q-toggle" title="Query and persist this device"><input type="checkbox" ${d.enabled ? 'checked' : ''} onchange="toggleMac('${mac}')" aria-label="Query ${mac}"></label>
      </div></td>
    </tr>`;
  }).join('');
  tbody.innerHTML = rows;
  tbody.querySelectorAll('tr[data-mac]').forEach(tr => {
    tr.addEventListener('click', ev => {
      if (ev.target.closest('button,input,label')) return;
      selectBms(tr.dataset.mac);
    });
  });
}

async function selectBms(mac, scroll = true) {
  selectedMac = mac;
  try {
    let list = await api('/api/bms');
    let d = list.find(b => b.mac === mac);
    if (d) {
      renderDetail(d);
      if (scroll) {
        document.getElementById('detail-section').scrollIntoView({behavior: 'smooth', block: 'start'});
      }
    }
  } catch (e) { console.error('bms', e); }
  refreshStatus();
}

function closeDetail() {
  selectedMac = null;
  document.getElementById('detail-section').classList.add('hidden');
  tableSig = '';
  refreshStatus();
}

function metric(val, lbl) {
  return `<div class="metric"><div class="val">${esc(val)}</div><div class="lbl">${esc(lbl)}</div></div>`;
}

const NEEY_STATUS = ['Unknown','Wrong cell count','AcqLine Res test','AcqLine Res exceed',
  'Systest Completed','Balancing','Balancing finished','Low voltage','System Overtemp',
  'Host fails','Low battery voltage','Temp too high','Self-test completed'];

function diagHtml(d, proto) {
  if (proto !== 'unknown') return '';
  if (!d.adv && (d.rssi === undefined || d.rssi === null) && !d.addrType) return '';
  let h = '<h3 class="diag-title">Advertisement</h3>';
  let meta = [];
  if (d.rssi !== undefined && d.rssi !== null) meta.push('RSSI ' + esc(d.rssi) + ' dBm');
  if (d.addrType) meta.push('Address ' + esc(d.addrType));
  if (meta.length) h += '<p class="hint" style="margin-top:4px">' + meta.join(' · ') + '</p>';
  if (d.adv) {
    const advHex = String(d.adv);
    const dec = 'https://simpleble.org/tools/ble-advertisement-decoder#data=' + encodeURIComponent(advHex);
    const macLookup = 'https://maclookup.app/search/result?mac=' + encodeURIComponent(d.mac || '');
    h += '<p class="hint" style="margin-top:6px;word-break:break-all;font-family:ui-monospace,SFMono-Regular,Menlo,monospace">ADV: ' + esc(advHex) + '</p>';
    h += '<div class="diag-links">' +
      '<a class="btn btn-sm" href="' + dec + '" target="_blank" rel="noopener">Decode ADV (SimpleBLE)</a>' +
      '<a class="btn btn-sm btn-ghost" href="' + macLookup + '" target="_blank" rel="noopener">Lookup MAC vendor</a>' +
      '</div>';
    h += '<p class="hint">Decoding and vendor lookup happen on the linked site; the ESP stores no manufacturer database.</p>';
  }
  return h;
}

function renderDetail(d) {
  let sec = document.getElementById('detail-section');
  sec.classList.remove('hidden');
  document.getElementById('detail-title').textContent = d.name || d.mac;
  let proto = String(d.protocol || 'unknown').toLowerCase();
  let ptag = document.getElementById('detail-proto');
  ptag.textContent = proto;
  let knownProto = ['neey','jk','daly','seplos','seplos_v2','pace','jbd','unknown'].includes(proto);
  ptag.className = 'proto-tag' + (knownProto ? ' ' + proto : '');
  let diag = diagHtml(d, proto);
  if (!d.valid) {
    document.getElementById('detail-content').innerHTML = diag + '<p style="color:var(--muted);font-size:13px">No data yet (waiting for first successful query...)</p>';
    return;
  }
  let html = '<p style="font-size:11px;color:var(--muted);margin-bottom:10px">Last update: ' + esc(d.lastUpdate || '--') + '</p>';
  html += '<div class="grid" style="margin-bottom:14px">';
  if (proto === 'neey') {
    let st = NEEY_STATUS[d.operationStatus] || ('Status ' + d.operationStatus);
    html += metric(Number(d.voltage || 0).toFixed(2) + ' V', 'Total Voltage');
    html += metric(Number(d.deltaCellVoltage || 0).toFixed(3) + ' V', 'Cell Delta');
    html += metric(Number(d.avgCellVoltage || 0).toFixed(3) + ' V', 'Avg Cell');
    html += metric(Number(d.temperature || 0).toFixed(1) + ' °C', 'Temp 1');
    html += metric(Number(d.temperature2 || 0).toFixed(1) + ' °C', 'Temp 2');
    html += metric((d.numCells || 0) + 'S', 'Cells');
    html += metric(d.balancingActive ? 'ON' : 'OFF', 'Balancing');
    html += metric(Number(d.balancingCurrent || 0).toFixed(2) + ' A', 'Bal Current');
    html += metric(st, 'Status');
  } else {
    html += metric(Number(d.voltage || 0).toFixed(2) + ' V', 'Voltage');
    html += metric(Number(d.current || 0).toFixed(2) + ' A', 'Current');
    html += metric((d.soc || 0) + ' %', 'SOC');
    html += metric(Number(d.capacityRemaining || 0).toFixed(2) + ' Ah', 'Capacity');
    html += metric(d.cycleCount || 0, 'Cycles');
    html += metric(Number(d.temperature || 0).toFixed(1) + ' °C', 'Temp');
    html += metric((d.numCells || 0) + 'S', 'Cells');
  }
  html += '</div>';

  if (proto !== 'neey' && d.mosfet) {
    html += `<p style="font-size:12px;color:var(--muted);margin-bottom:8px">
      MOSFET: Charge ${d.mosfet.charge ? 'ON' : 'off'} · Discharge ${d.mosfet.discharge ? 'ON' : 'off'}
    </p>`;
  }

  if (d.cellVoltages && d.cellVoltages.length > 0) {
    html += '<h3 style="font-size:12px;color:var(--accent);margin:12px 0 4px;text-transform:uppercase;letter-spacing:.4px">Cell Voltages</h3>';
    html += '<div class="cells-grid">';
    d.cellVoltages.forEach((v, i) => {
      let bal = d.balancing && d.balancing[i] ? ' bal' : '';
      let r = d.cellResistances ? d.cellResistances[i] : 0;
      let rHtml = ((proto === 'neey' || proto === 'jk') && r > 0)
        ? `<div class="r">${Number(r).toFixed(3)} m\u03A9</div>` : '';
      html += `<div class="cell${bal}" title="Cell ${i + 1}${r > 0 ? ' · R=' + Number(r).toFixed(3) + ' m\u03A9' : ''}">
        <div class="v">${Number(v).toFixed(3)}</div>
        <div class="c">Cell ${i + 1}${bal ? ' \u26A1' : ''}</div>${rHtml}</div>`;
    });
    html += '</div>';
  }

  let prot = d.protection || {};
  let protItems;
  if (proto === 'neey') {
    protItems = [
      ['Cell OV', prot.cellOV], ['Cell UV', prot.cellUV],
      ['Line Resistance', prot.lineResistance], ['Over Temp', prot.overTemperature],
      ['Charge Fault', prot.chargingFault], ['Discharge Fault', prot.dischargingFault],
      ['Cell Detect', prot.cellDetectionFailed], ['Polarity Error', prot.polarityError],
      ['Comm Error', prot.commError]
    ];
  } else {
    protItems = [
      ['Cell OV', prot.cellOV], ['Cell UV', prot.cellUV],
      ['Pack OV', prot.packOV], ['Pack UV', prot.packUV],
      ['Chg OverTemp', prot.chgOverTemp], ['Chg UnderTemp', prot.chgUnderTemp],
      ['Dsg OverTemp', prot.dsgOverTemp], ['Dsg UnderTemp', prot.dsgUnderTemp],
      ['Chg OverCur', prot.chgOverCur], ['Dsg OverCur', prot.dsgOverCur],
      ['Short Circuit', prot.shortCircuit], ['AFE Error', prot.afeError],
      ['Software Lock', prot.softwareLock]
    ];
  }
  html += '<h3 style="font-size:12px;color:var(--accent);margin:14px 0 4px;text-transform:uppercase;letter-spacing:.4px">Faults &amp; Protection</h3>';
  html += '<div class="protection-grid">';
  protItems.forEach(([label, active]) => {
    let cls = active ? 'prot-item active' : 'prot-item inactive';
    html += `<div class="${cls}">${active ? '\u26A0' : '\u00B7'} ${esc(label)}</div>`;
  });
  html += '</div>';
  html += diag;
  document.getElementById('detail-content').innerHTML = html;
}

function showTab(id, btn) {
  ['wifi', 'intervals', 'mqtt', 'security'].forEach(t =>
    document.getElementById('tab-' + t).classList.add('hidden'));
  document.getElementById('tab-' + id).classList.remove('hidden');
  document.querySelectorAll('.tab-btn').forEach(b => b.classList.remove('active'));
  btn.classList.add('active');
}

async function loadConfig() {
  try {
    let c = await api('/api/config');
    document.getElementById('dev-name').value = c.deviceName || '';
    let dh = document.getElementById('dev-host');
    if (dh) dh.textContent = (c.hostname || 'bms-collector') + '.local';
    document.getElementById('wifi-ssid').value = c.wifiSsid || '';
    let pw = document.getElementById('wifi-pw');
    pw.value = '';
    pw.placeholder = c.wifiPasswordSet ? '(unchanged)' : '(none)';
    document.getElementById('q-int').value = c.queryIntervalSec;
    document.getElementById('s-int').value = c.scanIntervalSec;
    document.getElementById('mqtt-broker').value = c.mqttBroker || '';
    document.getElementById('mqtt-port').value = c.mqttPort || 1883;
    document.getElementById('mqtt-pid').value = c.mqttPortalId || 'venus';
    document.getElementById('mqtt-en').checked = !!c.mqttEnabled;
    document.getElementById('web-user').value = c.webUser || 'admin';
    let wp = document.getElementById('web-pw');
    wp.value = '';
    wp.placeholder = c.webAuthEnabled ? '(unchanged)' : '(none)';
  } catch (e) { console.error('config', e); }
}

async function saveDeviceName(btn) {
  let name = document.getElementById('dev-name').value.trim();
  if (!name) { alert('Please enter a device name'); return; }
  let old = btn.textContent;
  btn.disabled = true;
  btn.textContent = 'Saving...';
  try {
    await api('/api/config', 'POST', {deviceName: name});
    await loadConfig();
    refreshStatus();
    alert('Saved. The device reconnects to WiFi briefly to announce the new name.');
  } catch (e) { alert('Error: ' + e.message); }
  btn.disabled = false;
  btn.textContent = old;
}

async function saveWifi(btn) {
  let body = {
    ssid: document.getElementById('wifi-ssid').value.trim(),
    password: document.getElementById('wifi-pw').value
  };
  let old = btn.textContent;
  btn.disabled = true;
  btn.textContent = 'Connecting...';
  try {
    await api('/api/wifi/connect', 'POST', body);
    alert('Connection attempt started. If successful, the AP turns off and the device is reachable via the new IP.');
  } catch (e) {
    alert('Error: ' + e.message);
  }
  btn.disabled = false;
  btn.textContent = old;
}

function renderWifiList(networks) {
  let ul = document.getElementById('wifi-results');
  ul.innerHTML = '';
  networks.forEach(w => {
    let li = document.createElement('li');
    let s1 = document.createElement('span');
    s1.textContent = w.ssid;
    let s2 = document.createElement('span');
    s2.textContent = w.rssi + ' dBm';
    li.appendChild(s1);
    li.appendChild(s2);
    li.onclick = () => { document.getElementById('wifi-ssid').value = w.ssid; };
    ul.appendChild(li);
  });
}

async function scanWifi(btn) {
  let ul = document.getElementById('wifi-results');
  let old = btn.textContent;
  btn.disabled = true;
  btn.textContent = 'Scanning...';
  ul.innerHTML = '<li>Scanning...</li>';
  try {
    let networks = [];
    for (let tries = 0; tries < 12; tries++) {
      let data = await api('/api/wifi/scan');
      if (Array.isArray(data)) {
        networks = data;
        break;
      }
      networks = data.networks || [];
      renderWifiList(networks);
      if (!data.scanning) break;
      await new Promise(r => setTimeout(r, 1500));
    }
    renderWifiList(networks);
  } catch (e) {
    ul.innerHTML = '<li>Scan failed: ' + esc(e.message) + '</li>';
  }
  btn.disabled = false;
  btn.textContent = old;
}

async function saveIntervals(btn) {
  let q = Math.min(600, Math.max(5, parseInt(document.getElementById('q-int').value) || 30));
  let sraw = parseInt(document.getElementById('s-int').value);
  let s = isNaN(sraw) ? 300 : (sraw <= 0 ? 0 : Math.min(3600, Math.max(10, sraw)));
  document.getElementById('q-int').value = q;
  document.getElementById('s-int').value = s;
  try {
    await api('/api/config', 'POST', {queryIntervalSec: q, scanIntervalSec: s});
    alert('Saved');
  } catch (e) { alert('Error: ' + e.message); }
}

async function saveMqtt(btn) {
  let body = {
    mqttEnabled: document.getElementById('mqtt-en').checked,
    mqttBroker: document.getElementById('mqtt-broker').value,
    mqttPort: parseInt(document.getElementById('mqtt-port').value) || 1883,
    mqttPortalId: document.getElementById('mqtt-pid').value
  };
  try {
    await api('/api/config', 'POST', body);
    alert('Saved');
  } catch (e) { alert('Error: ' + e.message); }
}

async function saveSecurity(btn) {
  let body = {webUser: document.getElementById('web-user').value.trim() || 'admin'};
  let pw = document.getElementById('web-pw').value;
  if (pw.length > 0) body.webPassword = pw;
  try {
    await api('/api/config', 'POST', body);
    document.getElementById('web-pw').value = '';
    alert('Saved. If a password is set, the browser will ask for credentials.');
    loadConfig();
  } catch (e) { alert('Error: ' + e.message); }
}

async function clearWebAuth(btn) {
  let body = {webUser: document.getElementById('web-user').value.trim() || 'admin',
              webPasswordClear: 'true'};
  try {
    await api('/api/config', 'POST', body);
    alert('Authentication disabled');
    loadConfig();
  } catch (e) { alert('Error: ' + e.message); }
}

function forceScan() {
  fetch('/api/scan', {method: 'POST'}).then(() => refreshStatus());
}

function addMac() {
  const mac = document.getElementById('new-mac').value.trim().toLowerCase();
  if (!mac) return;
  fetch('/api/macs/add', {
    method: 'POST',
    headers: {'Content-Type': 'application/x-www-form-urlencoded'},
    body: 'mac=' + encodeURIComponent(mac)
  }).then(async r => {
    let t = await r.text();
    alert(t);
    if (r.ok && t === 'OK') {
      document.getElementById('new-mac').value = '';
      refreshStatus();
    }
  });
}

function removeMac(mac) {
  if (!confirm('Remove ' + mac + ' permanently?')) return;
  fetch('/api/macs/remove', {
    method: 'POST',
    headers: {'Content-Type': 'application/x-www-form-urlencoded'},
    body: 'mac=' + encodeURIComponent(mac)
  }).then(() => refreshStatus());
}

function toggleMac(mac) {
  fetch('/api/macs/toggle', {
    method: 'POST',
    headers: {'Content-Type': 'application/x-www-form-urlencoded'},
    body: 'mac=' + encodeURIComponent(mac)
  }).then(() => refreshStatus());
}

async function removeUnused() {
  const n = bmsData.filter(d => !d.enabled).length;
  if (!n) return;
  if (!confirm('Delete ' + n + ' unused device(s) permanently?')) return;
  try {
    let r = await fetch('/api/macs/remove-unused', {method: 'POST'});
    if (!r.ok) throw new Error(await r.text());
    tableSig = '';
    await refreshStatus();
  } catch (e) { alert('Error: ' + e.message); }
}

// Auto-refresh
setInterval(refreshStatus, 3000);
setInterval(() => { if (selectedMac) selectBms(selectedMac, false); }, 10000);
refreshStatus();
loadConfig();
</script>
</body>
</html>
)rawliteral";
