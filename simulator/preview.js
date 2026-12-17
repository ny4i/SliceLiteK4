"use strict";

const canvas = document.querySelector("#display");
const ctx = canvas.getContext("2d");
const stateSelect = document.querySelector("#state");
const sourceSelect = document.querySelector("#source");
const connection = document.querySelector("#connection");
let liveSnapshot = null;
const inputs = Object.fromEntries(["signal", "power", "swr", "mic"].map((name) => [name, document.querySelector(`#${name}`)]));
const pageButtons = [...document.querySelectorAll("[data-screen]")];
const colors = {
   text: "#f1efe8", muted: "#888780", dim: "#444441", label: "#b4b2a9",
   off: "#262624", rx: "#5dcaa5", over: "#f0997b", tx: "#f09595",
   power: "#fac775", ok: "#97c459", warn: "#f09595"
};
const demoSample = { frequency: "14.225.000", slice: "A", mode: "USB", station: "Elecraft K4", radio: "Elecraft K4", ip: "192.168.1.142", comp: 10, supplyV: 13.7, paTempC: 25, lpaTempC: 29 };
const sample = { ...demoSample };
const isLive = () => sourceSelect.value === "live";
const micLabel = () => "ALC";
const micValue = () => Number.isFinite(needles.mic.peak) ? `${Math.round(needles.mic.peak)} bars` : "--";
let screen = 0;
let previousState = stateSelect.value;
let previousFrame = performance.now();
let txLowV = NaN;

class Needle {
   constructor(holdMs, snap) {
      this.holdMs = holdMs;
      this.snap = snap;
      this.clear();
   }

   clear() {
      this.display = NaN;
      this.peak = NaN;
      this.peakAt = 0;
   }

   update(target, fallPerSecond, now, elapsed) {
      if (!Number.isFinite(target)) {
         this.clear();
         return;
      }
      this.display = Number.isFinite(this.display) ? Math.max(target, this.display - fallPerSecond * elapsed) : target;
      if (!Number.isFinite(this.peak) || this.display >= this.peak) {
         this.peak = this.display;
         this.peakAt = now;
      } else if (now - this.peakAt > this.holdMs) {
         this.peak = this.snap ? this.display : Math.max(this.display, this.peak - fallPerSecond * elapsed / 2);
         if (this.snap) this.peakAt = now;
      }
   }
}

const needles = {
   signal: new Needle(1000, true), power: new Needle(1500, false),
   mic: new Needle(1000, true), comp: new Needle(1000, true)
};
const clamp = (value, low, high) => Math.min(high, Math.max(low, value));
const signalFraction = (dbm) => !Number.isFinite(dbm) ? NaN : clamp(dbm <= -73 ? (dbm + 127) / 54 * 0.6 : 0.6 + (dbm + 73) / 60 * 0.4, 0, 1);
const micFraction = (bars) => !Number.isFinite(bars) ? NaN : clamp(bars / 42, 0, 1);
const swrFraction = (swr) => clamp((swr - 1) / 2, 0, 1);
const signalColor = (fraction) => fraction <= 0.6 ? colors.rx : colors.over;
const powerColor = (fraction) => fraction <= 0.9 ? colors.power : colors.warn;
const swrColor = (fraction) => fraction < 0.25 ? colors.ok : fraction < 0.5 ? colors.power : colors.warn;
const micColor = (fraction) => fraction < 0.7 ? colors.rx : fraction < 0.9 ? colors.ok : colors.warn;
const compColor = (fraction) => fraction <= 15 / 25 ? colors.ok : fraction <= 20 / 25 ? colors.power : colors.warn;

function write(value, x, y, size = 18, color = colors.text, weight = "normal", align = "center") {
   ctx.fillStyle = color;
   ctx.font = `${weight} ${size}px Arial, sans-serif`;
   ctx.textAlign = align;
   ctx.textBaseline = "alphabetic";
   ctx.fillText(value, x, y);
}

function roundedRect(x, y, width, height, radius, color) {
   ctx.fillStyle = color;
   ctx.beginPath();
   ctx.roundRect(x, y, width, height, radius);
   ctx.fill();
}

function ring(radius = 173) {
   ctx.strokeStyle = colors.dim;
   ctx.lineWidth = 1;
   ctx.beginPath();
   ctx.arc(180, 180, radius, 0, Math.PI * 2);
   ctx.stroke();
}

function dots(active) {
   for (let index = 0; index < 4; index++) {
      const x = 156 + index * 16;
      ctx.beginPath();
      ctx.arc(x, 336, 3.5, 0, Math.PI * 2);
      if (index === active) {
         ctx.fillStyle = colors.text;
         ctx.fill();
      } else {
         ctx.strokeStyle = colors.muted;
         ctx.stroke();
      }
   }
}

function badge(label, y, color) {
   ctx.font = "bold 20px Arial, sans-serif";
   const width = ctx.measureText(label).width + 24;
   roundedRect(180 - width / 2, y - 16, width, 29, 14, color);
   write(label, 180, y + 7, 20, "#000", "bold");
}

function sliceHeader(y, color) {
   roundedRect(143, y - 19, 26, 26, 6, color);
   write(sample.slice, 156, y + 1, 18, "#000", "bold");
   write(sample.mode, 180, y + 1, 19, color, "bold", "left");
}

function polar(angle, radius) {
   const radians = angle * Math.PI / 180;
   return [180 + radius * Math.sin(radians), 180 - radius * Math.cos(radians)];
}

function arcGauge(value, peak, colorForFraction) {
   for (let index = 0; index < 45; index++) {
      const fraction = (index + 0.5) / 45;
      const firstAngle = -135 + index * 6 + 0.8;
      const lastAngle = -135 + (index + 1) * 6 - 0.8;
      const [x0, y0] = polar(firstAngle, 148);
      const [x1, y1] = polar(firstAngle, 172);
      const [x2, y2] = polar(lastAngle, 172);
      const [x3, y3] = polar(lastAngle, 148);
      ctx.fillStyle = Number.isFinite(value) && fraction <= value ? colorForFraction(fraction) : colors.off;
      ctx.beginPath();
      ctx.moveTo(x0, y0);
      ctx.lineTo(x1, y1);
      ctx.lineTo(x2, y2);
      ctx.lineTo(x3, y3);
      ctx.closePath();
      ctx.fill();
   }
   if (Number.isFinite(peak) && peak > 0.01) {
      const [x0, y0] = polar(-135 + clamp(peak, 0, 1) * 270, 144);
      const [x1, y1] = polar(-135 + clamp(peak, 0, 1) * 270, 175);
      ctx.strokeStyle = colors.text;
      ctx.lineWidth = 3;
      ctx.beginPath();
      ctx.moveTo(x0, y0);
      ctx.lineTo(x1, y1);
      ctx.stroke();
   }
}

function arcLabels(labels) {
   for (const [fraction, label, color] of labels) {
      const [x, y] = polar(-135 + fraction * 270, 131);
      write(label, x, y + 5, 15, color);
   }
}

function bar(x, y, width, height, value, peak, colorForFraction) {
   for (let index = 0; index < 24; index++) {
      const fraction = (index + 0.5) / 24;
      const segmentWidth = width / 24;
      ctx.fillStyle = Number.isFinite(value) && fraction <= value ? colorForFraction(fraction) : colors.off;
      ctx.fillRect(x + index * segmentWidth + 1, y, Math.max(1, segmentWidth - 2), height);
   }
   if (Number.isFinite(peak) && peak > 0.01) {
      ctx.fillStyle = colors.text;
      ctx.fillRect(x + clamp(peak, 0, 1) * width - 1, y - 3, 3, height + 6);
   }
}

function signalText(dbm) {
   if (!Number.isFinite(dbm)) return "S --";
   return dbm <= -73 ? `S${clamp(Math.floor((dbm + 127) / 6), 0, 9)}` : `S9+${Math.round(dbm + 73)}`;
}

function message(title, detail, sub, pill, color) {
   arcGauge(NaN, NaN, signalColor);
   write(title, 180, 150, 31, color, "bold");
   write(detail, 180, 184, 15, colors.muted);
   if (sub) write(sub, 180, 207, 15, colors.muted);
   badge(pill, 296, color);
}

function radio(state, readings) {
   if (state === "rx") {
      arcGauge(signalFraction(needles.signal.display), signalFraction(needles.signal.peak), signalColor);
      arcLabels([[-121, "1"], [-109, "3"], [-97, "5"], [-85, "7"], [-73, "9"], [-53, "+20"], [-33, "+40"], [-13, "+60"]].map(([dbm, label]) => [signalFraction(dbm), label, dbm > -73 ? colors.over : colors.label]));
      sliceHeader(110, colors.rx);
      write(signalText(needles.signal.peak), 180, 170, 40, needles.signal.peak > -73 ? colors.over : colors.text, "bold");
      const zeroBars = isLive() && liveSnapshot?.signalZeroBars && needles.signal.peak <= -127;
      write(zeroBars ? "0 bars" : Number.isFinite(needles.signal.peak) ? `${Math.round(needles.signal.peak)} dBm` : "-- dBm", 180, 196, 21, colors.muted);
      write(sample.frequency, 180, 238, 30, colors.text, "bold");
      write(sample.station, 180, 262, 16, colors.muted);
      badge("RX", 296, colors.rx);
   } else if (state === "tx") {
      arcGauge(needles.power.display / 120, needles.power.peak / 120, powerColor);
      arcLabels([0, 30, 60, 90, 120].map((watts) => [watts / 120, `${watts}`, watts === 120 ? colors.warn : colors.label]));
      sliceHeader(106, colors.tx);
      write(Number.isFinite(needles.power.peak) ? `${Math.round(needles.power.peak)} W` : "-- W", 180, 158, 42, colors.power, "bold");
      write("SWR", 95, 186, 16, colors.muted, "normal", "left");
      write(Number.isFinite(readings.swr) ? readings.swr.toFixed(2) : "--", 265, 188, 20, swrColor(swrFraction(readings.swr)), "bold", "right");
      bar(95, 196, 170, 9, swrFraction(readings.swr), NaN, swrColor);
      write(micLabel(), 95, 228, 16, colors.muted, "normal", "left");
      write(micValue(), 265, 230, 20, micColor(micFraction(needles.mic.peak)), "bold", "right");
      bar(95, 238, 170, 9, micFraction(readings.mic), micFraction(needles.mic.peak), micColor);
      write(sample.frequency, 180, 270, 23);
      badge("TX", 300, colors.tx);
   } else {
      const messages = {
         standby: ["Standby", "waiting for K4 readings", sample.radio, "STBY", colors.power],
         off: ["Radio off", "No K4 connection", isLive() ? sample.ip : "sample radio offline", "OFF", colors.warn],
         starting: ["Starting", "Connecting to K4", sample.ip, "WAIT", colors.power],
         "no-radio": ["No radio", "choose a K4 in the controls", "", "SET", colors.text],
         "no-wifi": ["No Wi-Fi", "display is offline", "", "--", colors.warn]
      };
      message(...messages[state]);
   }
   dots(0);
}

function row(label, value, y, valueColor, valueFraction, peakFraction, colorForFraction) {
   write(label, 68, y, 17, colors.muted, "normal", "left");
   write(value, 292, y, 20, valueColor, "bold", "right");
   bar(68, y + 8, 224, 12, valueFraction, peakFraction, colorForFraction);
}

function statusWord(state) {
   return { rx: "Receiving", tx: "Transmitting", standby: "Standby", off: "Radio off", starting: "Starting", "no-radio": "No radio", "no-wifi": "No Wi-Fi" }[state];
}

function statusColor(state) {
   return { rx: colors.rx, tx: colors.tx, standby: colors.power, off: colors.warn, starting: colors.power, "no-radio": colors.text, "no-wifi": colors.warn }[state];
}

function inactive(title, state, page) {
   ring();
   write(title, 180, 58, 17, colors.muted);
   write(statusWord(state), 180, 168, 32, statusColor(state), "bold");
   dots(page);
}

function meters(state, readings) {
   if (state !== "rx" && state !== "tx") {
      inactive("meters", state, 1);
      return;
   }
   ring();
   write("meters", 180, 58, 17, colors.muted);
   const receiving = state === "rx";
   const transmitting = state === "tx";
   row("S-METER", receiving ? signalText(needles.signal.peak) : "--", 98, receiving ? signalColor(signalFraction(needles.signal.peak)) : colors.muted, receiving ? signalFraction(needles.signal.display) : NaN, receiving ? signalFraction(needles.signal.peak) : NaN, signalColor);
   row("RF POWER", transmitting && Number.isFinite(needles.power.peak) ? `${Math.round(needles.power.peak)} W` : "--", 150, transmitting ? colors.power : colors.muted, transmitting ? needles.power.display / 120 : NaN, transmitting ? needles.power.peak / 120 : NaN, powerColor);
   row(micLabel(), micValue(), 202, micColor(micFraction(needles.mic.peak)), micFraction(readings.mic), micFraction(needles.mic.peak), micColor);
   row("COMP", transmitting && Number.isFinite(sample.comp) ? `${sample.comp} dB` : "--", 254, transmitting ? colors.ok : colors.muted, transmitting ? sample.comp / 25 : NaN, transmitting ? needles.comp.peak / 25 : NaN, compColor);
   badge(transmitting ? "TX" : "RX", 306, transmitting ? colors.tx : colors.rx);
   dots(1);
}

function health(state) {
   if (!["rx", "tx", "standby"].includes(state)) {
      inactive("radio health", state, 2);
      return;
   }
   ring();
   write("radio health", 180, 58, 17, colors.muted);
   write(sample.radio, 180, 92, 23, colors.text, "bold");
   const voltageColor = (v) => v < 12.5 || v > 14.8 ? colors.warn : v < 13 ? colors.power : colors.ok;
   const temperatureColor = (c) => c > 70 ? colors.warn : c > 55 ? colors.power : colors.text;
   const rows = [
      ["Supply", Number.isFinite(sample.supplyV) ? `${sample.supplyV.toFixed(2)} V` : "--", Number.isFinite(sample.supplyV) ? voltageColor(sample.supplyV) : colors.muted]
   ];
   if (Number.isFinite(txLowV)) rows.push(["TX low", `${txLowV.toFixed(2)} V`, voltageColor(txLowV)]);
   rows.push(["PA temp", Number.isFinite(sample.paTempC) ? `${Math.round(sample.paTempC)} C` : "--", Number.isFinite(sample.paTempC) ? temperatureColor(sample.paTempC) : colors.muted]);
   rows.push(["LPA temp", Number.isFinite(sample.lpaTempC) ? `${Math.round(sample.lpaTempC)} C` : "--", Number.isFinite(sample.lpaTempC) ? temperatureColor(sample.lpaTempC) : colors.muted]);
   const spacing = Math.min(34, 140 / (rows.length - 1));
   const startY = 130 + (140 - spacing * (rows.length - 1)) / 2;
   rows.forEach(([label, value, color], index) => {
      const y = startY + index * spacing;
      write(label, 68, y, 20, colors.muted, "normal", "left");
      write(value, 292, y, 20, color, "bold", "right");
   });
   badge(state === "tx" ? "TX" : state === "rx" ? "RX" : "STBY", 306, statusColor(state));
   dots(2);
}

function setup(state) {
   ring();
   write("setup", 180, 66, 17, colors.muted);
   write("Desktop preview address", 180, 110, 17, colors.muted);
   const address = location.host || "local file preview";
   write(address, 180, 165, address.length > 20 ? 23 : 29, colors.rx, "bold");
   ctx.fillStyle = colors.dim;
   ctx.fillRect(70, 198, 220, 1);
   write(state === "no-radio" ? "No K4 selected" : sample.radio, 180, 240, 21, state === "no-radio" ? colors.power : colors.text, "bold");
   write(isLive() && sample.ip ? `K4 IP: ${sample.ip}` : "Sample data", 180, 268, 16, colors.muted);
   write("version 1.5.2-k4", 180, 306, 15, colors.muted);
   dots(3);
}

function showScreen(next) {
   screen = (next + 4) % 4;
   pageButtons.forEach((button, index) => button.setAttribute("aria-pressed", String(index === screen)));
}

function syncControls() {
   for (const [name, input] of Object.entries(inputs)) {
      const value = Number(input.value);
      document.querySelector(`#${name}-value`).textContent = name === "signal" ? `${value} dBm` : name === "power" ? `${value} W` : name === "swr" ? value.toFixed(2) : `${value} bars`;
   }
   const transmitting = stateSelect.value === "tx";
   document.querySelector("#signal-label").hidden = transmitting;
   document.querySelector("#power-label").hidden = !transmitting;
   document.querySelector("#swr-label").hidden = !transmitting;
   document.querySelector("#mic-label").hidden = !transmitting;
}

function frame(now) {
   const elapsed = Math.min((now - previousFrame) / 1000, 0.1);
   previousFrame = now;
   const state = isLive() ? (liveSnapshot?.state || "no-radio") : stateSelect.value;
   if (isLive() && liveSnapshot) {
      sample.mode = liveSnapshot.mode || "";
      sample.slice = liveSnapshot.vfo || "A";
      sample.frequency = liveSnapshot.frequencyMHz > 0 ? liveSnapshot.frequencyMHz.toFixed(6).replace(/^(\d+)\.(\d{3})(\d{3})$/, "$1.$2.$3") : "--.---.---";
      sample.radio = "Elecraft K4";
      sample.station = "Elecraft K4";
      sample.ip = liveSnapshot.ip || "";
      sample.comp = liveSnapshot.compressionDb >= 0 ? liveSnapshot.compressionDb : NaN;
      sample.supplyV = liveSnapshot.supplyV >= 0 ? liveSnapshot.supplyV : NaN;
      sample.paTempC = liveSnapshot.paTempC > -200 ? liveSnapshot.paTempC : NaN;
      sample.lpaTempC = liveSnapshot.lpaTempC > -200 ? liveSnapshot.lpaTempC : NaN;
   } else if (!isLive()) {
      Object.assign(sample, demoSample);
   }
   if (state !== previousState) {
      if (state === "tx") txLowV = NaN;
      needles.signal.clear();
      needles.power.clear();
      previousState = state;
   }
   if (state === "tx" && Number.isFinite(sample.supplyV)) txLowV = Number.isFinite(txLowV) ? Math.min(txLowV, sample.supplyV) : sample.supplyV;
   if (!["rx", "tx", "standby"].includes(state)) txLowV = NaN;
   const readings = isLive() ? {
      signal: liveSnapshot?.signalDbm > -200 ? liveSnapshot.signalDbm : NaN,
      power: liveSnapshot?.forwardWatts >= 0 ? liveSnapshot.forwardWatts : NaN,
      swr: liveSnapshot?.swr >= 1 ? liveSnapshot.swr : NaN,
      mic: liveSnapshot?.alcBars >= 0 ? liveSnapshot.alcBars : NaN
   } : Object.fromEntries(Object.entries(inputs).map(([name, input]) => [name, Number(input.value)]));
   needles.signal.update(state === "rx" ? readings.signal : NaN, 40, now, elapsed);
   needles.power.update(state === "tx" ? readings.power : NaN, 72, now, elapsed);
   needles.mic.update(state === "tx" ? readings.mic : NaN, 30, now, elapsed);
   needles.comp.update(state === "tx" ? sample.comp : NaN, 20, now, elapsed);
   ctx.fillStyle = "#000";
   ctx.fillRect(0, 0, 360, 360);
   if (screen === 0) radio(state, readings);
   else if (screen === 1) meters(state, readings);
   else if (screen === 2) health(state);
   else setup(state);
   requestAnimationFrame(frame);
}

pageButtons.forEach((button) => button.addEventListener("click", () => showScreen(Number(button.dataset.screen))));
stateSelect.addEventListener("change", syncControls);
Object.values(inputs).forEach((input) => input.addEventListener("input", syncControls));
document.addEventListener("keydown", (event) => {
   if (event.key === "ArrowLeft" || event.key === "ArrowRight") {
      if (event.target instanceof HTMLInputElement || event.target instanceof HTMLSelectElement) return;
      showScreen(screen + (event.key === "ArrowRight" ? 1 : -1));
      event.preventDefault();
   }
});
canvas.addEventListener("wheel", (event) => {
   showScreen(screen + (event.deltaY > 0 ? 1 : -1));
   event.preventDefault();
}, { passive: false });
showScreen(0);
syncControls();
requestAnimationFrame(frame);

sourceSelect.addEventListener("change", () => {
   const live = isLive();
   document.querySelector("#ip-label").hidden = !live;
   document.querySelector("#connect").hidden = !live;
   document.querySelector("#discover").hidden = !live;
   document.querySelector("#found").hidden = !live;
   connection.hidden = !live;
   document.querySelector("#state-label").hidden = live;
   stateSelect.disabled = live;
   for (const name of Object.keys(inputs)) {
      document.querySelector(`#${name}-label`).hidden = live;
   }
   if (!live) syncControls();
   needles.signal.clear();
   needles.power.clear();
   needles.mic.clear();
   needles.comp.clear();
});
document.querySelector("#connect").addEventListener("click", async () => {
   const ip = document.querySelector("#radio-ip").value.trim();
   try {
      const response = await fetch("/api/connect", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ ip }) });
      connection.textContent = response.ok ? `Connecting to ${ip}...` : await response.text();
   } catch {
      connection.textContent = "Start the local server with bun simulator/server.js.";
   }
});
document.querySelector("#discover").addEventListener("click", async () => {
   const button = document.querySelector("#discover");
   const found = document.querySelector("#found");
   button.disabled = true;
   found.textContent = "Searching local network interfaces...";
   try {
      const response = await fetch("/api/discover");
      const data = await response.json();
      found.replaceChildren();
      if (!data.radios.length) found.textContent = "No K4 found. Enter its IP address if discovery is blocked by a router.";
      for (const radio of data.radios) {
         const choice = document.createElement("button");
         choice.type = "button";
         choice.textContent = `${radio.model} at ${radio.ip}`;
         choice.addEventListener("click", () => { document.querySelector("#radio-ip").value = radio.ip; });
         found.append(choice);
      }
   } catch {
      found.textContent = "Discovery failed. Enter the radio IP address manually.";
   }
   button.disabled = false;
});
setInterval(async () => {
   if (!isLive()) return;
   try {
      const response = await fetch("/api/status");
      liveSnapshot = await response.json();
      connection.textContent = `${liveSnapshot.ip || "No radio chosen"}: ${liveSnapshot.state}`;
   } catch {
      liveSnapshot = { state: "off" };
      connection.textContent = "Local server is not running.";
   }
}, 250);
