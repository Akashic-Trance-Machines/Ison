// SPDX-License-Identifier: MPL-2.0
// Ison in the browser, offline too: the page, its engine and its fonts kept after the first visit. A new version (the
// name below) replaces them; until it is fetched, the kept one plays.
const CACHE = "ison-web-7";
const FILES = ["./", "index.html", "app.css", "app.js", "worklet.js", "ison.wasm", "manifest.webmanifest", "icon-192.png",
  "icon-512.png", "../fonts/fonts.css", "../fonts/Barlow-400.woff2", "../fonts/Barlow-600.woff2",
  "../fonts/BarlowSemiCondensed-600.woff2", "../fonts/BarlowSemiCondensed-700.woff2"];
self.addEventListener("install", (e) => e.waitUntil(caches.open(CACHE).then((c) => c.addAll(FILES)).then(() => self.skipWaiting())));
self.addEventListener("activate", (e) => e.waitUntil(caches.keys().then((ks) =>
  Promise.all(ks.filter((k) => k.startsWith("ison-web-") && k !== CACHE).map((k) => caches.delete(k)))).then(() => self.clients.claim())));
// the network first (a new version as soon as there is one), the kept copy when offline
self.addEventListener("fetch", (e) => {
  if (e.request.method !== "GET") return;
  e.respondWith(fetch(e.request).then((r) => {
    if (r.ok && new URL(e.request.url).origin === location.origin) { const copy = r.clone(); caches.open(CACHE).then((c) => c.put(e.request, copy)); }
    return r;
  }).catch(() => caches.match(e.request)));
});
