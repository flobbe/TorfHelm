// Firmware changelog shown under "Wartung" (F-APP-19a). Entries live in changelog.json,
// newest first: [{ version, date, changes: [text, ...] }].

import { compareVersions } from './protocol.js';
import { h } from './ui.js';

const CHANGELOG_URL = 'changelog.json';

let entries = [];
let open = false;  // stays open across re-renders of the maintenance section

export async function loadChangelog() {
  try {
    const response = await fetch(CHANGELOG_URL, { cache: 'no-cache' });
    entries = response.ok ? await response.json() : [];
  } catch {
    entries = [];
  }
}

// installed: firmware version on the helmet, or null if unknown (USB).
// Versions newer than the installed one are marked as new.
export function changelogView(installed = null) {
  if (!Array.isArray(entries) || entries.length === 0) return null;
  const details = h('details', { class: 'changelog', open },
    h('summary', {}, 'Änderungen anzeigen'),
    h('ul', {}, entries.map(entry => {
      const isNew = installed && compareVersions(entry.version, installed) > 0;
      return h('li', { class: isNew ? 'new' : '' },
        h('div', { class: 'cl-head' },
          h('b', {}, entry.version),
          entry.date ? h('span', { class: 'muted' }, formatDate(entry.date)) : null,
          isNew ? h('span', { class: 'badge new' }, 'neu') : null,
          installed === entry.version ? h('span', { class: 'badge' }, 'installiert') : null),
        h('ul', {}, (entry.changes ?? []).map(text => h('li', {}, text))));
    })));
  details.addEventListener('toggle', () => { open = details.open; });
  return details;
}

function formatDate(iso) {
  const [year, month, day] = iso.split('-');
  return `${Number(day)}.${Number(month)}.${year}`;
}
