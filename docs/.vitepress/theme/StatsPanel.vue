<script setup>
import { ref, computed, onMounted } from 'vue'

// Reads a static file, never the GoatCounter API.
//
// The country and version breakdowns need an authenticated call, and a GitHub
// Pages site is public — a token in this component would be a token on the
// internet. A scheduled workflow does the authenticated half with the key held
// as a repo secret and commits only the aggregate numbers, so this page reads a
// plain JSON file that is safe for anyone to see. See PRIVACY.md.
//
// No external requests at all: the whole panel is this one same-origin fetch.
const stats = ref(null)

onMounted(async () => {
  try {
    const r = await fetch('/SonosESP/stats.json', { cache: 'no-cache' })
    if (!r.ok) throw new Error(String(r.status))
    stats.value = await r.json()
  } catch {
    // panel stays hidden; a missing counter is not worth an error box
  }
})

// The numbers are shown as they are, at once. Nothing counts up or rolls: a
// number on its way to the real one is a wrong number while it travels.
const panels = computed(() => (stats.value?.panels ?? 0).toLocaleString('en-US'))

// The three most common versions. The file lists every version that reported
// in; the long tail is single panels.
const versions = computed(() => (stats.value?.versions ?? []).slice(0, 3))

// Bars are relative to the biggest row in their OWN list, not to the headline.
//
// The headline counts unique panels; this list counts boots, so it does not sum
// to it. Sizing against the list's own maximum keeps the top row full width and
// every other row an honest share of it.
function barPct(n, rows) {
  const max = Math.max(1, ...rows.map(r => r.count))
  return Math.max(2, Math.round((n / max) * 100))
}

const updated = computed(() => stats.value?.updated
  ? new Date(stats.value.updated).toLocaleDateString(undefined, { year: 'numeric', month: 'short', day: 'numeric' })
  : '')
</script>

<template>
  <section v-if="stats" class="sp">
    <div class="sp-head">
      <p class="sp-num">{{ panels }}</p>
      <p class="sp-label">panels running SonosESP</p>
    </div>

    <div class="sp-grid">
      <!-- Names, no counts.
           GoatCounter reports locations per session while the rest of this panel
           counts startups, and the API exposes no per-country startup figure. So
           any number here would sit next to the others using a different
           denominator and simply look wrong. -->
      <div v-if="stats.countries?.length" class="sp-card">
        <h3>Countries <span>{{ stats.countries.length }}</span></h3>
        <ul class="sp-places">
          <li v-for="c in stats.countries" :key="c.code">{{ c.name }}</li>
        </ul>
      </div>

      <div v-if="versions.length" class="sp-card">
        <h3>Versions</h3>
        <ul class="sp-list">
          <li v-for="v in versions" :key="v.version">
            <span class="sp-name">{{ v.version }}</span>
            <span class="sp-bar"><i :style="{ width: barPct(v.count, versions) + '%' }" /></span>
            <span class="sp-n">{{ v.count }}</span>
          </li>
        </ul>
        <!-- Names the unit this list counts: the headline is unique panels,
             the rows are startups. -->
        <p v-if="stats.boots" class="sp-unit">
          Startups<span v-if="stats.windowDays"> in the last {{ stats.windowDays }} days</span>: {{ stats.boots.toLocaleString('en-US') }}
        </p>
      </div>
    </div>

    <p class="sp-foot">
      Counted anonymously at startup. It can be turned off on the panel.
      <a href="https://github.com/OpenSurface/SonosESP/blob/main/PRIVACY.md" target="_blank" rel="noopener">What is sent</a><span v-if="updated">. Updated {{ updated }}.</span>
    </p>
  </section>
</template>

<style scoped>
.sp { margin: 0 auto; max-width: 900px; font-family: var(--au-sans); }
.sp-head { text-align: center; margin-bottom: 32px; }

.sp-num {
  margin: 0; font-size: clamp(3.4rem, 12vw, 5.5rem); line-height: 1; font-weight: 700;
  letter-spacing: -.045em; font-variant-numeric: tabular-nums; color: var(--au-ink);
}
.sp-label { margin: 10px 0 0; font-size: 1.05rem; line-height: 1.4; color: var(--au-ink2); }

.sp-grid { display: grid; gap: 14px; grid-template-columns: 1fr; }
@media (min-width: 720px) { .sp-grid { grid-template-columns: 1fr 1fr; } }

.sp-card {
  padding: 22px 24px 24px; border-radius: 20px;
  border: 1px solid var(--au-line); background: var(--au-fill);
}
.sp-card h3 {
  display: flex; justify-content: space-between; margin: 0 0 16px; border: 0;
  font-size: 11px; line-height: 1.4; letter-spacing: .15em; text-transform: uppercase;
  color: var(--au-ink3); font-weight: 600;
}
.sp-card h3 span { letter-spacing: 0; font-variant-numeric: tabular-nums; }

.sp-places { list-style: none; margin: 0; padding: 0; display: flex; flex-wrap: wrap; gap: 6px; }
.sp-places li {
  padding: 5px 12px; border-radius: 999px; border: 1px solid var(--au-line);
  font-size: 13.5px; line-height: 1.4; color: var(--au-ink2);
}

.sp-list { list-style: none; margin: 0; padding: 0; display: grid; gap: 14px; }
.sp-list li {
  display: grid; grid-template-columns: 3.2rem 1fr 2.2rem; align-items: center; gap: 14px;
  font-size: 15px; font-variant-numeric: tabular-nums;
}
.sp-name { font-weight: 600; color: var(--au-ink); }
.sp-bar { height: 6px; border-radius: 3px; background: var(--au-fill2); overflow: hidden; }
.sp-bar i { display: block; height: 100%; border-radius: 3px; background: var(--acc, var(--au-accent)); }
.sp-n { text-align: right; font-size: 14px; color: var(--au-ink2); }
.sp-unit { margin: 18px 0 0; padding-top: 14px; border-top: 1px solid var(--au-line); font-size: 13.5px; line-height: 1.5; color: var(--au-ink3); font-variant-numeric: tabular-nums; }

.sp-foot { margin: 20px 0 0; text-align: center; font-size: 13.5px; line-height: 1.6; color: var(--au-ink3); }
.sp-foot a {
  color: var(--au-ink2); font-weight: 600; text-decoration: underline;
  text-decoration-color: var(--au-line2); text-underline-offset: 3px;
}
.sp-foot a:hover { color: var(--au-ink); }
</style>
