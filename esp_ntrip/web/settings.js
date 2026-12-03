const $ = id => document.getElementById(id);

// Send a form as JSON (number inputs as numbers) and show the result under it.
async function submit(e, url, msg, okText) {
  e.preventDefault();
  const data = {};
  for (const el of e.target.elements) {
    if (el.name) data[el.name] = el.type === 'number' ? el.valueAsNumber : el.value;
  }
  $(msg).textContent = 'Saving...';
  try {
    const r = await fetch(url, { method: 'POST', body: JSON.stringify(data) });
    $(msg).textContent = r.ok ? okText : 'Error: ' + await r.text();
  } catch {
    $(msg).textContent = 'Request failed';
  }
}

$('wifi_form').onsubmit = e => submit(e, '/api/wifi', 'wifi_msg', 'Saved, connecting...');
$('ntrip_form').onsubmit = e => submit(e, '/api/ntrip', 'ntrip_msg', 'Saved');

$('scan').onclick = async () => {
  $('nets').textContent = 'Scanning...';
  try {
    const nets = await (await fetch('/api/scan')).json();
    $('nets').textContent = '';
    for (const ssid of nets) {
      const li = document.createElement('li');
      li.textContent = ssid;
      li.onclick = () => { $('wifi_form').ssid.value = ssid; $('wifi_form').pass.focus(); };
      $('nets').append(li);
    }
  } catch {
    $('nets').textContent = 'Scan failed, try again';
  }
};

// Fill the NTRIP form with the saved settings.
fetch('/api/ntrip').then(r => r.json()).then(s => {
  for (const key in s) $('ntrip_form').elements[key].value = s[key];
});
