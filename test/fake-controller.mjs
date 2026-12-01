// Fake controller for trying the web page without hardware.
//   node test/fake-controller.mjs   ->  http://localhost:8095   (PIN after setting one: yours)
// Also serves _site at /flasher/ if it exists, and uses it for "Check for updates".
// Test switches: /fake?temp=27  /fake?state=fault  /fake?rollback=1
// It copies the API, not the firmware's control rules (test_control.cpp covers those).
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '..');
const site = path.join(root, '_site');
const PORT = 8095, MARK = 'LASER-CHILLER-FW';
let boot = Date.now() - 90000e3, fw = '1.0.0-dev', confirmAt = 0, down = 0, pin = '', rollback = false;
let next = null, forced = {};
const settings = {enabled: true, setpoint: 20, band: .5, offset: 0, lowCutoff: 16, alarmHigh: 25, minOn: 120, minOff: 180, fanOverrun: 120, logEvery: 60};

// 25 hours of made-up history: idle overnight, a laser session, a restart and a sensor dropout.
const history = Buffer.alloc(1500 * 8);
let temp = 20.2, on = false;
for (let i = 0; i < 1500; i++) {
  const laser = i > 1150 && i < 1270;
  if (temp >= 20.5) on = true; else if (temp <= 19.5) on = false;
  temp += .006 + (laser ? .045 : 0) - (on ? .022 : 0);
  const t = Math.floor(Date.now() / 1000) - (1499 - i) * 60;
  history.writeUInt32LE(t, i * 8);
  history.writeInt16LE(i > 600 && i < 620 ? -32768 : Math.round(temp * 16) / 16 * 100 | 0, i * 8 + 4);
  history[i * 8 + 6] = on ? 100 : 0;
  history[i * 8 + 7] = i === 0 || i === 900 ? 1 : 0;
}

const body = req => new Promise(r => { const c = []; req.on('data', d => c.push(d)); req.on('end', () => r(Buffer.concat(c))); });

http.createServer(async (req, res) => {
  const url = new URL(req.url, 'http://localhost');
  const send = (code, data, type = 'text/plain') => { res.writeHead(code, {'Content-Type': type, 'Cache-Control': 'no-store'}); res.end(data); };
  const data = await body(req);

  if (url.pathname.startsWith('/flasher/')) {
    const f = path.join(site, path.basename(url.pathname) || 'index.html');
    const file = url.pathname === '/flasher/' ? path.join(site, 'index.html') : f;
    if (!fs.existsSync(file)) return send(404, 'Not found');
    return send(200, fs.readFileSync(file), file.endsWith('.html') ? 'text/html' : file.endsWith('.json') ? 'application/json' : 'application/octet-stream');
  }
  if (url.pathname === '/fake') {
    forced = {};
    if (url.searchParams.has('temp')) forced.temp = +url.searchParams.get('temp');
    if (url.searchParams.has('state')) forced.state = url.searchParams.get('state');
    rollback = url.searchParams.has('rollback');
    return send(200, 'ok');
  }
  if (Date.now() < down) return req.socket.destroy();
  if (next && confirmAt && Date.now() > confirmAt) {
    if (rollback) { fw = next.old; boot = Date.now(); }
    next = null; confirmAt = 0;
  }
  if (url.pathname === '/') return send(200, fs.readFileSync(path.join(root, 'firmware/web/index.html')), 'text/html');
  if (url.pathname === '/api/history') return send(200, history, 'application/octet-stream');
  if (url.pathname === '/api/status') {
    const t = forced.state === 'fault' ? null : forced.temp ?? temp + settings.offset;
    return send(200, JSON.stringify({
      temp: t, raw: t === null ? null : t - settings.offset,
      state: forced.state || (settings.enabled ? (on ? 'cooling' : 'idle') : 'off'),
      cooler: !forced.state && settings.enabled && on, fan: !forced.state && settings.enabled && on,
      wait: 75, uptime: Math.floor((Date.now() - boot) / 1000), clock: true, ssid: 'Test "WiFi"', ip: '192.168.1.50', rssi: -58,
      pinSet: !!pin, fw, updateUrl: `http://localhost:${PORT}/flasher/`, confirmed: !confirmAt, settings
    }), 'application/json');
  }
  if (req.method !== 'POST') return send(404, 'Not found');

  if (!req.headers['x-chiller']) return send(403, 'Request blocked.');
  if (url.pathname === '/api/update' && !pin) return send(403, 'Set a PIN first.');
  if (pin && req.headers['x-pin'] !== pin) return send(403, 'Wrong PIN.');
  if (url.pathname === '/api/update') {
    if (!data.includes(MARK)) return send(400, "That file isn't Laser Chiller firmware.");
    next = {old: fw};
    const m = data.toString('latin1').match(/laser-chiller-fake|\b1\.0\.\d+(-\w+)?\0/);
    fw = m ? m[0].replace('\0', '') : fw;
    send(200, 'Installed. Restarting.');
    down = Date.now() + 5000; boot = Date.now() + 4000; confirmAt = Date.now() + 12000;
    return;
  }
  const args = new URLSearchParams(data.toString());
  if (url.pathname === '/api/pin') { pin = args.get('pin'); return send(200, 'PIN saved.'); }
  if (url.pathname === '/api/settings') {
    console.log('settings', args.toString());
    const s = {...settings};
    for (const [k, v] of args) s[k] = k === 'enabled' ? v === '1' : +v;
    if (s.lowCutoff >= s.setpoint - s.band) return send(400, 'Low cutoff must be below target minus tolerance.');
    Object.assign(settings, s);
    return send(200, 'Saved.');
  }
  if (url.pathname === '/api/test') return send(200, 'Cooler on for 30 seconds.');
  if (url.pathname === '/api/wifi') return send(200, 'Saved. Connecting now.');
  send(404, 'Not found');
}).listen(PORT, '127.0.0.1', () => console.log(`Fake controller: http://localhost:${PORT}`));
