// Fake controller for trying the web page without hardware.
//   node test/fake-controller.mjs   ->  http://localhost:8095   (no PIN until you set one)
// Also serves _site at /flasher/ if it exists, and uses it for "Check for updates".
// Test switches: /fake?temp=27  /fake?state=fault  /fake?rollback=1  /fake?rad=fault
//   /fake?sensors=1 (water only), 2 (a second one nobody has assigned), new (two, none assigned)
//   /fake?sensors=both (water and room assigned)
//   /fake?sensors=lost (the water sensor is unplugged; only the room sensor answers)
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
const settings = {enabled: true, setpoint: 20, band: .5, offset: 0, lowCutoff: 16, alarmHigh: 25, minOn: 120, minOff: 180, fanOverrun: 120, logEvery: 60, startDiff: 1, stopDiff: .5, roomOffset: 0};
const A = '28a1b2c3d4e5f607', B = '28ff641e0f16034c';
let connected = [A, B], waterId = A, roomId = B;

// 25 hours of made-up history: idle overnight, a laser session, a restart and a sensor dropout.
// The room sensor shows up partway through, as if it was added later.
const history = Buffer.alloc(1500 * 12);
let temp = 20.2, room = 22, on = false, rad = false;
for (let i = 0; i < 1500; i++) {
  const laser = i > 1150 && i < 1400;
  room = 21.6 + Math.sin(i / 230) * .9;
  const diff = temp - room;
  rad = i > 700 && (rad ? diff > .5 && temp > 19.5 : diff >= 1 && temp >= 20);
  if (temp >= 20.5) on = true; else if (temp <= 19.5) on = false;
  temp += .006 + (laser ? .045 : 0) - (on ? .022 : 0) - (rad ? .012 * diff : 0);
  const t = Math.floor(Date.now() / 1000) - (1499 - i) * 60;
  history.writeUInt32LE(t, i * 12);
  history.writeInt16LE(i > 600 && i < 620 ? -32768 : Math.round(temp * 16) / 16 * 100 | 0, i * 12 + 4);
  history.writeInt16LE(i <= 700 || (i > 1000 && i < 1015) ? -32768 : Math.round(room * 16) / 16 * 100 | 0, i * 12 + 6);
  history[i * 12 + 8] = on ? 100 : 0;
  history[i * 12 + 9] = rad ? 100 : 0;
  history[i * 12 + 10] = i === 0 || i === 900 ? 1 : 0;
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
    if (url.searchParams.has('rad')) forced.rad = url.searchParams.get('rad');
    rollback = url.searchParams.has('rollback');
    const mode = url.searchParams.get('sensors');
    if (mode) {
      connected = mode === '1' ? [A] : mode === 'lost' ? [B] : [A, B];
      waterId = mode === 'new' ? '' : A;
      roomId = mode === 'lost' || mode === 'both' ? B : '';
    }
    return send(200, 'ok');
  }
  if (Date.now() < down) return req.socket.destroy();
  if (next && confirmAt && Date.now() > confirmAt) {
    if (rollback) { fw = next.old; boot = Date.now(); }
    next = null; confirmAt = 0;
  }
  if (url.pathname === '/') return send(200, fs.readFileSync(path.join(root, 'firmware/web/index.html')), 'text/html');
  if (url.pathname === '/api/history2') return send(200, history, 'application/octet-stream');
  if (url.pathname === '/api/status') {
    const raws = {[A]: (forced.temp ?? temp) - settings.offset, [B]: room - settings.roomOffset};
    const raw = connected.includes(waterId) && forced.state !== 'fault' ? raws[waterId] : null;
    const rawRoom = connected.includes(roomId) && forced.rad !== 'fault' ? raws[roomId] : null;
    const state = raw === null ? 'fault' : forced.state || (settings.enabled ? (on ? 'cooling' : 'idle') : 'off');
    return send(200, JSON.stringify({
      temp: raw === null ? null : raw + settings.offset, raw,
      room: rawRoom === null ? null : rawRoom + settings.roomOffset, rawRoom,
      state, cooler: state === 'cooling', fan: state === 'cooling',
      rad: forced.rad || (!roomId ? 'none' : !settings.enabled ? 'stopped' : raw === null || rawRoom === null ? 'fault' : rad ? 'on' : 'off'),
      waterId, roomId, probes: connected.map(id => ({id, raw: raws[id]})),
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
    if (s.startDiff - s.stopDiff < .199) return send(400, 'Fan start must be at least 0.2 C (0.36 F) above fan stop.');
    Object.assign(settings, s);
    return send(200, 'Saved.');
  }
  if (url.pathname === '/api/sensors') {
    console.log('sensors', args.toString());
    const w = args.get('water'), r = args.get('room');
    if (!w) return send(400, 'Choose a water sensor.');
    if (w === r) return send(400, 'The water and room sensors must be different.');
    if ((w !== waterId && !connected.includes(w)) || (r && r !== roomId && !connected.includes(r))) return send(409, "That sensor isn't connected.");
    waterId = w; roomId = r;
    return send(200, 'Saved.');
  }
  if (url.pathname === '/api/match') return send(409, 'The sensors are more than 1.5 C (2.7 F) apart. Put both in the same water, wait 5 minutes, and try again.');
  if (url.pathname === '/api/test') return send(200, args.get('output') === 'radiator' ? 'Radiator fans on for 30 seconds.' : 'Cooler on for 30 seconds.');
  if (url.pathname === '/api/wifi') return send(200, 'Saved. Connecting now.');
  send(404, 'Not found');
}).listen(PORT, '127.0.0.1', () => console.log(`Fake controller: http://localhost:${PORT}`));
