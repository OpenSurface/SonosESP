<script setup lang="ts">
import { computed, ref } from 'vue'
import data from './changelog.json'

/* The "What's new" page: every release as one entry on a timeline, each change
   tagged New, Better or Fixed, with a filter on top.

   The list itself is changelog.json, newest first, and nothing here needs
   touching to add a release. scripts/changelog.py writes that file: `add` puts
   a change into the entry whose version is null ("Next release"), and
   scripts/bump_version.py turns that entry into the release on every stable
   bump. Write entries for someone holding the panel: what they see, where the
   setting is. Work nobody can see belongs in the GitHub release notes.

   Lists are built from <div>s on purpose. custom.css styles .vp-doc ol/ul/li
   for the guide pages (numbered steps, accent markers), and those rules would
   land on a real list here. */

type ChangeTag = 'new' | 'better' | 'fix'
interface Change { tag: ChangeTag; lead: string; text: string }
interface Release {
  /** '2.6.1', or null for work that is not released yet. */
  version: string | null
  /** YYYY-MM-DD; empty for the unreleased entry. */
  date: string
  title: string
  /** Optional line under the list, for something that is not a change. */
  note?: string
  items: Change[]
}
const RELEASES = data as Release[]
/* Shown under the unreleased entry. Kept here, not in the data, so it goes
   away by itself when the entry becomes a release. */
const TESTING_NOTE = 'These changes are being tested on real panels. They reach the Nightly channel first, then Stable.'

const REPO = 'https://github.com/OpenSurface/SonosESP'
const TAGS: { key: ChangeTag; label: string }[] = [
  { key: 'new', label: 'New' },
  { key: 'better', label: 'Better' },
  { key: 'fix', label: 'Fixed' },
]
const LABEL = Object.fromEntries(TAGS.map((t) => [t.key, t.label])) as Record<ChangeTag, string>
/* Written out, not toLocaleDateString(): the server and the browser must print
   the same text or the page re-renders on load. */
const MONTHS = ['January', 'February', 'March', 'April', 'May', 'June', 'July',
  'August', 'September', 'October', 'November', 'December']

const active = ref<ChangeTag | 'all'>('all')

function fmtDate(iso: string) {
  const [y, m, d] = iso.split('-').map(Number)
  return `${d} ${MONTHS[m - 1]} ${y}`
}
/* x.y.0 opens a series and gets the larger heading; x.y.z is a follow-up. */
function isSeries(r: Release) {
  return r.version === null || r.version.endsWith('.0')
}
const latest = RELEASES.find((r) => r.version !== null)?.version

const counts = computed(() => {
  const c: Record<string, number> = { all: 0, new: 0, better: 0, fix: 0 }
  for (const r of RELEASES) for (const i of r.items) { c.all++; c[i.tag]++ }
  return c
})
const rows = computed(() => RELEASES.map((r) => ({
  r,
  id: r.version === null ? 'next' : 'v' + r.version.replace(/\./g, '-'),
  items: active.value === 'all' ? r.items : r.items.filter((i) => i.tag === active.value),
})))
const released = RELEASES.filter((r) => r.version !== null)
const since = released.length ? fmtDate(released[released.length - 1].date).replace(/^\d+ /, '') : ''
</script>

<template>
  <div class="cl vp-raw">
    <div class="cl-bar">
      <div class="cl-filter" role="group" aria-label="Show">
        <button type="button" class="cl-f" :aria-pressed="active === 'all'" @click="active = 'all'">
          Everything <span class="cl-n">{{ counts.all }}</span>
        </button>
        <button
          v-for="t in TAGS" :key="t.key" type="button" class="cl-f" :class="t.key"
          :aria-pressed="active === t.key" @click="active = t.key"
        >
          {{ t.label }} <span class="cl-n">{{ counts[t.key] }}</span>
        </button>
      </div>
      <p class="cl-sum">{{ released.length }} releases since {{ since }}</p>
    </div>

    <div class="cl-list">
      <section
        v-for="row in rows" v-show="row.items.length" :key="row.id"
        class="cl-rel" :class="{ next: row.r.version === null, series: isSeries(row.r), latest: row.r.version === latest }"
      >
        <div class="cl-rail" aria-hidden="true"><span class="cl-dot" /></div>
        <div class="cl-body">
          <div class="cl-head">
            <h2 :id="row.id" class="cl-ver">
              <a :href="'#' + row.id">{{ row.r.version === null ? 'Next release' : row.r.version }}</a>
            </h2>
            <span v-if="row.r.version === null" class="cl-pill test">In testing</span>
            <span v-else-if="row.r.version === latest" class="cl-pill">Latest</span>
            <time v-if="row.r.date" class="cl-date" :datetime="row.r.date">{{ fmtDate(row.r.date) }}</time>
          </div>
          <p class="cl-title">{{ row.r.title }}</p>
          <div class="cl-items" role="list">
            <div v-for="(it, n) in row.items" :key="n" class="cl-item" role="listitem">
              <span class="cl-tag" :class="it.tag">{{ LABEL[it.tag] }}</span>
              <span class="cl-text"><b>{{ it.lead }}</b> {{ it.text }}</span>
            </div>
          </div>
          <p v-if="row.r.version === null" class="cl-note">{{ TESTING_NOTE }}</p>
          <p v-else-if="row.r.note" class="cl-note">{{ row.r.note }}</p>
          <a
            v-if="row.r.version !== null" class="cl-gh"
            :href="`${REPO}/releases/tag/v${row.r.version}`" target="_blank" rel="noopener"
          >Full notes on GitHub</a>
        </div>
      </section>
    </div>

    <p class="cl-older">
      Releases before 2.0.0 are on
      <a :href="`${REPO}/releases`" target="_blank" rel="noopener">GitHub</a>.
    </p>
  </div>
</template>

<style scoped>
.cl { font-family: var(--au-sans); margin-top: 30px; }

/* ---- filter ---- */
.cl-bar {
  display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between;
  gap: 12px 18px; padding-bottom: 22px; border-bottom: 1px solid var(--au-line);
}
.cl-filter { display: flex; flex-wrap: wrap; gap: 8px; }
.cl-f {
  display: inline-flex; align-items: center; gap: 8px;
  padding: 7px 14px; border-radius: 999px;
  border: 1px solid var(--au-line2); background: transparent;
  font: 600 13px/1 var(--au-sans); color: var(--au-ink2); cursor: pointer;
  transition: background .18s, border-color .18s, color .18s;
}
.cl-f:hover { background: var(--au-fill2); color: var(--au-ink); }
.cl-f:focus-visible { outline: 2px solid var(--au-accent); outline-offset: 2px; }
.cl-f[aria-pressed='true'] {
  background: var(--au-ink); border-color: var(--au-ink); color: var(--au-ground);
}
.cl-n { font-weight: 500; font-variant-numeric: tabular-nums; opacity: .62; }
.cl-sum { margin: 0; font-size: 13px; line-height: 1.4; color: var(--au-ink3); }

/* ---- timeline ---- */
.cl-list { padding-top: 6px; }
.cl-rel { display: grid; grid-template-columns: 26px minmax(0, 1fr); }
.cl-rail { position: relative; }
.cl-rail::before {
  content: ''; position: absolute; left: 4px; top: 0; bottom: 0; width: 1px;
  background: var(--au-line2);
}
.cl-rel:first-child .cl-rail::before { top: 44px; }
.cl-rel.next:first-child .cl-rail::before { top: 59px; }
.cl-rel:last-child .cl-rail::before { bottom: auto; height: 46px; }
.cl-dot {
  position: absolute; left: 0; top: 39px; width: 9px; height: 9px; border-radius: 50%;
  background: var(--au-ground); border: 1.5px solid var(--au-ink3);
}
.cl-rel.series .cl-dot { top: 44px; }
.cl-rel.latest .cl-dot, .cl-rel.next .cl-dot {
  background: var(--au-accent); border-color: var(--au-accent);
  box-shadow: 0 0 0 4px var(--au-accent-soft);
}
.cl-body { padding: 30px 0 30px 8px; min-width: 0; }
.cl-rel + .cl-rel .cl-body { border-top: 1px solid var(--au-line); }

/* The unreleased entry sits in a card so it does not read as a release. */
.cl-rel.next .cl-body {
  margin: 24px 0 26px 8px; padding: 22px 24px 24px;
  border: 1px solid var(--au-line2); border-radius: 20px; background: var(--au-fill);
}
.cl-rel.next .cl-dot { top: 59px; }
.cl-rel.next + .cl-rel .cl-body { border-top: 0; padding-top: 14px; }
.cl-rel.next + .cl-rel .cl-dot { top: 21px; }
.cl-rel.next + .cl-rel.series .cl-dot { top: 25px; }

/* ---- one release ---- */
.cl-head { display: flex; flex-wrap: wrap; align-items: baseline; gap: 6px 12px; }
.cl-ver {
  margin: 0; padding: 0; border: 0;
  font-size: 1.22rem; font-weight: 700; line-height: 1.25; letter-spacing: -.02em;
  font-variant-numeric: tabular-nums; scroll-margin-top: 96px;
}
.cl-rel.series .cl-ver { font-size: 1.62rem; }
.cl-ver a { color: var(--au-ink); text-decoration: none; font-weight: inherit; }
.cl-ver a:hover { color: var(--au-accent); }
.cl-date { font-size: 13px; color: var(--au-ink3); margin-left: auto; white-space: nowrap; }
.cl-pill {
  align-self: center; padding: 4px 10px; border-radius: 999px;
  font-size: 11px; font-weight: 700; letter-spacing: .08em; text-transform: uppercase; line-height: 1;
  color: var(--au-ok); background: color-mix(in srgb, var(--au-ok) 14%, transparent);
}
.cl-pill.test { color: var(--au-accent); background: var(--au-accent-soft); }
.cl-title {
  margin: 8px 0 0; font-size: 1.02rem; line-height: 1.5; font-weight: 500;
  color: var(--au-ink); text-wrap: pretty;
}
.cl-items { display: grid; gap: 11px; margin-top: 18px; }
.cl-item { display: grid; grid-template-columns: 62px minmax(0, 1fr); gap: 14px; align-items: baseline; }
.cl-tag {
  justify-self: start; padding: 4px 8px; border-radius: 7px;
  font-size: 10.5px; font-weight: 700; letter-spacing: .07em; text-transform: uppercase; line-height: 1;
}
.cl-tag.new    { color: var(--au-accent); background: var(--au-accent-soft); }
.cl-tag.better { color: var(--au-ok); background: color-mix(in srgb, var(--au-ok) 13%, transparent); }
.cl-tag.fix    { color: var(--au-ink2); background: var(--au-fill2); }
.cl-text { font-size: 15px; line-height: 1.62; color: var(--au-ink2); }
.cl-text b { font-weight: 600; color: var(--au-ink); }
.cl-note {
  margin: 18px 0 0; padding-left: 14px; border-left: 2px solid var(--au-line2);
  font-size: 13.5px; line-height: 1.6; color: var(--au-ink3);
}
.cl-gh {
  display: inline-block; margin-top: 16px;
  font-size: 13px; font-weight: 600; color: var(--au-ink3); text-decoration: none;
}
.cl-gh::after { content: ' \2197'; }
.cl-gh:hover { color: var(--au-accent); }
.cl-older { margin: 26px 0 0 34px; font-size: 14px; color: var(--au-ink3); }
.cl-older a { color: var(--au-accent); text-decoration: underline; text-underline-offset: 3px; }

@media (max-width: 560px) {
  .cl-rel { grid-template-columns: 18px minmax(0, 1fr); }
  .cl-body { padding-left: 4px; }
  .cl-rel.next .cl-body { margin-left: 4px; padding: 18px 16px 20px; }
  .cl-date { margin-left: 0; flex-basis: 100%; }
  .cl-items { gap: 16px; }
  .cl-item { grid-template-columns: 1fr; gap: 5px; }
  .cl-older { margin-left: 22px; }
}
</style>
