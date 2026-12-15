// Beep for the RSSI search: higher and faster when the level rises.
// Same mapping as the Flipper app (src/fap/beep.c). SPDX-License-Identifier: MIT
const BEEP_FREQ = [440, 500, 565, 640, 725, 820, 930, 1050, 1190, 1350, 1530, 1730, 1960];
const BEEP_PERIOD = [1200, 970, 790, 640, 520, 420, 340, 280, 225, 180, 145, 115, 90];

export function beepTone(rssi) {
  if (!Number.isFinite(rssi) || rssi > -1 || rssi < -120) return null;
  const v = Math.max(-95, Math.min(-35, Math.round(rssi)));
  const d = v + 95, i = Math.floor(d / 5), f = d % 5;
  const lerp = (t) => (i >= 12 ? t[12] : Math.round(t[i] + ((t[i + 1] - t[i]) * f) / 5));
  const period = lerp(BEEP_PERIOD);
  return { freq: lerp(BEEP_FREQ), period, on: Math.max(30, Math.min(60, Math.floor(period / 2))) };
}

