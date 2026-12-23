#!/usr/bin/env node
/**
 * serve.js — HTTP + HTTPS-Server für die Flasher-Seiten
 *
 *   node serve.js
 *
 *   HTTP:  Port 8090
 *   HTTPS: Port 8443 (self-signed, fallback 8444) — Web Serial braucht HTTPS
 */
const http = require('http');
const https = require('https');
const fs = require('fs');
const path = require('path');
const { execSync } = require('child_process');

const DIR = __dirname;
const CERT_DIR = path.join(DIR, '.cert');

function ensureCert() {
  const key = path.join(CERT_DIR, 'key.pem');
  const crt = path.join(CERT_DIR, 'cert.pem');
  if (fs.existsSync(key) && fs.existsSync(crt)) return { key: fs.readFileSync(key), cert: fs.readFileSync(crt) };
  fs.mkdirSync(CERT_DIR, { recursive: true });
  execSync(`openssl req -x509 -newkey rsa:2048 -keyout ${key} -out ${crt} -days 3650 -nodes -subj "/CN=bms-collector.local"`, { stdio: 'pipe' });
  return { key: fs.readFileSync(key), cert: fs.readFileSync(crt) };
}

const TYPES = {
  '.html': 'text/html; charset=utf-8',
  '.bin': 'application/octet-stream',
  '.js': 'text/javascript',
  '.csv': 'text/csv',
  '.json': 'application/json',
};

function handler(req, res) {
  let p;
  try {
    p = decodeURIComponent((req.url || '/').split('?')[0]);
  } catch (e) {
    res.writeHead(400); return res.end('Bad request');
  }
  if (p === '/') p = '/bms-collector.html';
  const file = path.normalize(path.join(DIR, p));
  const rel = path.relative(DIR, file);
  if (!rel || rel.startsWith('..') || path.isAbsolute(rel) ||
      rel.split(path.sep).some(part => part.startsWith('.'))) {
    res.writeHead(403); return res.end('Forbidden');
  }
  fs.readFile(file, (err, data) => {
    if (err) { res.writeHead(404); return res.end('Not found: ' + p); }
    res.writeHead(200, { 'Content-Type': TYPES[path.extname(file)] || 'application/octet-stream' });
    res.end(data);
  });
}

const HTTP_PORT = parseInt(process.env.HTTP_PORT || '8090', 10);
const HTTPS_PORT = parseInt(process.env.HTTPS_PORT || '8443', 10);
const httpsPortExplicit = !!process.env.HTTPS_PORT;

http.createServer(handler).listen(HTTP_PORT, '0.0.0.0', () => {
  console.log('HTTP  auf 0.0.0.0:' + HTTP_PORT);
});

try {
  const { key, cert } = ensureCert();
  const httpsServer = https.createServer({ key, cert }, handler);
  const listenHttps = (port) => {
    httpsServer.listen(port, '0.0.0.0', () => {
      console.log('HTTPS auf 0.0.0.0:' + port + ' (self-signed) — Web Serial OK');
      console.log('Flasher: https://<server-ip>:' + port + '/bms-collector.html');
    });
  };
  httpsServer.on('error', (err) => {
    if (err.code === 'EADDRINUSE' && !httpsPortExplicit && HTTPS_PORT === 8443) {
      console.log('Port 8443 belegt, versuche 8444 …');
      listenHttps(8444);
    } else {
      console.error('HTTPS-Fehler:', err.message);
    }
  });
  listenHttps(HTTPS_PORT);
} catch (e) {
  console.error('HTTPS nicht verfügbar:', e.message);
}
