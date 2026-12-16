<script setup lang="ts">
import { ref, computed, watch, onMounted, onUnmounted, nextTick } from 'vue'
import { withBase } from 'vitepress'
import AuraFrame from './AuraFrame.vue'
import KofiButton from './KofiButton.vue'

/* ── The colours ────────────────────────────────────────────────────────────
   On the panel, the accent comes from the album cover. On this page it comes
   from the CAPTURE in view: `acc` is the colour the firmware actually painted
   there, sampled with PIL from the webp (the play disc, the clock colon, the
   progress fill). `tone` and `tone2` are the cover's own hues, lifted, for the
   light around the frames and the hero's aurora.

   Sampled values, docs/public/aura/*.webp:
     player            play disc   #EEE6DE   (ink on navy, so warm white)
     update-popup      play disc   #FFAE73
     settings-screen   slider fill #FFAE73
     settings-appearance, settings-clock, settings-system
                       pill fill   #FE9274   (an orange cover in the mini player)
     clock-aura, clock-aura-photo, clock-sleeve, clock-orbit,
     clock-hairline    play disc   #A57264   (lifted to #C48C7B, see `clay`)
     clock-almanac     play disc   #CE7A2A   (an amber cover, see `ember`)
     clock-tuner       digits      #F6B35A   (the Amber theme's own gold)
     clock-aura-mono, lyrics, rooms, queue, library, settings-speakers
                       play disc   #EEE6DE   (a black and white cover)
   Every one of them is light enough to pass WCAG AA as text on the page's
   #0B0B0C ground, and the buttons filled with them carry #14110E ink. The
   terracotta cover's #A57264 only just passes (4.9:1, and 4.6:1 under button
   ink), so `clay` lifts it to #C48C7B (6.9:1) for the page; the captures keep
   the panel's own colour. The Almanac's #CE7A2A passes as it is (6.0:1, and
   5.8:1 under button ink). */
type Pal = { acc: string; tone: string; tone2: string }
const PAL = {
  navy:   { acc: '#EEE6DE', tone: '#4F6BB5', tone2: '#2B3FA0' },
  orange: { acc: '#FFAE73', tone: '#C2470F', tone2: '#8E1F16' },
  coral:  { acc: '#FE9274', tone: '#C2401E', tone2: '#7A2214' },
  mono:   { acc: '#EEE6DE', tone: '#8C8780', tone2: '#55524D' },
  gold:   { acc: '#F6B35A', tone: '#B87A20', tone2: '#7A4A12' },
  clay:   { acc: '#C48C7B', tone: '#8A5446', tone2: '#4E2C24' },
  ember:  { acc: '#CE7A2A', tone: '#9A4E14', tone2: '#50200A' },
} satisfies Record<string, Pal>

/* ── Hero: the slab cycles through three captures ────────────────────────── */
const heroShots = [
  { src: '/aura/clock-aura-photo.webp', pal: PAL.clay, name: 'Clock, Aura face',
    alt: 'The Aura clock face over a photo of a river between trees under a purple dusk sky: a heavy hour and a light minute, the date, the weather and the playing track' },
  { src: '/aura/player.webp', pal: PAL.navy, name: 'Player',
    alt: 'The SonosESP player: the album cover on the left, and on the right the room, the track, a progress bar, transport buttons and volume' },
  { src: '/aura/clock-tuner.webp', pal: PAL.gold, name: 'Clock, Tuner face',
    alt: 'The Tuner clock face: the time in gold, a day band and a track band with needles, the weather and a mini player' },
]
const heroIdx = ref(0)
const HERO_MS = 6000
let heroTimer: ReturnType<typeof setInterval> | undefined
let heroVisible = true
let reduced = false
function restartHero() {
  clearInterval(heroTimer)
  // Under prefers-reduced-motion nothing cycles: one screen, one accent.
  if (reduced || !heroVisible) return
  heroTimer = setInterval(() => { heroIdx.value = (heroIdx.value + 1) % heroShots.length }, HERO_MS)
}
function pickHero(i: number) { heroIdx.value = i; restartHero() }

/* ── Cover colour: three tracks, three accents ───────────────────────────── */
const records = [
  { src: '/aura/clock-aura.webp', pal: PAL.clay, title: 'The Moon Touches Your Shoulder', artist: 'Porcupine Tree',
    alt: 'The Aura clock face while The Moon Touches Your Shoulder by Porcupine Tree plays: a dusty terracotta play disc and progress bar on a dark ground' },
  { src: '/aura/clock-aura-mono.webp', pal: PAL.mono, title: 'Hopopono', artist: 'GoGo Penguin',
    alt: 'The Aura clock face while Hopopono by GoGo Penguin plays: a black and white cover, so a warm white play disc and progress bar' },
  { src: '/aura/player.webp', pal: PAL.navy, title: 'Le miroir', artist: 'Alcest',
    alt: 'The player while Le miroir by Alcest plays: a warm white play disc and progress bar on a near-black ground' },
]
const recIdx = ref(0)

/* ── Clock faces ─────────────────────────────────────────────────────────── */
const faces = [
  { src: '/aura/clock-aura.webp', pal: PAL.clay, name: 'Aura',
    alt: 'The Aura clock face: a heavy hour and a light minute, the date, the weather and the playing track' },
  { src: '/aura/clock-sleeve.webp', pal: PAL.clay, name: 'Sleeve',
    alt: 'The Sleeve clock face: the album cover fills the left half, the time, the date and the weather beside it' },
  { src: '/aura/clock-almanac.webp', pal: PAL.ember, name: 'Almanac',
    alt: 'The Almanac clock face: the time under a sun arc for the day, the forecast along it, the playing track below' },
  { src: '/aura/clock-tuner.webp', pal: PAL.gold, name: 'Tuner',
    alt: 'The Tuner clock face: the time in gold, a day band and a track band with needles, and the weather' },
  { src: '/aura/clock-orbit.webp', pal: PAL.clay, name: 'Orbit',
    alt: 'The Orbit clock face: clock hands inside a ring that shows the track, with the date, the weather and the track beside it' },
  { src: '/aura/clock-hairline.webp', pal: PAL.clay, name: 'Hairline',
    alt: 'The Hairline clock face: a light time over one thin line that shows the track, the date and the weather above' },
]
/* One face, four ways: what the per-face switches change. A small row under
   the face picker; it does not drive the page colour. */
const ways = [
  { src: '/aura/clock-aura.webp', name: 'The default switches',
    alt: 'The Aura face with its default switches: the time, the date, the weather and the playing track' },
  { src: '/aura/clock-aura-minimal.webp', name: 'Now playing and Weather off',
    alt: 'The Aura face with Now playing and Weather off: only the time and the date' },
  { src: '/aura/clock-aura-night.webp', name: 'Low light at night',
    alt: 'The Aura face at night with Low light at night on: the time and the date in dim red on black' },
  { src: '/aura/clock-aura-photo.webp', name: 'Photo background on',
    alt: "The Aura face with Photo background on, over Bing's photo of the day" },
]
const faceIdx = ref(0)
/* The two pickers above step by themselves while their section owns the page,
   until the visitor picks one. */
const AUTO_MS = 3800
let autoTimer: ReturnType<typeof setInterval> | undefined
const recAuto = ref(true)
const faceAuto = ref(true)
function pickRec(i: number) { recIdx.value = i; recAuto.value = false }
function pickFace(i: number) { faceIdx.value = i; faceAuto.value = false }

/* ── Settings ────────────────────────────────────────────────────────────────
   Six sections on the panel, five listed and pictured. The Network page is
   left out on purpose: a capture of it shows the owner's Wi-Fi name and
   address. */
const pages = [
  { name: 'Appearance', src: '/aura/settings-appearance.webp', pal: PAL.coral,
    note: 'Theme (Aura, Immersive or Amber), colour, lyrics.',
    alt: 'Settings, Appearance: three theme cards and the colour setting' },
  { name: 'Screen', src: '/aura/settings-screen.webp', pal: PAL.orange,
    note: 'Brightness, auto-dim, night mode.',
    alt: 'Settings, Screen: a brightness slider, auto-dim times, a dim level and night mode' },
  { name: 'Clock', src: '/aura/settings-clock.webp', pal: PAL.coral,
    note: 'When the clock shows, the face and what each face shows.',
    alt: 'Settings, Clock: when to show the clock, the delay, what to do when music starts, and the face with its Now playing switch' },
  { name: 'Speakers', src: '/aura/settings-speakers.webp', pal: PAL.mono,
    note: 'The room this panel controls, its volume, its group.',
    alt: 'Settings, Speakers: the Living Room speaker with its volume, and a button to find other speakers' },
  { name: 'System', src: '/aura/settings-system.webp', pal: PAL.coral,
    note: 'Version, updates, Stable or Nightly channel, restart.',
    alt: 'Settings, System: the installed version with a Check now button, the update channel, restart and recent restarts' },
]
const pageIdx = ref(0)

/* ── Which section owns the page colour ──────────────────────────────────── */
const sectionPal: Record<string, () => Pal> = {
  hero:     () => heroShots[heroIdx.value].pal,
  colour:   () => records[recIdx.value].pal,
  lyrics:   () => PAL.mono,
  rooms:    () => PAL.mono,
  library:  () => PAL.mono,
  clock:    () => faces[faceIdx.value].pal,
  settings: () => pages[pageIdx.value].pal,
  updates:  () => PAL.orange,
  install:  () => PAL.gold,
  stats:    () => PAL.orange,
  support:  () => PAL.orange,
}
const active = ref('hero')
const rootVars = computed(() => {
  const p = sectionPal[active.value]()
  return { '--acc': p.acc, '--tone': p.tone, '--tone2': p.tone2 }
})
/* Each section also carries its own colours as --sa / --st / --s2. They are
   only USED when the page cannot follow the scroll (no JS, or a viewport tall
   enough to show several sections at once): then every section is lit by its
   own capture instead of by the page. */
const secVars = (key: string) => {
  const p = sectionPal[key]()
  return { '--sa': p.acc, '--st': p.tone, '--s2': p.tone2 }
}
/* The hairline under the site bar takes the same accent (nav.css reads
   --nv-acc from <html>). Removed again when the visitor leaves the page. */
function paintBar() {
  document.documentElement.style.setProperty('--nv-acc', sectionPal[active.value]().acc)
}
const live = ref(false)
let ioReady = false
function onResize() { live.value = ioReady && window.innerHeight <= 1500 }

/* ── Hero motion ─────────────────────────────────────────────────────────────
   --p is how far the page has scrolled past the hero (0 to 1): the slab lies
   flat and steps back as it goes. Where the browser has scroll-driven
   animations, CSS drives --p and this script does nothing; elsewhere the
   scroll listener writes it.
   --mx / --my are the pointer over the hero (-1 to 1), eased here, and tilt
   the slab and shift the light behind it. Not on touch screens. */
const HERO_RANGE = 760
let cssScroll = false
let tx = 0, ty = 0, cx = 0, cy = 0, raf = 0
function onScroll() {
  if (!cssScroll && !reduced && heroEl.value) {
    heroEl.value.style.setProperty('--p', Math.min(1, Math.max(0, window.scrollY / HERO_RANGE)).toFixed(4))
  }
}
function step() {
  cx += (tx - cx) * 0.075
  cy += (ty - cy) * 0.075
  const el = heroEl.value
  if (el) {
    el.style.setProperty('--mx', cx.toFixed(4))
    el.style.setProperty('--my', cy.toFixed(4))
  }
  raf = Math.abs(tx - cx) > 0.0015 || Math.abs(ty - cy) > 0.0015 ? requestAnimationFrame(step) : 0
}
function kick() { if (!raf) raf = requestAnimationFrame(step) }
function onHeroMove(e: PointerEvent) {
  if (e.pointerType === 'touch' || !heroEl.value) return
  const r = heroEl.value.getBoundingClientRect()
  tx = Math.min(1, Math.max(-1, ((e.clientX - r.left) / r.width) * 2 - 1))
  ty = Math.min(1, Math.max(-1, ((e.clientY - r.top) / r.height) * 2 - 1))
  kick()
}
function onHeroLeave() { tx = 0; ty = 0; kick() }

let io: IntersectionObserver | null = null
let heroIo: IntersectionObserver | null = null
let stopBar: (() => void) | undefined
const root = ref<HTMLElement | null>(null)
const heroEl = ref<HTMLElement | null>(null)

onMounted(async () => {
  reduced = !!window.matchMedia?.('(prefers-reduced-motion: reduce)').matches
  cssScroll = !!window.CSS?.supports?.('animation-timeline: scroll()')
  window.addEventListener('scroll', onScroll, { passive: true })
  onScroll()
  if (!reduced && heroEl.value && window.matchMedia?.('(hover: hover) and (pointer: fine)').matches) {
    heroEl.value.addEventListener('pointermove', onHeroMove, { passive: true })
    heroEl.value.addEventListener('pointerleave', onHeroLeave, { passive: true })
  }

  if ('IntersectionObserver' in window && root.value) {
    // A thin line across the middle of the viewport: whichever section it sits
    // in owns the page colour.
    io = new IntersectionObserver((entries) => {
      for (const e of entries) if (e.isIntersecting) active.value = (e.target as HTMLElement).dataset.sec!
    }, { rootMargin: '-46% 0px -54% 0px' })
    root.value.querySelectorAll<HTMLElement>('[data-sec]').forEach((el) => io!.observe(el))
    // The hero only cycles while it can be seen.
    heroIo = new IntersectionObserver(([e]) => { heroVisible = e.isIntersecting; restartHero() })
    if (heroEl.value) heroIo.observe(heroEl.value)
    await nextTick()
    ioReady = true
    onResize()
    window.addEventListener('resize', onResize, { passive: true })
  }
  restartHero()
  paintBar()
  stopBar = watch(rootVars, paintBar)
  if (!reduced) {
    autoTimer = setInterval(() => {
      if (!live.value || document.hidden) return
      if (active.value === 'colour' && recAuto.value) recIdx.value = (recIdx.value + 1) % records.length
      if (active.value === 'clock' && faceAuto.value) faceIdx.value = (faceIdx.value + 1) % faces.length
    }, AUTO_MS)
  }
})
onUnmounted(() => {
  clearInterval(heroTimer)
  clearInterval(autoTimer)
  stopBar?.()
  document.documentElement.style.removeProperty('--nv-acc')
  if (raf) cancelAnimationFrame(raf)
  io?.disconnect(); heroIo?.disconnect()
  heroEl.value?.removeEventListener('pointermove', onHeroMove)
  heroEl.value?.removeEventListener('pointerleave', onHeroLeave)
  window.removeEventListener('scroll', onScroll)
  window.removeEventListener('resize', onResize)
})

const one = (src: string, alt: string) => [{ src, alt }]
</script>

<template>
  <div ref="root" class="hp" :class="{ live }" :style="rootVars">
    <div class="hp-wash" aria-hidden="true"></div>

    <main>
      <!-- ══ Hero ══════════════════════════════════════════════════════════ -->
      <section id="top" ref="heroEl" class="hero sec" data-sec="hero" :style="secVars('hero')">
        <!-- The light behind the device: slow blobs in the cover's colours. -->
        <div class="aurora" aria-hidden="true">
          <div class="au-in">
            <i class="bl b1"></i><i class="bl b2"></i><i class="bl b3"></i><i class="bl b4"></i>
            <i :key="heroIdx" class="pulse"></i>
          </div>
          <i class="grain"></i>
        </div>

        <div class="wrap hero-grid">
          <div class="copy">
            <h1>Sonos<span class="word">ESP</span></h1>
            <p class="sub">A touchscreen controller for Sonos, on the ESP32-P4.</p>
            <p class="lede">
              Firmware for the GUITION 4-inch and 7-inch panels. It shows the
              album cover, lyrics and a clock, and controls playback, volume and
              rooms. Installed from a browser over USB.
            </p>
            <div class="cta">
              <a class="btn acc" :href="withBase('/guide/install')">Install</a>
              <a class="btn ghost" :href="withBase('/guide/features')">Documentation</a>
            </div>
            <dl class="facts">
              <div><dt>Price</dt><dd>Free</dd></div>
              <div><dt>Source</dt><dd>Open, GPL-3.0</dd></div>
              <div><dt>Panels</dt><dd>4&Prime; and 7&Prime;</dd></div>
              <div><dt>Account</dt><dd>None</dd></div>
            </dl>
          </div>

          <figure class="stage">
            <div class="st-scroll"><div class="st-in"><div class="st-float">
              <AuraFrame slab motion eager :shots="heroShots" :index="heroIdx" />
            </div></div>
              <!-- Inside the scroll box, so the dots step back with the device. -->
              <div class="dots" role="group" aria-label="Screen shown">
                <button v-for="(s, i) in heroShots" :key="s.src" type="button"
                        :aria-pressed="i === heroIdx" :aria-label="s.name"
                        @click="pickHero(i)"></button>
              </div>
            </div>
          </figure>
        </div>
      </section>

      <!-- ══ Cover colour ══════════════════════════════════════════════════ -->
      <section id="colour" class="sec" data-sec="colour" :style="secVars('colour')">
        <div class="wrap">
          <header class="sh center" data-rv>
            <h2>Cover colour</h2>
            <p class="lede">
              On Aura, the player and the clock take their accent colour from
              the album cover and change it with each track. Covers without a
              usable colour get warm white.
            </p>
          </header>

          <div class="split wide-left">
            <AuraFrame :shots="records" :index="recIdx" data-rv="frame" />
            <ul class="records" data-rv>
              <li v-for="(r, i) in records" :key="r.src">
                <button type="button" class="rec" :aria-pressed="i === recIdx"
                        :class="{ auto: recAuto && live }"
                        :style="{ '--sw': r.pal.acc }" @click="pickRec(i)">
                  <span class="rec-sw" aria-hidden="true"></span>
                  <span class="rec-t">
                    <b>{{ r.title }}</b>
                    <span class="rec-a">{{ r.artist }}</span>
                  </span>
                </button>
              </li>
            </ul>
          </div>
          <p class="fine center" data-rv>
            Three themes: Aura, Immersive and Amber.
            <a :href="withBase('/guide/themes')">Themes</a>
          </p>
        </div>
      </section>

      <!-- ══ Lyrics ════════════════════════════════════════════════════════ -->
      <section id="lyrics" class="sec" data-sec="lyrics" :style="secVars('lyrics')">
        <div class="wrap split wide-right">
          <div class="txt" data-rv>
            <h2>Lyrics</h2>
            <p class="lede">
              Time-synced lyrics from
              <a href="https://lrclib.net/" target="_blank" rel="noopener">LRCLIB</a>.
              The current line is highlighted and the list scrolls with the song.
            </p>
            <p class="fine">Tracks without synced lyrics keep the cover.</p>
          </div>
          <AuraFrame :shots="one('/aura/lyrics.webp', 'Synced lyrics over the dimmed cover, the current line lit, with the player controls beside them')" data-rv="frame" />
        </div>
      </section>

      <!-- ══ Rooms, queue, sleep ═══════════════════════════════════════════ -->
      <section id="rooms" class="sec" data-sec="rooms" :style="secVars('rooms')">
        <div class="wrap">
          <header class="sh" data-rv>
            <h2>Rooms</h2>
            <p class="lede">
              Rooms, the queue and the sleep timer open as drawers over the player.
            </p>
          </header>
          <div class="trio">
            <figure data-rv style="--i: 0">
              <AuraFrame crop="drawer" :spill="false"
                         :shots="one('/aura/rooms.webp', 'The Rooms drawer: the Living Room speaker with its volume, and a button to find other speakers')" />
              <figcaption><b>Rooms</b><span>Pick a room, set its volume, group speakers.</span></figcaption>
            </figure>
            <figure data-rv style="--i: 1">
              <AuraFrame crop="drawer" :spill="false"
                         :shots="one('/aura/queue.webp', 'The Queue drawer: numbered tracks with their lengths, the current one marked')" />
              <figcaption><b>Queue</b><span>Upcoming tracks. Tap one to play it. Shuffle or clear.</span></figcaption>
            </figure>
            <figure data-rv style="--i: 2">
              <AuraFrame crop="drawer-short" :spill="false"
                         :shots="one('/aura/sleep-timer.webp', 'The Sleep timer drawer: buttons for 15, 30, 45, 60 and 90 minutes')" />
              <figcaption><b>Sleep timer</b><span>15, 30, 45, 60 or 90 minutes.</span></figcaption>
            </figure>
          </div>
        </div>
      </section>

      <!-- ══ Library ═══════════════════════════════════════════════════════ -->
      <section id="library" class="sec" data-sec="library" :style="secVars('library')">
        <div class="wrap split wide-left">
          <AuraFrame :shots="one('/aura/library.webp', 'The Library screen: tiles for Favorites, Sonos Playlists, Internet Radio, Music Library, Music Shares and Line-In, with a mini player underneath')" data-rv="frame" />
          <div class="txt" data-rv>
            <h2>Library</h2>
            <p class="lede">
              Lists what the speaker has. Items saved in the Sonos app play
              from here. No sign-in on the panel.
            </p>
            <a class="more" :href="withBase('/guide/sources')">Music sources <span aria-hidden="true">&#8594;</span></a>
          </div>
        </div>
      </section>

      <!-- ══ Clock faces ═══════════════════════════════════════════════════ -->
      <section id="clock" class="sec" data-sec="clock" :style="secVars('clock')">
        <div class="wrap">
          <header class="sh center" data-rv>
            <h2>Clock faces</h2>
            <p class="lede">
              Six faces. The clock comes up after a set time without a touch:
              always, or only while the music is paused or stopped. Each face
              has its own switches
              for the track, the weather, a photo and low light at night. When
              a song starts, it keeps the clock or shows the player, whichever
              you choose.
            </p>
          </header>
          <div class="faces-stage">
            <AuraFrame :shots="faces" :index="faceIdx" data-rv="frame" />
          </div>
          <div class="faces" role="group" aria-label="Clock face" data-rv>
            <button v-for="(f, i) in faces" :key="f.src" type="button" class="face"
                    :class="{ auto: faceAuto && live }"
                    :aria-pressed="i === faceIdx" :style="{ '--sw': f.pal.acc }"
                    @click="pickFace(i)">
              <span class="face-img">
                <img :src="withBase(f.src)" alt="" width="800" height="480" loading="lazy" decoding="async" />
              </span>
              <b>{{ f.name }}</b>
            </button>
          </div>
          <h3 class="ways-h" data-rv>One face, four ways</h3>
          <div class="ways" data-rv>
            <figure v-for="w in ways" :key="w.src">
              <span class="face-img">
                <img :src="withBase(w.src)" :alt="w.alt" width="800" height="480" loading="lazy" decoding="async" />
              </span>
              <figcaption>{{ w.name }}</figcaption>
            </figure>
          </div>
          <p class="fine center" data-rv>
            <a :href="withBase('/guide/themes#your-own-mix')">The switches on each face</a>
          </p>
        </div>
      </section>

      <!-- ══ Settings ══════════════════════════════════════════════════════ -->
      <section id="settings" class="sec" data-sec="settings" :style="secVars('settings')">
        <div class="wrap split wide-right">
          <div class="txt" data-rv>
            <h2>Settings</h2>
            <p class="lede">Six sections: Appearance, Screen, Clock, Speakers, Network and System.</p>
            <ol class="pages">
              <li v-for="(p, i) in pages" :key="p.name">
                <button type="button" class="page" :aria-pressed="i === pageIdx" @click="pageIdx = i">
                  <span class="n" aria-hidden="true"></span>
                  <span><b>{{ p.name }}</b><span class="d">{{ p.note }}</span></span>
                </button>
              </li>
            </ol>
          </div>
          <AuraFrame :shots="pages" :index="pageIdx" data-rv="frame" />
        </div>
      </section>

      <!-- ══ Updates ═══════════════════════════════════════════════════════ -->
      <section id="updates" class="sec" data-sec="updates" :style="secVars('updates')">
        <div class="wrap split wide-left">
          <AuraFrame :shots="one('/aura/update-popup.webp', 'The player with a pill across the top reading Version 2.5.0 is ready, and an Update button')" data-rv="frame" />
          <div class="txt" data-rv>
            <h2>Updates</h2>
            <p class="lede">
              Updates install over Wi-Fi. The player shows a notice when a new
              version is available.
            </p>
            <ul class="ticks">
              <li>Two channels: Stable (default) and Nightly.</li>
              <li>If a new version fails to start, the panel returns to the previous one.</li>
              <li>Wi-Fi and speaker settings are kept.</li>
            </ul>
            <a class="more" :href="withBase('/guide/updates')">Updating <span aria-hidden="true">&#8594;</span></a>
          </div>
        </div>
      </section>

      <!-- ══ What you need, and install ════════════════════════════════════ -->
      <section id="install" class="sec" data-sec="install" :style="secVars('install')">
        <div class="wrap">
          <div class="need">
            <div class="need-l" data-rv>
              <h2>What you need</h2>
              <div class="boards">
                <article class="board">
                  <p class="b-size">4&Prime;</p>
                  <dl>
                    <div><dt>Part</dt><dd>GUITION JC4880P443C</dd></div>
                    <div><dt>Screen</dt><dd>800 &times; 480, capacitive touch</dd></div>
                  </dl>
                </article>
                <article class="board">
                  <p class="b-size">7&Prime;</p>
                  <dl>
                    <div><dt>Part</dt><dd>GUITION JC1060P470C</dd></div>
                    <div><dt>Screen</dt><dd>1024 &times; 600, capacitive touch</dd></div>
                  </dl>
                </article>
              </div>
              <ul class="ticks also">
                <li>A Sonos system on the same network as the panel.</li>
                <li>2.4 GHz Wi-Fi.</li>
                <li>A USB-C data cable.</li>
                <li>Chrome, Edge or Opera on a computer, for the install.</li>
              </ul>
              <a class="more" :href="withBase('/guide/hardware')">Hardware <span aria-hidden="true">&#8594;</span></a>
            </div>

            <div class="steps-card" data-rv style="--i: 1">
              <h2 class="steps-h">Install</h2>
              <ol class="steps">
                <li><span class="n">1</span><span>Connect the panel to a computer with USB-C.</span></li>
                <li><span class="n">2</span><span>Open the install page, choose the panel and press Connect.</span></li>
                <li><span class="n">3</span><span>Join Wi-Fi on the panel. It finds the speakers on the network.</span></li>
              </ol>
              <a class="btn acc block" :href="withBase('/guide/install')">Install</a>
            </div>
          </div>

          <!-- Not lazy-loaded: four small photos, fetched at low priority, so the
               row is never a line of empty cards. -->
          <div class="homes" data-rv>
            <figure>
              <img :src="withBase('/community/kitchen-7in.jpg')" width="1100" height="825" decoding="async" fetchpriority="low"
                   alt="A 7-inch panel running SonosESP beside a Sonos speaker on a kitchen table" />
            </figure>
            <figure>
              <img :src="withBase('/community/bedside.jpg')" width="800" height="1173" decoding="async" fetchpriority="low"
                   alt="A 4-inch panel showing the clock on a bedside table, next to a lamp speaker" />
            </figure>
            <figure>
              <img :src="withBase('/community/brennan-b3.jpg')" width="1100" height="566" decoding="async" fetchpriority="low"
                   alt="A 4-inch panel on a stand on top of a hi-fi unit, showing a track playing" />
            </figure>
            <figure>
              <img :src="withBase('/community/brennan-b2.jpg')" width="1100" height="442" decoding="async" fetchpriority="low"
                   alt="A 4-inch panel beside a hi-fi unit, showing a track playing" />
            </figure>
          </div>
          <p class="fine center">Photos from users. They show earlier versions of the interface.</p>
        </div>
      </section>

      <!-- ══ Stats ═════════════════════════════════════════════════════════ -->
      <section id="stats" class="sec stats" data-sec="stats" :style="secVars('stats')">
        <div class="wrap">
          <StatsPanel />
        </div>
      </section>

      <!-- ══ Support ═══════════════════════════════════════════════════════ -->
      <section id="support" class="sec support" data-sec="support" :style="secVars('support')">
        <div class="wrap">
          <div class="sup" data-rv>
            <div class="sup-t">
              <h2>Support</h2>
              <p>SonosESP is free. If you use it, you can support its development on Ko-fi.</p>
            </div>
            <KofiButton size="lg" />
          </div>
        </div>
      </section>
    </main>

  </div>
</template>

<style scoped>
.hp {
  --ground: #0b0b0c;
  --ink: #f6f3ee;
  --ink2: rgba(246, 243, 238, .74);
  --ink3: rgba(246, 243, 238, .56);
  --line: rgba(246, 243, 238, .09);
  --line2: rgba(246, 243, 238, .18);
  --on-acc: #14110e;
  --fade: 1.1s cubic-bezier(.4, 0, .2, 1);
  --out: cubic-bezier(.16, .8, .2, 1);
  position: relative; isolation: isolate;
  background: var(--ground); color: var(--ink);
  font-family: var(--au-sans); font-size: 16px; line-height: 1.6;
  /* --acc, --tone and --tone2 are registered colours (custom.css), so this
     transition eases every glow, button and accent word on the page together. */
  transition: --acc var(--fade), --tone var(--fade), --tone2 var(--fade);
}
/* Without a page that follows the scroll, each section wears its own colours. */
.hp:not(.live) .sec { --acc: var(--sa); --tone: var(--st); --tone2: var(--s2); }

/* The room's light: a soft wash from the top of the viewport. It tints, it
   does not fill: the ground stays near-black. */
.hp-wash {
  position: fixed; inset: 0 0 auto 0; height: min(100vh, 1100px); z-index: -1; pointer-events: none;
  background:
    radial-gradient(64% 58% at 80% -6%, color-mix(in oklab, var(--tone) 26%, transparent), transparent 72%),
    radial-gradient(46% 44% at 4% 4%, color-mix(in oklab, var(--tone2) 16%, transparent), transparent 72%);
}
.hp:not(.live) .hp-wash { position: absolute; }

.wrap { max-width: 1360px; margin: 0 auto; padding: 0 32px; }
a { color: inherit; }

/* ── shared type ── */
/* One spacing step: two sections meet with 72 px (phone) to 112 px between them. */
.sec { position: relative; padding: clamp(36px, 4.4vw, 56px) 0; }
h1, h2 { margin: 0; font-weight: 700; color: var(--ink); text-wrap: balance; }
h2 { font-size: clamp(2.1rem, 4.2vw, 3.4rem); line-height: 1.04; letter-spacing: -.04em; }
.word {
  background: linear-gradient(96deg, var(--acc) 30%, color-mix(in oklab, var(--tone) 45%, var(--acc)) 100%);
  -webkit-background-clip: text; background-clip: text; color: transparent;
  -webkit-text-fill-color: transparent;
}
.lede { margin: 20px 0 0; font-size: clamp(1.02rem, 1.35vw, 1.16rem); line-height: 1.65; color: var(--ink2); max-width: 34em; text-wrap: pretty; }
.fine { margin: 22px 0 0; font-size: 13.5px; line-height: 1.6; color: var(--ink3); }
.fine a, .ticks a, .lede a { color: var(--acc); font-weight: 600; text-decoration: underline; text-decoration-color: color-mix(in srgb, var(--acc) 40%, transparent); text-underline-offset: 3px; }
.center { text-align: center; }
.fine.center { margin-top: 28px; }
.sh { max-width: 760px; margin-bottom: clamp(28px, 3.6vw, 44px); }
.sh.center { margin-left: auto; margin-right: auto; }
.sh.center .lede { margin-left: auto; margin-right: auto; }

.btn {
  display: inline-flex; align-items: center; justify-content: center; gap: 10px;
  height: 54px; padding: 0 30px; border-radius: 999px; font-weight: 600; font-size: 16px;
  transition: transform .16s ease, filter .16s ease, border-color .16s ease, background .16s ease;
}
.btn.acc { background: var(--acc); color: var(--on-acc); box-shadow: 0 14px 44px -14px var(--acc); }
.btn.acc:hover { transform: translateY(-1px); filter: brightness(1.06); }
.btn.ghost { border: 1px solid var(--line2); color: var(--ink); background: rgba(246, 243, 238, .04); backdrop-filter: blur(8px); -webkit-backdrop-filter: blur(8px); }
.btn.ghost:hover { border-color: rgba(246, 243, 238, .4); }
.btn.block { display: flex; width: 100%; }
.more { display: inline-flex; gap: 8px; margin-top: 26px; font-weight: 600; font-size: 15px; color: var(--acc); }
.more:hover span { transform: translateX(3px); }
.more span { transition: transform .16s ease; }

.ticks { list-style: none; margin: 26px 0 0; padding: 0; display: grid; gap: 12px; }
.ticks li { position: relative; padding-left: 24px; font-size: 15px; line-height: 1.55; color: var(--ink2); }
.ticks li::before {
  content: ''; position: absolute; left: 2px; top: .58em; width: 7px; height: 7px; border-radius: 50%;
  background: var(--acc);
}

/* ── hero ── */
.hero { padding: calc(64px + clamp(28px, 4vw, 56px)) 0 clamp(36px, 4.4vw, 56px); }
.hero-grid { display: grid; grid-template-columns: repeat(12, minmax(0, 1fr)); gap: 24px; align-items: center; }
.copy {
  grid-column: 1 / span 5; position: relative; z-index: 2;
  transform: translate3d(0, calc(var(--p, 0) * -44px), 0);
  opacity: calc(1 - var(--p, 0) * .7);
}
.stage { grid-column: 6 / span 7; margin: 0; min-width: 0; }
h1 { font-size: clamp(3.4rem, 6.6vw, 5.5rem); line-height: .95; letter-spacing: -.055em; }
.sub {
  margin: 22px 0 0; font-size: clamp(1.3rem, 2.1vw, 1.7rem); line-height: 1.25; font-weight: 600;
  letter-spacing: -.02em; color: var(--ink); max-width: 17em; text-wrap: balance;
}
.hero .lede { margin-top: 18px; max-width: 30em; }
.cta { display: flex; flex-wrap: wrap; gap: 12px; margin-top: 34px; }
.facts {
  display: grid; grid-template-columns: repeat(4, auto); justify-content: start; gap: 0; margin: 44px 0 0;
  border-top: 1px solid var(--line); padding-top: 18px;
}
.facts div { padding: 0 22px; border-left: 1px solid var(--line); }
.facts div:first-child { padding-left: 0; border-left: 0; }
.facts dt { font-size: 10.5px; font-weight: 600; letter-spacing: .18em; text-transform: uppercase; color: var(--ink3); }
.facts dd { margin: 5px 0 0; font-size: 14.5px; font-weight: 600; color: var(--ink); white-space: nowrap; }

/* The entrance: the copy comes up line by line, the device rises and settles
   into its tilt, the light opens behind it. It moves and never hides: nothing
   here starts at opacity 0, so a page whose animations do not run still shows
   everything. */
.copy > * { animation: rise .95s var(--out) both; }
.copy > :nth-child(1) { animation-delay: .08s; }
.copy > :nth-child(2) { animation-delay: .18s; }
.copy > :nth-child(3) { animation-delay: .28s; }
.copy > :nth-child(4) { animation-delay: .38s; }
.copy > :nth-child(5) { animation-delay: .5s; }
@keyframes rise { from { transform: translate3d(0, 30px, 0); } to { transform: none; } }

/* The aurora. Each blob is a soft radial gradient, so there is no blur filter
   to pay for, and only its transform animates. Their colours are the page's
   registered accent colours, so they morph when the screen changes. */
.aurora {
  position: absolute; inset: 0 0 -22% 0; z-index: -1; overflow: hidden; pointer-events: none;
  -webkit-mask-image: linear-gradient(#000 58%, transparent); mask-image: linear-gradient(#000 58%, transparent);
}
/* The light opens from the middle. `scale` on its own, so it adds to the
   pointer and scroll offsets in the transform below. */
@keyframes bloom { from { scale: .72; } to { scale: 1; } }
/* Centred and capped, so on a very wide window the light stays behind the
   device instead of spreading with the window. */
.au-in {
  position: absolute; inset: 0 max(0px, calc((100% - 1600px) / 2));
  transform: translate3d(calc(var(--mx, 0) * -34px), calc(var(--my, 0) * -22px + var(--p, 0) * 80px), 0);
  animation: bloom 2.4s var(--out) both;
}
.bl { position: absolute; border-radius: 50%; will-change: transform; }
.b1 {
  width: min(64vw, 980px); aspect-ratio: 1.2; right: -10%; top: -6%;
  background: radial-gradient(closest-side, color-mix(in oklab, var(--tone) 62%, transparent), color-mix(in oklab, var(--tone) 22%, transparent) 55%, transparent);
  animation: drift1 19s ease-in-out infinite alternate;
}
.b2 {
  width: min(50vw, 760px); aspect-ratio: 1.35; left: 26%; top: 34%;
  background: radial-gradient(closest-side, color-mix(in oklab, var(--tone2) 58%, transparent), color-mix(in oklab, var(--tone2) 18%, transparent) 55%, transparent);
  animation: drift2 24s ease-in-out infinite alternate;
}
.b3 {
  width: min(34vw, 520px); aspect-ratio: 1; right: 4%; top: 46%;
  background: radial-gradient(closest-side, color-mix(in oklab, var(--acc) 26%, transparent), transparent);
  animation: drift3 16s ease-in-out infinite alternate;
}
.b4 {
  width: min(46vw, 700px); aspect-ratio: 1.1; left: -14%; top: -24%;
  background: radial-gradient(closest-side, color-mix(in oklab, var(--tone2) 40%, transparent), transparent);
  animation: drift4 28s ease-in-out infinite alternate;
}
@keyframes drift1 { from { transform: translate3d(0, 0, 0) rotate(0deg) scale(1); } to { transform: translate3d(-14%, 12%, 0) rotate(24deg) scale(1.18); } }
@keyframes drift2 { from { transform: translate3d(0, 0, 0) rotate(0deg) scale(1.1); } to { transform: translate3d(22%, -20%, 0) rotate(-30deg) scale(.86); } }
@keyframes drift3 { from { transform: translate3d(0, 0, 0) scale(.9); } to { transform: translate3d(-34%, -30%, 0) scale(1.3); } }
@keyframes drift4 { from { transform: translate3d(0, 0, 0) scale(1); } to { transform: translate3d(26%, 22%, 0) scale(1.2); } }
/* One ring of light leaves the device each time its screen changes. */
.pulse {
  position: absolute; left: 68%; top: 46%; width: min(60vw, 900px); aspect-ratio: 1.3; border-radius: 50%;
  margin: calc(min(60vw, 900px) / -2.6) 0 0 calc(min(60vw, 900px) / -2);
  background: radial-gradient(closest-side, transparent 30%, color-mix(in oklab, var(--acc) 22%, transparent) 62%, transparent);
  opacity: 0; animation: pulse 2.2s var(--out) .1s both;
}
@keyframes pulse { 0% { opacity: 0; transform: scale(.45); } 30% { opacity: 1; } 100% { opacity: 0; transform: scale(1.5); } }
.grain {
  position: absolute; inset: 0; opacity: .1; mix-blend-mode: overlay;
  background-image: url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='160' height='160'%3E%3Cfilter id='n'%3E%3CfeTurbulence type='fractalNoise' baseFrequency='.9' numOctaves='2' stitchTiles='stitch'/%3E%3C/filter%3E%3Crect width='160' height='160' filter='url(%23n)'/%3E%3C/svg%3E");
}

/* The device. Three nested boxes, one job each, so their transforms add up:
   .st-scroll steps back as the page scrolls, .st-in is the entrance, .st-float
   is the idle float. The tilt itself is on the slab (AuraFrame). */
.stage :deep(.af) { margin-right: 20px; margin-left: 12px; }
.st-scroll {
  transform: translate3d(0, calc(var(--p, 0) * 70px), 0) scale(calc(1 - var(--p, 0) * .12));
  transform-origin: 50% 60%;
}
.st-in { animation: dev-in 1.7s var(--out) .12s both; }
@keyframes dev-in {
  from { transform: translate3d(0, 110px, 0) scale(.88); --e: 1; }
  to { transform: none; --e: 0; }
}
.st-float { animation: float 7.5s ease-in-out 1.9s infinite alternate; }
@keyframes float { from { transform: translate3d(0, 0, 0) rotate(0deg); } to { transform: translate3d(0, -14px, 0) rotate(-.5deg); } }

.dots { display: flex; justify-content: center; gap: 6px; margin: 40px 0 0 12px; }
/* 32 px tall so a finger can hit them; the bar stays near the top. */
.dots button {
  width: 34px; height: 32px; padding: 0; border: 0; background: transparent; cursor: pointer; position: relative;
}
.dots button::before, .dots button::after {
  content: ''; position: absolute; left: 0; right: 0; top: 8px; height: 4px; border-radius: 4px;
}
.dots button::before { background: var(--line2); }
.dots button::after { background: var(--acc); transform: scaleX(0); transform-origin: 0 50%; }
.dots button[aria-pressed='true']::after { transform: none; }
.hp.live .dots button[aria-pressed='true']::after { animation: fill 6s linear both; }
@keyframes fill { from { transform: scaleX(0); } to { transform: none; } }

/* The hero's scroll link. --p is a registered number (custom.css), so where
   scroll-driven animations exist CSS carries it; elsewhere the script does. */
@supports (animation-timeline: scroll()) {
  .hero { animation: hero-p linear both; animation-timeline: scroll(root); animation-range: 0 760px; }
  @keyframes hero-p { from { --p: 0; } to { --p: 1; } }
}

/* ── reveals ──
   Where the browser has scroll-driven animations, a block rises into place as
   it enters the viewport. Like the hero's entrance, it moves and never hides:
   opacity is not animated, so a block that has not been scrolled to (a
   full-page capture, a print) is still fully shown. */
@supports (animation-timeline: view()) {
  @media (prefers-reduced-motion: no-preference) {
    .hp [data-rv] {
      animation: rv-in linear both; animation-timeline: view(); animation-range: entry 0% entry 50%;
    }
    .hp [data-rv='frame'] { animation-name: rv-frame; animation-range: entry 0% entry 60%; transform-origin: 50% 100%; }
  }
}
@keyframes rv-in { from { transform: translate3d(0, 30px, 0); } to { transform: none; } }
@keyframes rv-frame {
  from { transform: perspective(1400px) translate3d(0, 46px, 0) rotateX(9deg) scale(.95); }
  to { transform: perspective(1400px) translate3d(0, 0, 0) rotateX(0deg) scale(1); }
}
@media print { .hp [data-rv] { animation: none !important; } }

/* ── splits ── */
.split { display: grid; gap: clamp(36px, 6vw, 88px); align-items: center; }
.split.wide-left { grid-template-columns: minmax(0, 7fr) minmax(0, 5fr); }
.split.wide-right { grid-template-columns: minmax(0, 5fr) minmax(0, 7fr); }

/* ── records ── */
.records { list-style: none; margin: 0; padding: 0; display: grid; gap: 10px; }
.rec {
  position: relative; overflow: hidden;
  width: 100%; display: grid; grid-template-columns: auto 1fr; gap: 16px; align-items: center; text-align: left;
  padding: 16px 18px; border-radius: 20px; cursor: pointer; font: inherit; color: var(--ink);
  border: 1px solid var(--line); background: rgba(246, 243, 238, .025);
  transition: background .25s ease, border-color .25s ease;
}
.rec:hover { background: rgba(246, 243, 238, .05); }
.rec[aria-pressed='true'] { background: rgba(246, 243, 238, .08); border-color: color-mix(in srgb, var(--sw) 50%, transparent); }
.rec-sw { width: 30px; height: 30px; border-radius: 50%; background: var(--sw); box-shadow: 0 0 0 0 var(--sw); transition: box-shadow .3s ease; }
.rec[aria-pressed='true'] .rec-sw { box-shadow: 0 0 22px -2px var(--sw); }
.rec-t { display: flex; flex-direction: column; min-width: 0; }
.rec-t b { font-size: 16px; font-weight: 600; line-height: 1.3; }
.rec-a { font-size: 14px; color: var(--ink2); }
/* While a picker steps by itself, the chosen item shows how long it has left. */
.rec.auto[aria-pressed='true']::after, .face.auto[aria-pressed='true']::after {
  content: ''; position: absolute; left: 0; right: 0; bottom: 0; height: 2px; background: var(--sw);
  transform-origin: 0 50%; animation: fill 3.8s linear both;
}

/* ── clock faces ── */
.faces-stage { max-width: 900px; margin: 0 auto; }
.faces { display: grid; grid-template-columns: repeat(6, minmax(0, 1fr)); gap: 10px; max-width: 900px; margin: clamp(24px, 3vw, 36px) auto 0; }
.face {
  position: relative; overflow: hidden;
  display: flex; flex-direction: column; text-align: left; padding: 7px 7px 12px; border-radius: 18px; cursor: pointer;
  font: inherit; color: var(--ink); border: 1px solid transparent; background: transparent;
  transition: background .25s ease, border-color .25s ease, transform .25s ease;
}
.face:hover { background: rgba(246, 243, 238, .04); transform: translateY(-3px); }
.face[aria-pressed='true'] { background: rgba(246, 243, 238, .07); border-color: color-mix(in srgb, var(--sw) 45%, transparent); }
.face-img { display: block; border-radius: 12px; overflow: hidden; aspect-ratio: 5 / 3; background: #0b0b0c; box-shadow: 0 0 0 1px var(--line); }
.face-img img { display: block; width: 100%; height: 100%; }
.face b { display: flex; align-items: center; gap: 8px; margin: 11px 5px 0; font-size: 14.5px; font-weight: 600; }
.face b::before { content: ''; width: 8px; height: 8px; border-radius: 50%; background: var(--sw); }
/* One face, four ways: plain thumbnails with a caption, not buttons. */
.ways-h { margin: clamp(40px, 5vw, 60px) 0 0; text-align: center; font-size: 1.15rem; font-weight: 600; letter-spacing: -.01em; color: var(--ink); }
.ways { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 14px; max-width: 900px; margin: 18px auto 0; }
.ways figure { margin: 0; }
.ways figcaption { margin: 10px 4px 0; font-size: 13.5px; line-height: 1.4; color: var(--ink2); text-align: center; }

/* ── drawers ── */
/* Three frames on one line, wide enough that the drawers' own text reads. */
.trio { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: clamp(16px, 2.6vw, 36px); align-items: start; }
.trio figure { margin: 0; }
.trio figcaption { display: flex; flex-direction: column; gap: 5px; padding: 20px 6px 0; }
.trio figcaption b { font-size: 17px; font-weight: 600; }
.trio figcaption span { font-size: 14.5px; line-height: 1.5; color: var(--ink3); }

/* ── settings ── */
.pages { list-style: none; margin: 28px 0 0; padding: 0; display: grid; gap: 4px; }
.page {
  width: 100%; display: grid; grid-template-columns: 14px 1fr; gap: 12px; text-align: left; align-items: baseline;
  padding: 11px 16px; border-radius: 16px; border: 1px solid transparent; background: transparent;
  font: inherit; color: var(--ink); cursor: pointer; transition: background .2s ease, border-color .2s ease;
}
button.page:hover { background: rgba(246, 243, 238, .04); }
.page[aria-pressed='true'] { background: rgba(246, 243, 238, .08); border-color: var(--line); }
.page .n { width: 7px; height: 7px; border-radius: 50%; background: var(--line2); transform: translateY(-2px); transition: background .2s ease; }
.page[aria-pressed='true'] .n { background: var(--acc); box-shadow: 0 0 12px var(--acc); }
.page b { display: block; font-size: 15.5px; font-weight: 600; }
.page .d { display: block; font-size: 13.5px; line-height: 1.5; color: var(--ink3); margin-top: 2px; }

/* ── need / install ── */
.need { display: grid; grid-template-columns: minmax(0, 7fr) minmax(0, 5fr); gap: clamp(28px, 4vw, 56px); align-items: start; }
.boards { display: grid; grid-template-columns: 1fr 1fr; gap: 14px; margin-top: 36px; }
.board { padding: 22px 22px 10px; border-radius: 20px; border: 1px solid var(--line); background: rgba(246, 243, 238, .03); }
.b-size { margin: 0 0 14px; font-size: 3rem; line-height: 1; font-weight: 700; letter-spacing: -.04em; color: var(--ink); }
.board dl { margin: 0; }
.board dl div { padding: 11px 0; border-top: 1px solid var(--line); }
.board dt { font-size: 10.5px; font-weight: 600; letter-spacing: .16em; text-transform: uppercase; color: var(--ink3); }
.board dd { margin: 3px 0 0; font-size: 14.5px; color: var(--ink2); }
.also { margin-top: 28px; grid-template-columns: 1fr 1fr; gap: 12px 24px; }
.steps-card {
  padding: 30px; border-radius: 24px; border: 1px solid color-mix(in srgb, var(--acc) 26%, var(--line));
  background:
    radial-gradient(120% 90% at 100% 0%, color-mix(in oklab, var(--acc) 12%, transparent), transparent 62%),
    rgba(246, 243, 238, .03);
}
.steps-h { margin: 0 0 10px; }
.steps { list-style: none; margin: 0 0 24px; padding: 0; }
.steps li:last-child { border-bottom: 0; }
.steps li { display: grid; grid-template-columns: 30px 1fr; gap: 12px; align-items: start; padding: 15px 0; border-bottom: 1px solid var(--line); font-size: 15px; line-height: 1.55; color: var(--ink2); }
.steps .n {
  width: 26px; height: 26px; border-radius: 50%; display: grid; place-items: center;
  font-size: 12.5px; font-weight: 700; color: var(--acc); border: 1px solid color-mix(in srgb, var(--acc) 40%, transparent);
}

.homes { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 14px; margin-top: clamp(40px, 5vw, 64px); }
.homes figure { margin: 0; border-radius: 18px; overflow: hidden; aspect-ratio: 4 / 3; box-shadow: 0 0 0 1px var(--line); background: #111; }
.homes img { display: block; width: 100%; height: 100%; object-fit: cover; transition: transform .8s var(--out); }
.homes figure:hover img { transform: scale(1.04); }
.homes + .fine { margin-top: 20px; }

/* ── support ── */
/* One sentence and Ko-fi's own button. */
.sup {
  display: grid; grid-template-columns: minmax(0, 1fr) auto; align-items: center; gap: 20px 32px;
  max-width: 900px; margin: 0 auto; padding: 28px 32px; border-radius: 24px;
  border: 1px solid var(--line); background: rgba(246, 243, 238, .03);
}
.sup h2 { font-size: clamp(1.4rem, 2.4vw, 1.75rem); letter-spacing: -.03em; line-height: 1.1; }
.sup p { margin: 8px 0 0; font-size: 1rem; line-height: 1.55; color: var(--ink2); max-width: 32em; }

/* ── tablet ── */
@media (max-width: 1080px) {
  .copy, .stage { grid-column: 1 / -1; }
  .stage { max-width: 760px; margin: 28px auto 0; width: 100%; }
  .stage :deep(.af) { margin: 0; }
  .dots { margin-left: 0; }
  .split.wide-left, .split.wide-right { grid-template-columns: 1fr; }
  /* Heading and text first, then the capture, in every split. */
  .split.wide-left > .txt { order: -1; }
  .need { grid-template-columns: 1fr; }
  .b1 { width: 110vw; right: -30%; top: 20%; }
  .b2 { width: 90vw; left: -20%; top: 44%; }
  .b3 { width: 60vw; top: 60%; }
  .b4 { width: 90vw; }
  .pulse { left: 50%; top: 66%; }
}
/* ── phone ── */
@media (max-width: 720px) {
  .wrap { padding: 0 20px; }
  .hero { padding-top: 88px; }
  h1 { font-size: clamp(3.1rem, 16vw, 4.2rem); }
  .btn { height: 52px; padding: 0 24px; flex: 1 1 auto; }
  .facts { grid-template-columns: repeat(4, auto); justify-content: space-between; }
  .facts div { padding: 0 0 0 12px; }
  .facts dt { letter-spacing: .12em; font-size: 10px; }
  .facts dd { font-size: 13.5px; }
  .dots { margin-top: 28px; }
  /* The three drawers stack: the frame, and its caption beside it. */
  .trio { grid-template-columns: 1fr; gap: 18px; }
  .trio figure { display: grid; grid-template-columns: minmax(0, 11fr) minmax(0, 9fr); gap: 16px; align-items: center; }
  .trio figcaption { padding: 0; }
  .trio :deep(.af-body) { padding: 5px; border-radius: 16px; }
  .trio :deep(.af-screen) { border-radius: 11px; }
  /* Six faces, three to a line. */
  .faces { display: flex; flex-wrap: wrap; justify-content: center; gap: 6px; }
  .face { flex: 0 0 calc((100% - 12px) / 3); padding: 5px 5px 9px; border-radius: 14px; }
  .face-img { border-radius: 9px; }
  .face b { margin: 8px 3px 0; font-size: 13px; gap: 6px; }
  /* The four ways, two to a line. */
  .ways { grid-template-columns: 1fr 1fr; gap: 14px 10px; }
  .ways figcaption { font-size: 12.5px; }
  .boards { grid-template-columns: 1fr; }
  .also { grid-template-columns: 1fr; }
  .homes { grid-template-columns: 1fr 1fr; }
  .steps-card { padding: 22px; }
  .rec { padding: 14px; gap: 12px; }
  .sup { grid-template-columns: 1fr; padding: 24px 20px; }
  .sup .kofi { width: 100%; }
}
/* The narrowest phones: the four facts on two lines. */
@media (max-width: 360px) {
  .facts { grid-template-columns: auto auto; justify-content: start; gap: 14px 0; }
  .facts div:nth-child(odd) { padding-left: 0; border-left: 0; }
  .facts div:nth-child(even) { padding-left: 22px; }
}
@media (prefers-reduced-motion: reduce) {
  .hp { transition: none; }
  .btn, .more span, .rec, .face, .page, .homes img { transition: none; }
  .copy > *, .au-in, .bl, .pulse, .st-in, .st-float,
  .dots button::after, .rec::after, .face::after { animation: none !important; }
  .hero { animation: none; --p: 0; }
  .pulse { display: none; }
  .copy, .st-scroll, .au-in { transform: none; opacity: 1; }
}
</style>
