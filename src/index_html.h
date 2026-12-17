// index_html.h ////////////////////////////////////////////////////////////////
// The dashboard page, served at /. It polls /api/bed once a second.

#pragma once

#include <Arduino.h>

static const char INDEX_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Home</title>
<style>
  html, body { margin: 0; height: 100%; background: #000; color: #fff;
               font: 14px -apple-system, system-ui, sans-serif; }
  body { display: flex; align-items: center; justify-content: center; }
  .device { display: flex; flex-direction: column; align-items: center; gap: 12px; }
  /* Queen bed proportions (60 x 80 in), seen from above, head at the top */
  .bed { display: flex; width: min(60vw, 45vh); aspect-ratio: 60 / 80;
         border: 4px solid #fff; box-sizing: border-box; }
  .side { flex: 1; background: #000; transition: background 0.2s; }
  .side + .side { border-left: 2px solid #fff; }
  .side.occupied { background: #fff; }
  .labels { display: flex; width: min(60vw, 45vh); color: #888; }
  .labels span { flex: 1; text-align: center; }
  .status { color: #888; min-height: 1.2em; }
  /* No fresh reading: grey everything out so stale data isn't mistaken for live */
  .stale .bed, .stale .side + .side { border-color: #444; border-style: dashed; }
  .stale .side.occupied { background: #444; }
</style>
</head>
<body>
<div class="device stale" id="bed">
  <div class="bed"><div class="side" id="left"></div><div class="side" id="right"></div></div>
  <div class="labels"><span>L</span><span>R</span></div>
  <div class="status" id="status">connecting…</div>
</div>
<script>
const card = document.getElementById('bed');
const left = document.getElementById('left');
const right = document.getElementById('right');
const statusEl = document.getElementById('status');

async function poll() {
  try {
    const r = await fetch('/api/bed', {cache: 'no-store', signal: AbortSignal.timeout(3000)});
    const s = await r.json();
    if (s.have) {  // keep showing the last reading, greyed out, once it goes stale
      left.classList.toggle('occupied', s.left);
      right.classList.toggle('occupied', s.right);
    }
    card.classList.toggle('stale', !s.fresh);
    statusEl.textContent = s.fresh ? '' : ('bed sensor: ' + (s.error || 'no reading yet'));
  } catch (e) {
    card.classList.add('stale');
    statusEl.textContent = 'home.local unreachable';
  }
  setTimeout(poll, 1000);
}
poll();
</script>
</body>
</html>
)HTML";

// End of file /////////////////////////////////////////////////////////////////
