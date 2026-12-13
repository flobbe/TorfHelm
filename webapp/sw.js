// Service worker: offline use after the first visit (F-APP-20).
//
// App files: served from the cache at once and refreshed in the background,
// so a new version is active from the next start on.
// Firmware (also the extra images for USB, F-USB-11) and its changelog: always fetched fresh if possible,
// the cached copy is the fallback (F-OTA-1).

// Add new app files to APP_FILES. scripts/deploy-*.sh replace the cache name on every deployment.
const CACHE = 'helme-v1';
const APP_FILES = [
  './',
  'index.html',
  'manifest.webmanifest',
  'css/app.css',
  'js/main.js',
  'js/editor.js',
  'js/color-picker.js',
  'js/changelog.js',
  'js/presets.js',
  'changelog.json',
  'js/firmware.js',
  'js/helmet.js',
  'js/library.js',
  'js/player.js',
  'js/protocol.js',
  'js/ui.js',
  'js/md5.js',
  'js/usb-flash.js',
  'js/usb-panel.js',
  'vendor/esptool-js/esptool.js',
  'icons/icon.svg',
  'icons/icon-192.png',
  'icons/icon-512.png',
  'icons/icon-maskable-512.png',
];

self.addEventListener('install', event => {
  // cache: 'reload' bypasses the browser's HTTP cache, otherwise a new version could be
  // filled with stale CSS/JS next to a fresh index.html.
  event.waitUntil(caches.open(CACHE).then(cache =>
    cache.addAll(APP_FILES.map(url => new Request(url, { cache: 'reload' })))));
  self.skipWaiting();
});

self.addEventListener('activate', event => {
  event.waitUntil(caches.keys().then(keys =>
    Promise.all(keys.filter(key => key !== CACHE).map(key => caches.delete(key)))));
  self.clients.claim();
});

async function networkFirst(request) {
  const cache = await caches.open(CACHE);
  try {
    const response = await fetch(request, { cache: 'no-cache' });
    if (response.ok) cache.put(request, response.clone());
    return response;
  } catch {
    return (await cache.match(request)) ?? Response.error();
  }
}

async function staleWhileRevalidate(request, event) {
  const cache = await caches.open(CACHE);
  const cached = await cache.match(request, { ignoreSearch: true });
  const update = fetch(request, { cache: 'no-cache' }).then(response => {
    if (response.ok) cache.put(request, response.clone());
    return response;
  });
  if (cached) {
    event.waitUntil(update.catch(() => {}));
    return cached;
  }
  return update;
}

self.addEventListener('fetch', event => {
  const url = new URL(event.request.url);
  if (event.request.method !== 'GET' || url.origin !== self.location.origin) return;
  if (url.pathname.includes('/firmware/') || url.pathname.endsWith('/changelog.json')) {
    event.respondWith(networkFirst(event.request));
  } else {
    event.respondWith(staleWhileRevalidate(event.request, event));
  }
});
