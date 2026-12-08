"use strict";

import { networkInterfaces } from "node:os";

const root = import.meta.dir;
const clientPath = `${root}/k4_client${process.platform === "win32" ? ".exe" : ""}`;
const port = Number(Bun.env.SLICEOLED_PORT || 8764);
let client = null;
let radioIp = "";
let snapshot = { state: "no-radio" };

function validIp(ip) {
   const parts = ip.split(".");
   return parts.length === 4 && parts.every((part) => /^\d{1,3}$/.test(part) && Number(part) <= 255);
}

async function readClient(processHandle) {
   const decoder = new TextDecoder();
   let pending = "";
   for await (const chunk of processHandle.stdout) {
      pending += decoder.decode(chunk, { stream: true });
      let newline;
      while ((newline = pending.indexOf("\n")) >= 0) {
         const line = pending.slice(0, newline);
         pending = pending.slice(newline + 1);
         try {
            if (client === processHandle) snapshot = JSON.parse(line);
         } catch (error) {
            console.error("Invalid K4 client output:", error);
         }
      }
   }
   if (client === processHandle) {
      client = null;
      snapshot = { state: "off" };
   }
}

function connect(ip) {
   if (client) client.kill();
   client = null;
   radioIp = ip;
   snapshot = { state: ip ? "starting" : "no-radio" };
   if (!ip) return;
   client = Bun.spawn([clientPath, ip], { stdout: "pipe", stderr: "inherit" });
   void readClient(client);
}

async function discover() {
   const addresses = Object.values(networkInterfaces()).flat().filter((address) =>
      address && address.family === "IPv4" && !address.internal).map((address) => address.address);
   const replies = await Promise.all(addresses.map(async (address) => {
      const probe = Bun.spawn([clientPath, "--discover", address], { stdout: "pipe", stderr: "inherit" });
      const output = await new Response(probe.stdout).text();
      await probe.exited;
      return output.split("\n").filter(Boolean).map((line) => JSON.parse(line));
   }));
   return [...new Map(replies.flat().map((radio) => [radio.ip, radio])).values()];
}

Bun.serve({
   hostname: "127.0.0.1",
   port,
   async fetch(request) {
      const url = new URL(request.url);
      if (url.pathname === "/api/status") {
         return Response.json({ ...snapshot, ip: radioIp });
      }
      if (url.pathname === "/api/discover") {
         try {
            return Response.json({ radios: await discover() });
         } catch (error) {
            return new Response(String(error), { status: 500 });
         }
      }
      if (url.pathname === "/api/connect" && request.method === "POST") {
         const body = await request.json();
         const ip = String(body.ip || "").trim();
         if (ip && !validIp(ip)) return new Response("Enter a valid IPv4 address.", { status: 400 });
         connect(ip);
         return Response.json({ ip });
      }
      const path = url.pathname === "/" ? "index.html" : url.pathname.slice(1);
      if (path !== "index.html" && path !== "preview.js") return new Response("Not found", { status: 404 });
      return new Response(Bun.file(`${root}/${path}`));
   }
});

console.log(`SliceOled desktop preview: http://127.0.0.1:${port}/`);
