// ------- CONFIG (user-settable) -------
const DEFAULT_PRICES = {
  rice: 45,     // ₹/kg
  wheat: 40,
  dal: 80,
  sugar: 38,
};

// Save and load device IP & prices from localStorage
const deviceIpInput = document.getElementById('deviceIp');
const saveIpBtn = document.getElementById('saveIpBtn');

const priceInputs = {
  rice: document.getElementById('price_rice'),
  wheat: document.getElementById('price_wheat'),
  dal: document.getElementById('price_dal'),
  sugar: document.getElementById('price_sugar'),
};

const grainEl = document.getElementById('grain');
const weightEl = document.getElementById('weight');
const unitEl = document.getElementById('unit');

const calcBtn = document.getElementById('calcBtn');
const submitBtn = document.getElementById('submitBtn');
const savePricesBtn = document.getElementById('savePricesBtn');

const sumBox = document.getElementById('summary');
const sumGrain = document.getElementById('sumGrain');
const sumWeight = document.getElementById('sumWeight');
const sumPrice = document.getElementById('sumPrice');
const espResp = document.getElementById('espResp');

const curWeight = document.getElementById('curWeight');
const tgtWeight = document.getElementById('tgtWeight');
const dispensing = document.getElementById('dispensing');

const refreshBtn = document.getElementById('refreshBtn');
const stopBtn = document.getElementById('stopBtn');

function getSavedIp() {
  return localStorage.getItem('esp_ip') || '';
}
function setSavedIp(v) {
  localStorage.setItem('esp_ip', v);
}
function getPrices() {
  const saved = localStorage.getItem('pds_prices');
  if (saved) return JSON.parse(saved);
  return { ...DEFAULT_PRICES };
}
function setPrices(p) {
  localStorage.setItem('pds_prices', JSON.stringify(p));
}

function loadUiFromStorage() {
  deviceIpInput.value = getSavedIp();
  const p = getPrices();
  priceInputs.rice.value = p.rice;
  priceInputs.wheat.value = p.wheat;
  priceInputs.dal.value = p.dal;
  priceInputs.sugar.value = p.sugar;
}
loadUiFromStorage();

saveIpBtn.addEventListener('click', () => {
  let v = deviceIpInput.value.trim();
  if (v && !v.startsWith('http')) v = 'http://' + v;
  setSavedIp(v);
  alert('Saved IP: ' + v);
});

savePricesBtn.addEventListener('click', () => {
  const p = {
    rice: parseFloat(priceInputs.rice.value || DEFAULT_PRICES.rice),
    wheat: parseFloat(priceInputs.wheat.value || DEFAULT_PRICES.wheat),
    dal: parseFloat(priceInputs.dal.value || DEFAULT_PRICES.dal),
    sugar: parseFloat(priceInputs.sugar.value || DEFAULT_PRICES.sugar),
  };
  setPrices(p);
  alert('Prices saved.');
});

function toGrams(value, unit) {
  const v = parseFloat(value || '0');
  if (Number.isNaN(v) || v <= 0) return 0;
  return unit === 'kg' ? v * 1000 : v;
}

function computePrice(grain, grams, pricesPerKg) {
  // price per kg -> per gram
  const perKg = pricesPerKg[grain];
  const perGram = perKg / 1000.0;
  return +(grams * perGram).toFixed(2);
}

calcBtn.addEventListener('click', () => {
  const prices = getPrices();
  const grain = grainEl.value;
  const grams = toGrams(weightEl.value, unitEl.value);
  if (grams <= 0) { alert('Enter a valid weight.'); return; }

  const price = computePrice(grain, grams, prices);

  sumGrain.textContent = grain.toUpperCase();
  sumWeight.textContent = `${grams} g`;
  sumPrice.textContent = price.toFixed(2);
  sumBox.classList.remove('hidden');
});

submitBtn.addEventListener('click', async () => {
  const ip = getSavedIp();
  if (!ip) { alert('Please set Device IP at top'); return; }

  const prices = getPrices();
  const grain = grainEl.value;
  const grams = toGrams(weightEl.value, unitEl.value);
  if (grams <= 0) { alert('Enter a valid weight.'); return; }

  // update summary UI
  const price = computePrice(grain, grams, prices);
  sumGrain.textContent = grain.toUpperCase();
  sumWeight.textContent = `${grams} g`;
  sumPrice.textContent = price.toFixed(2);
  sumBox.classList.remove('hidden');

  try {
    const url = `${ip.replace(/\/$/, '')}/set_weight?g=${encodeURIComponent(Math.round(grams))}`;
    const r = await fetch(url, { method: 'GET', mode: 'cors' });
    const text = await r.text();
    espResp.textContent = text;
    await refreshStatus(); // pull fresh status
  } catch (e) {
    espResp.textContent = 'Error: ' + e.message;
  }
});

async function refreshStatus() {
  const ip = getSavedIp();
  if (!ip) return;
  try {
    const url = `${ip.replace(/\/$/, '')}/status`;
    const r = await fetch(url, { method: 'GET', mode: 'cors' });
    const data = await r.json();
    curWeight.textContent = Math.round(data.current_grams);
    tgtWeight.textContent = data.target_grams;
    dispensing.textContent = data.dispensing ? 'YES' : 'NO';
  } catch {
    curWeight.textContent = '--';
    tgtWeight.textContent = '--';
    dispensing.textContent = '--';
  }
}
refreshBtn.addEventListener('click', refreshStatus);

stopBtn.addEventListener('click', async () => {
  const ip = getSavedIp();
  if (!ip) return alert('Set Device IP first');
  try {
    const url = `${ip.replace(/\/$/, '')}/stop`;
    const r = await fetch(url, { method: 'GET', mode: 'cors' });
    espResp.textContent = await r.text();
    await refreshStatus();
  } catch (e) {
    espResp.textContent = 'Error: ' + e.message;
  }
});

// try to fetch status every 5s (optional)
setInterval(refreshStatus, 5000);
