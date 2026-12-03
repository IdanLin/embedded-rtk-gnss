const $ = id => document.getElementById(id);

const WIFI = {
  not_configured: 'Not connected - add a network in Settings',
  searching: 'Searching for a known network...',
  connecting: 'Connecting to ',
  connected: 'Connected to ',
  failed: 'No known network available',
};

const NTRIP = {
  stopped: 'Stopped',
  starting: 'Starting...',
  not_configured: 'Not configured - see Settings',
  waiting_wifi: 'Waiting for WiFi',
  finding_station: 'Finding the nearest station...',
  connecting: 'Connecting to ',
  streaming: 'Receiving from ',
  error: 'Error: ',
};

let lastAction = 0;  // status replies requested before the last click are outdated

function showNtrip(state, text) {
  $('ntrip').textContent = text;
  $('ntrip').className = state;
  $('start').disabled = state !== 'stopped';
  $('stop').disabled = state === 'stopped';
}

async function refresh() {
  const asked = Date.now();
  try {
    const { wifi, ntrip } = await (await fetch('/api/status')).json();
    if (asked < lastAction) return;

    $('wifi').textContent = WIFI[wifi.state] + wifi.ssid;
    $('wifi').className = wifi.state;

    let text = NTRIP[ntrip.state];
    if (ntrip.state === 'connecting' || ntrip.state === 'streaming') {
      text += ntrip.mount + (ntrip.distance_km >= 0 ? ` (${ntrip.distance_km.toFixed(1)} km)` : '');
    }
    if (ntrip.state === 'error') text += ntrip.error;
    showNtrip(ntrip.state, text);
    $('bytes').textContent = (ntrip.bytes / 1024).toFixed(1) + ' KB';
  } catch { /* ESP busy or radio switching channel - try again next tick */ }
}

// Show the result first, then tell the ESP.
function setRunning(running) {
  lastAction = Date.now();
  const state = running ? 'starting' : 'stopped';
  showNtrip(state, NTRIP[state]);
  fetch('/api/ntrip', { method: 'POST', body: JSON.stringify({ running }) })
    .catch(() => {})
    .finally(refresh);
}
$('start').onclick = () => setRunning(true);
$('stop').onclick = () => setRunning(false);

refresh();
setInterval(refresh, 2000);
