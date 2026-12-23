#!/usr/bin/env node
/**
 * make-flasher.js — erzeugt SELF-CONTAINED HTML-Flasher für BMS Collector
 *
 * Aufruf:
 *   node make-flasher.js [output.html]
 */
const fs = require('fs');
const path = require('path');

const bundleCandidates = [
  process.env.ESPTOOL_BUNDLE,
  path.join(__dirname, 'node_modules', 'esptool-js', 'bundle.js'),
  path.join(process.cwd(), 'node_modules', 'esptool-js', 'bundle.js'),
].filter(Boolean);
const bundlePath = bundleCandidates.find(p => fs.existsSync(p));
if (!bundlePath) {
  console.error('esptool-js bundle.js not found. Set ESPTOOL_BUNDLE or install esptool-js locally.');
  process.exit(1);
}
const ESPTOOL_BUNDLE_RAW = fs.readFileSync(bundlePath, 'utf8');

function bundleToGlobalScript(src) {
  const m = src.match(/export\s*\{([^}]+)\}/);
  if (!m) {
    // Already in global script format (e.g. extracted from an existing flasher)
    if (src.includes('globalThis.')) return src;
    throw new Error('Export-Statement nicht gefunden');
  }
  const pairs = m[1].split(',').map(s => s.trim()).filter(Boolean)
    .map(p => {
      const mm = p.match(/^\s*(\w+)\s+as\s+(\w+)\s*$/);
      if (!mm) throw new Error('Unerwartetes Export: ' + p);
      return { local: mm[1], exp: mm[2] };
    });
  const code = src.replace(m[0], '')
    + '\n' + pairs.map(p => `globalThis.${p.exp} = ${p.local};`).join('\n') + '\n';
  return code;
}
const BUNDLE = bundleToGlobalScript(ESPTOOL_BUNDLE_RAW);

const out = process.argv[2] || path.join(__dirname, 'bms-collector.html');
const title = 'BMS Collector';
const boardVariant = process.env.BMS_VARIANT || 'ESP32 (ESP-WROOM-32)';
const isC3 = /C3|S3/i.test(boardVariant);
const subtitle = `${boardVariant} — JBD BLE BMS Collector`;
const mergedPath0 = process.env.BMS_MERGED_BIN
  ? path.resolve(process.env.BMS_MERGED_BIN)
  : path.join(__dirname, 'bms-collector-merged.bin');
const mergedPath = mergedPath0;

// Build timestamp (from merged binary mtime)
const buildTime = new Date(fs.statSync(mergedPath0).mtime).toLocaleString('de-DE', { timeZone: 'Europe/Berlin' });

// Read firmware version (single source of truth: src/Version.h)
let version = '';
try {
  const vh = fs.readFileSync(path.join(__dirname, '..', 'src', 'Version.h'), 'utf8');
  const vm = vh.match(/BMS_COLLECTOR_VERSION\s+"([^"]+)"/);
  if (vm) version = vm[1];
} catch (e) {}

// Read changelog if present; show only the newest version entry in the flasher
const changelogPath = path.join(__dirname, 'CHANGELOG.txt');
const changelogRaw = fs.existsSync(changelogPath) ? fs.readFileSync(changelogPath, 'utf8').trim() : '';
let latestChanges = '';
if (changelogRaw) {
  const lines = changelogRaw.split(/\r?\n/);
  let idx = -1;
  for (let i = lines.length - 1; i >= 0; i--) {
    if (/^\s*(?:•|\*|-)?\s*v\d+(?:\.\d+)+\b/i.test(lines[i])) { idx = i; break; }
  }
  if (idx >= 0) latestChanges = lines.slice(idx).join('\n').trim();
  else latestChanges = lines[lines.length - 1];
  if (!version) {
    const vm = latestChanges.match(/v(\d+(?:\.\d+)+)/i);
    if (vm) version = vm[1];
  }
}
const versionHtml = version ? `v${escHtml(version)}` : 'dev';

// Read merged binary
const mergedBuf = fs.readFileSync(mergedPath);
const b64 = mergedBuf.toString('base64');
const size = mergedBuf.length;

// Third-party notices / license texts embedded into the standalone flasher page.
function escHtml(s) {
  return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
}
const noticePaths = [
  path.join(__dirname, '..', 'THIRD_PARTY_NOTICES.md'),
  path.join(__dirname, '..', 'LICENSE'),
  path.join(__dirname, '..', 'licenses', 'Apache-2.0.txt'),
  path.join(__dirname, '..', 'licenses', 'MIT.txt'),
  path.join(__dirname, '..', 'licenses', 'Zlib.txt'),
  path.join(__dirname, '..', 'licenses', 'LGPL-2.1.txt'),
];
let thirdPartyText = '';
for (const p of noticePaths) {
  if (fs.existsSync(p)) {
    thirdPartyText += '\n\n===== ' + path.relative(path.join(__dirname, '..'), p) + ' =====\n\n';
    thirdPartyText += fs.readFileSync(p, 'utf8').trim();
  }
}
const thirdPartyHtml = thirdPartyText
  ? `<details class="card" style="margin-top:16px">
      <summary style="cursor:pointer;font-weight:600">Third-party licenses &amp; notices</summary>
      <pre style="white-space:pre-wrap;font-size:.72rem;line-height:1.4;max-height:420px;overflow:auto;color:var(--dim);margin-top:12px">${escHtml(thirdPartyText)}</pre>
    </details>`
  : '';

let html = `<!DOCTYPE html>
<html lang="de">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${title} ${versionHtml} — Flasher</title>
<style>
  :root { --bg:#101418; --card:#1a2129; --fg:#e8eef4; --dim:#8b98a5; --acc:#3b82f6; --ok:#22c55e; --err:#ef4444; --warn:#eab308; }
  * { box-sizing: border-box; }
  body { margin:0; padding:24px; background:var(--bg); color:var(--fg);
         font-family: system-ui, -apple-system, 'Segoe UI', sans-serif; }
  .wrap { max-width: 760px; margin: 0 auto; }
  h1 { font-size: 1.5rem; margin: 0 0 4px; }
  .sub { color: var(--dim); margin-bottom: 20px; font-size: .95rem; }
  .card { background: var(--card); border-radius: 12px; padding: 18px 20px; margin-bottom: 16px; }
  .steps li { margin-bottom: 8px; line-height: 1.45; }
  button { background: var(--acc); border: 0; color: white; font-size: 1rem; padding: 12px 22px;
           border-radius: 8px; cursor: pointer; font-weight: 600; margin-right: 10px; }
  button:disabled { background: #334155; color: #94a3b8; cursor: not-allowed; }
  #log { background: #0a0e12; border-radius: 8px; padding: 12px; font-family: ui-monospace, monospace;
         font-size: .8rem; height: 260px; overflow-y: auto; white-space: pre-wrap; color: #c9d4de; margin-top: 14px; }
  .badge { display:inline-block; background:#233042; color:#9ecbff; border-radius:6px; padding:2px 8px;
           font-size:.75rem; font-family:ui-monospace,monospace; margin-right:6px; }
  .note { color: var(--warn); font-size:.85rem; margin-top: 10px; }
  .ok { color: var(--ok); font-weight: 600; }
  .err { color: var(--err); font-weight: 600; }
  table { border-collapse: collapse; font-size:.85rem; } td { padding: 3px 12px 3px 0; }
</style>
</head>
<body>
<div class="wrap">
  <h1>\u{1F504} ${title} <span class="badge" style="font-size:.85rem;vertical-align:middle">${versionHtml}</span> — Flasher</h1>
  <div class="sub">${subtitle}</div>

  <div class="card">
    <ol class="steps">
      <li>${isC3 ? 'ESP32-C3 SuperMini per <b>USB-C</b> anschließen (native USB-Serial/JTAG; ggf. BOOT halten, bis der Port erscheint).' : 'ESP32 Devkit per <b>USB</b> anschließen (CP2102/CH340 USB-Serial).'}</li>
      <li>Im Browser unten <b>"Port wählen"</b> klicken &amp; die USB-Serial-Schaltfläche auswählen.</li>
      <li><b>"Flashen"</b> klicken — nach ~30s ist der Flash fertig. Board startet automatisch neu.</li>
      <li>Nach dem Flash: Board verbindet sich mit WiFi (oder startet AP <b>BLEBMS</b>, Pass: <b>admin123</b>).</li>
    </ol>
    <table>
      <tr><td><b>Version:</b></td><td><span class="badge">${versionHtml}</span></td></tr>
      <tr><td><b>Target:</b></td><td><span class="badge">${escHtml(boardVariant)}</span></td></tr>
      <tr><td><b>Image:</b></td><td><span class="badge">${escHtml(path.basename(mergedPath))} @ 0x0</span></td></tr>
      <tr><td><b>Layout:</b></td><td>${isC3 ? 'Bootloader@0x0 + Partitions@0x8000 + App@0x10000' : '0xFF@0x0 + Bootloader@0x1000 + Partitions@0x8000 + App@0x10000'}</td></tr>
      <tr><td><b>Größe:</b></td><td>${(size/1024).toFixed(0)} KB (4MB Flash)</td></tr>
      <tr><td><b>Flash:</b></td><td>DIO / 80MHz / 4MB</td></tr>
      <tr><td><b>Build:</b></td><td><span class="badge">${buildTime}</span></td></tr>
    </table>
    ${latestChanges ? `<div style="margin-top:14px; padding:12px; background:#0d1117; border-radius:8px; font-size:.85rem; line-height:1.5; white-space:pre-wrap; border-left:3px solid var(--acc);"><b>Changes in ${versionHtml}:</b>\n${escHtml(latestChanges)}</div>` : ''}
    <div class="note" id="warn" style="display:none"></div>
    <label style="margin-top:12px; display:block; font-size:.9rem; color:var(--dim)">
      <input type="checkbox" id="chkErase" checked style="vertical-align:middle">
      Chip-Erase vor dem Flashen (loescht gesamten 4MB-Flash, dauert ~30s)
    </label>
    <div style="margin-top:14px">
      <button id="btnPort" disabled>Port wählen …</button>
      <button id="btnFlash" disabled>Flashen</button>
    </div>
    <div id="log"></div>
  </div>
  ${thirdPartyHtml}
</div>

<script>
/*esptool-js-bundle*/
</script>
<script>
const B64 = "${b64}";
const ADDR = 0x0;

function b64ToBytes(b64) {
  const bin = atob(b64);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}

const logEl = document.getElementById('log');
function log(msg, cls) {
  const line = document.createElement('div');
  if (cls) line.className = cls;
  line.textContent = '[' + new Date().toLocaleTimeString() + '] ' + msg;
  logEl.appendChild(line);
  logEl.scrollTop = logEl.scrollHeight;
}

const btnPort  = document.getElementById('btnPort');
const btnFlash = document.getElementById('btnFlash');

if (navigator.serial) {
  btnPort.disabled = false;
} else {
  document.getElementById('warn').style.display = 'block';
  document.getElementById('warn').textContent =
    'Dein Browser unterstützt Web Serial NICHT. Bitte Chrome oder Edge (>= 89) verwenden.';
  log('Web Serial nicht verfügbar — Chrome/Edge verwenden.', 'err');
}

let port = null;
const ESPLoader = globalThis.ESPLoader;
const Transport = globalThis.Transport;

btnPort.onclick = async () => {
  try {
    port = await navigator.serial.requestPort();
    btnPort.textContent = 'Port gewählt ✓';
    btnFlash.disabled = false;
    const v = (port.getInfo() || {}).usbVendorId;
    log('Port gewählt (USB-Vendor: ' + (v != null ? '0x' + v.toString(16) : 'n/a') + ')');
  } catch (e) { log('Port-Auswahl abgebrochen: ' + e.message, 'err'); }
};

btnFlash.onclick = async () => {
  btnFlash.disabled = true;
  btnPort.disabled = true;
  logEl.innerHTML = '';
  log('--- Flash-Beginn ---');
  try {
    const transport = new Transport(port, true);
    const loader = new ESPLoader({
      transport,
      baudrate: 921600,
      debugLogging: false,
      terminal: { clean() {}, writeLine: (d) => log(d), write: (d) => log(d) },
    });
    log('Verbinde (Board wird in den Boot-Loader gebracht)…');
    const chipName = await loader.main();
    log('Chip erkannt: ' + chipName, 'ok');

    const fileArray = [{ data: b64ToBytes(B64), address: ADDR }];
    log('Schreibe merged image (' + (fileArray[0].data.length/1024).toFixed(0) + ' KB)…');
    await loader.writeFlash({
      fileArray,
      flashMode: 'dio',
      flashFreq: '80m',
      flashSize: '4MB',
      eraseAll: document.getElementById('chkErase').checked,
      compress: true,
      reportProgress: (fi, written, total) => {
        log('  ' + ((written / total) * 100).toFixed(1) + '%');
      },
    });
    log('Geschrieben. Reset…', 'ok');
    await loader.after('hard_reset');
    log('=== FERTIG ===', 'ok');
    log('Board startet neu. WiFi: STA (gespeichert) oder AP "BLEBMS"/"admin123".', 'ok');
  } catch (e) {
    log('FEHLER: ' + (e && e.message ? e.message : String(e)), 'err');
    log('Tipp: BOOT-Taster HALTEN + EN/RST drücken (und BOOT loslassen) = manueller Download-Modus.', 'err');
  } finally {
    btnFlash.disabled = false;
    btnPort.disabled = false;
  }
};
</script>
</body>
</html>`;

html = html.replace('/*esptool-js-bundle*/', () => BUNDLE);

fs.writeFileSync(out, html);
const kb = (fs.statSync(out).size / 1024).toFixed(0);
console.log(`OK: ${out} (${kb} KB)`);
