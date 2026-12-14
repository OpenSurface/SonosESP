<script setup lang="ts">
import { ref, computed, onMounted, onUnmounted, nextTick } from 'vue'
import { withBase } from 'vitepress'
import AuraFrame from './AuraFrame.vue'

/* ── The colours ────────────────────────────────────────────────────────────
   On the panel, the accent comes from the album cover. On this page it comes
   from the CAPTURE in view: `acc` is the colour the firmware actually painted
   there, sampled with PIL from the webp (the play disc, the clock colon, the
   progress fill). `tone` and `tone2` are the cover's own hues, lifted, for the
   light around the frames and the hero's aurora.

   Sampled values, docs/public/aura/*.webp:
     player            play disc   #EEE6DE   (ink on navy, so warm white)
     clock-aura        colon       #FFAE73
     update-popup      play disc   #FFAE73
     settings-screen   slider fill #FFAE73
     clock-duo-photo   play disc   #DEC993
     clock-amber       minutes     #E7B252   (the Amber theme's own gold)
     lyrics, rooms, queue, library, clock-duo/dial/quiet, the other settings
                       play disc   #EEE6DE   (a black and white cover)
   Every one of them is light enough to pass WCAG AA as text on the page's
   #0B0B0C ground (the lowest, #E7B252, is 10.3:1), and the buttons filled with
   them carry #14110E ink (10:1 or better). */
type Pal = { acc: string; tone: string; tone2: string }
const PAL = {
  navy:   { acc: '#EEE6DE', tone: '#4F6BB5', tone2: '#2B3FA0' },
  orange: { acc: '#FFAE73', tone: '#C2470F', tone2: '#8E1F16' },
  sand:   { acc: '#DEC993', tone: '#5B63B0', tone2: '#4F7F63' },
  mono:   { acc: '#EEE6DE', tone: '#8C8780', tone2: '#55524D' },
  gold:   { acc: '#E7B252', tone: '#B87A20', tone2: '#7A4A12' },
  ok:     { acc: '#7FD6A0', tone: '#2F8F64', tone2: '#1F6B5A' },   // AURA_HEX_OK
} satisfies Record<string, Pal>

/* ── Hero: the slab cycles through five captures ─────────────────────────── */
const heroShots = [
  { src: '/aura/player.webp', pal: PAL.navy, name: 'Player',
    alt: 'The SonosESP player: the album cover on the left, and on the right the room, the track, a progress bar, transport buttons and volume' },
  { src: '/aura/clock-aura.webp', pal: PAL.orange, name: 'Clock, Aura face',
    alt: 'The Aura clock face: 4:26 in large digits with an orange colon, an hourly forecast and a mini player' },
  { src: '/aura/clock-duo-photo.webp', pal: PAL.sand, name: 'Clock, Duo face',
    alt: 'The Duo clock face over a photo of a lake at dusk: the album cover beside the time, the forecast and transport buttons' },
  { src: '/aura/lyrics.webp', pal: PAL.mono, name: 'Lyrics',
    alt: 'Synced lyrics over the dimmed cover, the current line lit, with the player controls beside them' },
  { src: '/aura/clock-amber.webp', pal: PAL.gold, name: 'Clock, Amber face',
    alt: 'The Amber clock face: stacked hour and minutes in white and gold, weather details and a mini player' },
]
const heroIdx = ref(0)
const HERO_MS = 5200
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

/* ── Cover colour: four tracks ───────────────────────────────────────────── */
const records = [
  { src: '/aura/clock-aura.webp', pal: PAL.orange, title: 'Blind', artist: 'Neurosis',
    alt: 'The Aura clock face while Blind by Neurosis plays: an orange colon, an orange play disc and a warm brown ground' },
  { src: '/aura/clock-duo-photo.webp', pal: PAL.sand, title: 'Almohada', artist: 'Cbarrgs',
    alt: 'The Duo clock face while Almohada by Cbarrgs plays: a sand-coloured colon, play disc and progress bar' },
  { src: '/aura/player.webp', pal: PAL.navy, title: 'Le miroir', artist: 'Alcest',
    alt: 'The player while Le miroir by Alcest plays: a warm white play disc and progress bar on a near-black ground' },
  { src: '/aura/clock-duo.webp', pal: PAL.mono, title: 'There is Nothing New Under the Sun', artist: 'Slomosa',
    alt: 'The Duo clock face while Slomosa plays: a black and white cover, and every control in warm white' },
]
const recIdx = ref(0)

/* ── Clock faces ─────────────────────────────────────────────────────────── */
const faces = [
  { src: '/aura/clock-duo-photo.webp', pal: PAL.sand, name: 'Duo',
    note: 'Cover and time side by side. Shown with the photo background.',
    alt: 'The Duo clock face over a photo background: the album cover, the time, the forecast and transport buttons' },
  { src: '/aura/clock-aura.webp', pal: PAL.orange, name: 'Aura',
    note: 'Large digits, hourly forecast, mini player.',
    alt: 'The Aura clock face: large digits, an hourly forecast and a mini player' },
  { src: '/aura/clock-dial.webp', pal: PAL.mono, name: 'Dial',
    note: 'Analogue dial, date, weather, current track.',
    alt: 'The Dial clock face: an analogue clock, the date and weather, and the current track with transport buttons' },
  { src: '/aura/clock-quiet.webp', pal: PAL.mono, name: 'Quiet',
    note: 'The time and one line for the track.',
    alt: 'The Quiet clock face: the time in large digits and one line naming the current track' },
  { src: '/aura/clock-amber.webp', pal: PAL.gold, name: 'Amber',
    note: 'Stacked digits, weather details, mini player.',
    alt: 'The Amber clock face: stacked hour and minutes, weather details, a mini player and an hourly forecast' },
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
   Six sections on the panel, five pictured. The Network page is left out on
   purpose: a capture of it shows the owner's Wi-Fi name and address. */
const pages = [
  { name: 'Appearance', src: '/aura/settings-appearance.webp', pal: PAL.mono,
    note: 'Theme (Aura, Immersive or Amber), home screen, colour.',
    alt: 'Settings, Appearance: three theme cards, a Player or Clock home screen switch and the colour setting' },
  { name: 'Screen', src: '/aura/settings-screen.webp', pal: PAL.orange,
    note: 'Brightness, auto-dim, night mode.',
    alt: 'Settings, Screen: a brightness slider, auto-dim times, a dim level and night mode' },
  { name: 'Clock', src: '/aura/settings-clock.webp', pal: PAL.mono,
    note: 'When the clock shows, the face, 24-hour time, photo background.',
    alt: 'Settings, Clock: when to show the clock, the delay, the face, 24-hour time and the photo background switch' },
  { name: 'Speakers', src: '/aura/settings-speakers.webp', pal: PAL.mono,
    note: 'The room this panel controls, its volume, its group.',
    alt: 'Settings, Speakers: the Living Room speaker with its volume, and a button to find other speakers' },
  { name: 'Network', src: '', pal: PAL.mono, note: 'Wi-Fi.', alt: '' },
  { name: 'System', src: '/aura/settings-system.webp', pal: PAL.mono,
    note: 'Version, updates, Stable or Nightly channel, restart.',
    alt: 'Settings, System: the installed version with a Check now button, the update channel, restart and recent restarts' },
]
const pictured = pages.filter((p) => p.src)
const pageIdx = ref(0)
const pageShot = computed(() => pictured.indexOf(pages[pageIdx.value]))

/* ── Which section owns the page colour ──────────────────────────────────── */
const sectionPal: Record<string, () => Pal> = {
  hero:     () => heroShots[heroIdx.value].pal,
  colour:   () => records[recIdx.value].pal,
  player:   () => PAL.navy,
  lyrics:   () => PAL.mono,
  rooms:    () => PAL.mono,
  library:  () => PAL.mono,
  clock:    () => faces[faceIdx.value].pal,
  settings: () => pages[pageIdx.value].pal,
  updates:  () => PAL.orange,
  install:  () => PAL.gold,
  stats:    () => PAL.ok,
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
const live = ref(false)
let ioReady = false
function onResize() { live.value = ioReady && window.innerHeight <= 1500 }

/* ── Header ──────────────────────────────────────────────────────────────── */
const menuOpen = ref(false)
const scrolled = ref(false)
const head = ref<HTMLElement | null>(null)
function closeMenu() { menuOpen.value = false }
function onDocPointer(e: PointerEvent) {
  if (menuOpen.value && head.value && !head.value.contains(e.target as Node)) closeMenu()
}
function onKey(e: KeyboardEvent) { if (e.key === 'Escape') closeMenu() }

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
  scrolled.value = window.scrollY > 8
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
let rvIo: IntersectionObserver | null = null
const root = ref<HTMLElement | null>(null)
const heroEl = ref<HTMLElement | null>(null)
const reveal = ref(false)

onMounted(async () => {
  reduced = !!window.matchMedia?.('(prefers-reduced-motion: reduce)').matches
  cssScroll = !!window.CSS?.supports?.('animation-timeline: scroll()')
  document.addEventListener('pointerdown', onDocPointer)
  document.addEventListener('keydown', onKey)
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
    // Blocks below the hero come in as they enter the viewport. The hidden
    // state only exists once this observer does, so without it nothing hides.
    if (!reduced) {
      rvIo = new IntersectionObserver((entries) => {
        // Anything already above the viewport counts too (a jump to an anchor).
        for (const e of entries) {
          if (e.isIntersecting || e.boundingClientRect.top < 0) { e.target.classList.add('in'); rvIo!.unobserve(e.target) }
        }
      }, { rootMargin: '0px 0px -8% 0px' })
      root.value.querySelectorAll<HTMLElement>('[data-rv]').forEach((el) => rvIo!.observe(el))
      reveal.value = true
    }
    await nextTick()
    ioReady = true
    onResize()
    window.addEventListener('resize', onResize, { passive: true })
  }
  restartHero()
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
  if (raf) cancelAnimationFrame(raf)
  io?.disconnect(); heroIo?.disconnect(); rvIo?.disconnect()
  heroEl.value?.removeEventListener('pointermove', onHeroMove)
  heroEl.value?.removeEventListener('pointerleave', onHeroLeave)
  document.removeEventListener('pointerdown', onDocPointer)
  document.removeEventListener('keydown', onKey)
  window.removeEventListener('scroll', onScroll)
  window.removeEventListener('resize', onResize)
})

const one = (src: string, alt: string) => [{ src, alt }]
</script>

<template>
  <div ref="root" class="hp" :class="{ live, rv: reveal }" :style="rootVars">
    <div class="hp-wash" aria-hidden="true"></div>

    <!-- index.md sets navbar:false; this is the home page's own header. -->
    <header ref="head" class="hd" :class="{ open: menuOpen, scrolled }">
      <nav class="hd-in" aria-label="Main">
        <a class="brand" :href="withBase('/')">
          <span class="mark" aria-hidden="true"></span>
          <span>Sonos<span class="esp">ESP</span></span>
        </a>
        <span class="grow"></span>
        <div id="site-menu" class="hd-links" @click="closeMenu">
          <a :href="withBase('/guide/features')">Documentation</a>
          <a :href="withBase('/guide/hardware')">Hardware</a>
          <a :href="withBase('/guide/faq')">FAQ</a>
          <a :href="withBase('/TROUBLESHOOTING')">Troubleshooting</a>
          <a href="https://github.com/OpenSurface/SonosESP/releases" target="_blank" rel="noopener">
            Releases <span class="ext" aria-hidden="true">&#8599;</span>
          </a>
          <a class="gh" href="https://github.com/OpenSurface/SonosESP" target="_blank" rel="noopener">
            <svg viewBox="0 0 16 16" width="16" height="16" fill="currentColor" aria-hidden="true">
              <path d="M8 0C3.58 0 0 3.58 0 8c0 3.54 2.29 6.53 5.47 7.59.4.07.55-.17.55-.38 0-.19-.01-.82-.01-1.49-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82a7.4 7.4 0 0 1 2-.27c.68 0 1.36.09 2 .27 1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48 0 1.07-.01 1.93-.01 2.2 0 .21.15.46.55.38A8.01 8.01 0 0 0 16 8c0-4.42-3.58-8-8-8z"/>
            </svg>
            GitHub
          </a>
        </div>
        <a class="pill" :href="withBase('/guide/install')">Install</a>
        <button type="button" class="menu-btn" aria-controls="site-menu"
                :aria-expanded="menuOpen" :aria-label="menuOpen ? 'Close menu' : 'Open menu'"
                @click="menuOpen = !menuOpen">
          <svg viewBox="0 0 20 20" width="20" height="20" aria-hidden="true"
               fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round">
            <path v-if="menuOpen" d="M5 5l10 10M15 5L5 15" />
            <path v-else d="M3 6h14M3 10h14M3 14h14" />
          </svg>
        </button>
      </nav>
    </header>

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
              <div><dt>Source</dt><dd>Open, MIT</dd></div>
              <div><dt>Panels</dt><dd>4&Prime; and 7&Prime;</dd></div>
              <div><dt>Account</dt><dd>None</dd></div>
            </dl>
          </div>

          <figure class="stage">
            <div class="st-scroll"><div class="st-in"><div class="st-float">
              <AuraFrame slab motion eager :shots="heroShots" :index="heroIdx" />
            </div></div></div>
            <figcaption class="readout">
              <span class="what">{{ heroShots[heroIdx].name }}</span>
              <span class="dots" role="group" aria-label="Screen shown">
                <button v-for="(s, i) in heroShots" :key="s.src" type="button"
                        :aria-pressed="i === heroIdx" :aria-label="s.name"
                        @click="pickHero(i)"></button>
              </span>
            </figcaption>
          </figure>
        </div>
      </section>

      <!-- ══ Cover colour ══════════════════════════════════════════════════ -->
      <section id="colour" class="sec" data-sec="colour" :style="secVars('colour')">
        <div class="wrap">
          <header class="sh center" data-rv>
            <h2>Cover colour</h2>
            <p class="lede">
              The Aura theme takes its accent colour from the album cover and
              changes it with each track. Covers without a usable colour get
              warm white.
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

      <!-- ══ Player ════════════════════════════════════════════════════════ -->
      <section id="player" class="sec" data-sec="player" :style="secVars('player')">
        <div class="wrap split wide-left">
          <AuraFrame :shots="one('/aura/player.webp', heroShots[0].alt)" data-rv="frame" />
          <div class="txt" data-rv>
            <h2>Player</h2>
            <p class="lede">
              Cover, track, progress, transport and volume on one screen.
              It plays whatever the speaker is playing.
            </p>
            <dl class="spec">
              <div><dt>Top</dt><dd>Room, library, settings.</dd></div>
              <div><dt>Middle</dt><dd>Title, artist, album, progress bar, previous, play or pause, next, volume.</dd></div>
              <div><dt>Bottom</dt><dd>Time, weather, queue, shuffle, repeat, lyrics, sleep timer.</dd></div>
            </dl>
          </div>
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
          <AuraFrame :shots="one('/aura/lyrics.webp', heroShots[3].alt)" data-rv="frame" />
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
                         :shots="one('/aura/queue.webp', 'The Queue drawer: numbered tracks with their lengths, the current one marked, and Shuffle and Clear buttons')" />
              <figcaption><b>Queue</b><span>Upcoming tracks. Tap one to play it. Shuffle or clear.</span></figcaption>
            </figure>
            <figure data-rv style="--i: 2">
              <AuraFrame crop="drawer" :spill="false"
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
            <ul class="chips">
              <li>Favorites</li><li>Sonos Playlists</li><li>Internet Radio</li>
              <li>Music Library</li><li>Music Shares</li><li>Line-In</li>
            </ul>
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
              Five faces. The clock can show when music pauses, when it stops,
              or after a set time without a touch. Options: photo background,
              weather, night mode.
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
              <span>{{ f.note }}</span>
            </button>
          </div>
        </div>
      </section>

      <!-- ══ Settings ══════════════════════════════════════════════════════ -->
      <section id="settings" class="sec" data-sec="settings" :style="secVars('settings')">
        <div class="wrap split wide-right">
          <div class="txt" data-rv>
            <h2>Settings</h2>
            <p class="lede">Six sections, all set on the panel.</p>
            <ol class="pages">
              <li v-for="(p, i) in pages" :key="p.name">
                <button v-if="p.src" type="button" class="page" :aria-pressed="i === pageIdx" @click="pageIdx = i">
                  <span class="n" aria-hidden="true"></span>
                  <span><b>{{ p.name }}</b><span class="d">{{ p.note }}</span></span>
                </button>
                <div v-else class="page off">
                  <span class="n" aria-hidden="true"></span>
                  <span><b>{{ p.name }}</b><span class="d">{{ p.note }}</span></span>
                </div>
              </li>
            </ol>
          </div>
          <AuraFrame :shots="pictured" :index="pageShot" data-rv="frame" />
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
              <p class="fine">No soldering. No software to install on the computer.</p>
            </div>
          </div>

          <div class="homes" data-rv>
            <figure>
              <img :src="withBase('/community/kitchen-7in.jpg')" width="1100" height="825" loading="lazy" decoding="async"
                   alt="A 7-inch panel running SonosESP beside a Sonos speaker on a kitchen table" />
            </figure>
            <figure>
              <img :src="withBase('/community/bedside.jpg')" width="1100" height="1613" loading="lazy" decoding="async"
                   alt="A 4-inch panel showing the clock on a bedside table, next to a lamp speaker" />
            </figure>
            <figure>
              <img :src="withBase('/community/brennan-b3.jpg')" width="1100" height="566" loading="lazy" decoding="async"
                   alt="A 4-inch panel on a stand on top of a hi-fi unit, showing a track playing" />
            </figure>
            <figure>
              <img :src="withBase('/community/brennan-b2.jpg')" width="1100" height="442" loading="lazy" decoding="async"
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
          <p class="fine center">
            Counted anonymously at startup. It can be turned off on the panel.
            <a href="https://github.com/OpenSurface/SonosESP/blob/main/PRIVACY.md" target="_blank" rel="noopener">What is sent</a>
          </p>
        </div>
      </section>
    </main>

    <footer class="ft">
      <div class="wrap ft-in">
        <div class="ft-brand">
          <a class="brand" :href="withBase('/')">
            <span class="mark" aria-hidden="true"></span>
            <span>Sonos<span class="esp">ESP</span></span>
          </a>
          <p>
            Open source, MIT license. An independent project, not affiliated
            with or endorsed by Sonos, Inc.
          </p>
        </div>
        <nav class="ft-links" aria-label="Footer">
          <div>
            <p>Start</p>
            <a :href="withBase('/guide/install')">Install</a>
            <a :href="withBase('/guide/setup')">First-time setup</a>
            <a :href="withBase('/guide/hardware')">Hardware</a>
          </div>
          <div>
            <p>Use</p>
            <a :href="withBase('/guide/features')">Features</a>
            <a :href="withBase('/guide/sources')">Music sources</a>
            <a :href="withBase('/guide/themes')">Themes</a>
            <a :href="withBase('/guide/updates')">Updating</a>
          </div>
          <div>
            <p>Help</p>
            <a :href="withBase('/guide/faq')">FAQ</a>
            <a :href="withBase('/TROUBLESHOOTING')">Troubleshooting</a>
            <a href="https://github.com/OpenSurface/SonosESP/blob/main/PRIVACY.md" target="_blank" rel="noopener">Privacy</a>
          </div>
          <div>
            <p>Project</p>
            <a href="https://github.com/OpenSurface/SonosESP" target="_blank" rel="noopener">GitHub</a>
            <a href="https://github.com/OpenSurface/SonosESP/releases" target="_blank" rel="noopener">Releases</a>
            <a href="https://ko-fi.com/pizzapasta" target="_blank" rel="noopener">Ko-fi</a>
          </div>
        </nav>
      </div>
    </footer>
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

.wrap { max-width: 1240px; margin: 0 auto; padding: 0 32px; }
a { color: inherit; }

/* ── header ── */
.hd {
  position: sticky; top: 0; z-index: 30;
  border-bottom: 1px solid transparent;
  transition: background .25s ease, border-color .25s ease;
  animation: fade-in .9s ease both;
}
.hd.scrolled, .hd.open {
  background: rgba(11, 11, 12, .72);
  backdrop-filter: blur(20px) saturate(1.5); -webkit-backdrop-filter: blur(20px) saturate(1.5);
  border-bottom-color: var(--line);
}
.hd-in { max-width: 1240px; margin: 0 auto; padding: 0 32px; height: 68px; display: flex; align-items: center; gap: 8px; }
.grow { flex: 1; }
.brand { display: inline-flex; align-items: center; gap: 10px; font-weight: 700; font-size: 17px; letter-spacing: -.01em; color: var(--ink); }
.brand .esp { color: var(--acc); }
.mark {
  width: 26px; height: 18px; border-radius: 5px; flex: none;
  background:
    radial-gradient(circle at 70% 50%, var(--acc) 0 3.4px, transparent 3.9px),
    linear-gradient(90deg, #34312e 0 44%, transparent 44%) 3px 3px / 9px 12px no-repeat,
    #121213;
  box-shadow: inset 0 0 0 1px rgba(246, 243, 238, .2);
}
.hd-links { display: flex; align-items: center; gap: 4px; }
.hd-links a {
  display: inline-flex; align-items: center; gap: 7px;
  padding: 8px 13px; border-radius: 999px; font-size: 14px; font-weight: 500; color: var(--ink2);
  transition: color .15s ease, background .15s ease;
}
.hd-links a:hover { color: var(--ink); background: rgba(246, 243, 238, .06); }
.ext { font-size: 11px; opacity: .7; }
.pill {
  margin-left: 8px; display: inline-flex; align-items: center; height: 38px; padding: 0 18px;
  border-radius: 999px; background: var(--acc); color: var(--on-acc); font-weight: 600; font-size: 14px;
}
.pill:hover { filter: brightness(1.07); }
.menu-btn {
  display: none; width: 40px; height: 40px; border-radius: 50%; border: 1px solid var(--line2);
  background: rgba(246, 243, 238, .04); color: var(--ink); align-items: center; justify-content: center; cursor: pointer;
}

/* ── shared type ── */
.sec { position: relative; padding: clamp(72px, 9vw, 128px) 0; }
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
.fine.center { margin-top: 40px; }
.sh { max-width: 760px; margin-bottom: clamp(40px, 5.5vw, 72px); }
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
.hero {
  padding: clamp(28px, 4vw, 56px) 0 clamp(72px, 9vw, 120px);
  min-height: min(calc(100vh - 68px), 860px); display: flex; align-items: center;
}
.hero > .wrap { width: 100%; }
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
   into its tilt, the light opens behind it. */
.copy > * { animation: rise .95s var(--out) both; }
.copy > :nth-child(1) { animation-delay: .08s; }
.copy > :nth-child(2) { animation-delay: .18s; }
.copy > :nth-child(3) { animation-delay: .28s; }
.copy > :nth-child(4) { animation-delay: .38s; }
.copy > :nth-child(5) { animation-delay: .5s; }
.readout { animation: fade-in 1s ease 1.1s both; }
@keyframes rise { from { opacity: 0; transform: translate3d(0, 26px, 0); } to { opacity: 1; transform: none; } }
@keyframes fade-in { from { opacity: 0; } to { opacity: 1; } }

/* The aurora. Each blob is a soft radial gradient, so there is no blur filter
   to pay for, and only its transform animates. Their colours are the page's
   registered accent colours, so they morph when the screen changes. */
.aurora {
  position: absolute; inset: -68px 0 -22% 0; z-index: -1; overflow: hidden; pointer-events: none;
  -webkit-mask-image: linear-gradient(#000 58%, transparent); mask-image: linear-gradient(#000 58%, transparent);
  animation: bloom 2.4s var(--out) both;
}
@keyframes bloom { from { opacity: 0; transform: scale(.8); } to { opacity: 1; transform: none; } }
.au-in {
  position: absolute; inset: 0;
  transform: translate3d(calc(var(--mx, 0) * -34px), calc(var(--my, 0) * -22px + var(--p, 0) * 80px), 0);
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
.stage :deep(.af) { margin-right: calc(-1 * clamp(0px, 3vw, 48px)); margin-left: 12px; }
.st-scroll {
  transform: translate3d(0, calc(var(--p, 0) * 70px), 0) scale(calc(1 - var(--p, 0) * .12));
  transform-origin: 50% 60%;
}
.st-in { animation: dev-in 1.7s var(--out) .12s both; }
@keyframes dev-in {
  from { opacity: 0; transform: translate3d(0, 110px, 0) scale(.88); --e: 1; }
  to { opacity: 1; transform: none; --e: 0; }
}
.st-float { animation: float 7.5s ease-in-out 1.9s infinite alternate; }
@keyframes float { from { transform: translate3d(0, 0, 0) rotate(0deg); } to { transform: translate3d(0, -14px, 0) rotate(-.5deg); } }

.readout {
  display: flex; gap: 16px; align-items: center; justify-content: space-between;
  margin: 48px 0 0 56px;
  font-size: 12.5px; font-weight: 500; color: var(--ink2);
}
.dots { display: inline-flex; gap: 6px; }
.dots button {
  width: 34px; height: 20px; padding: 0; border: 0; background: transparent; cursor: pointer; position: relative;
}
.dots button::before, .dots button::after {
  content: ''; position: absolute; left: 0; right: 0; top: 8px; height: 4px; border-radius: 4px;
}
.dots button::before { background: var(--line2); }
.dots button::after { background: var(--acc); transform: scaleX(0); transform-origin: 0 50%; }
.dots button[aria-pressed='true']::after { transform: none; }
.hp.live .dots button[aria-pressed='true']::after { animation: fill 5.2s linear both; }
@keyframes fill { from { transform: scaleX(0); } to { transform: none; } }

/* The hero's scroll link. --p is a registered number (custom.css), so where
   scroll-driven animations exist CSS carries it; elsewhere the script does. */
@supports (animation-timeline: scroll()) {
  .hero { animation: hero-p linear both; animation-timeline: scroll(root); animation-range: 0 760px; }
  @keyframes hero-p { from { --p: 0; } to { --p: 1; } }
}

/* ── reveals ── */
.hp.rv [data-rv] { opacity: 0; transform: translate3d(0, 30px, 0); }
.hp.rv [data-rv='frame'] { transform: perspective(1400px) translate3d(0, 46px, 0) rotateX(9deg) scale(.95); transform-origin: 50% 100%; }
.hp.rv [data-rv].in {
  opacity: 1; transform: none;
  transition: opacity .9s ease, transform 1.1s var(--out);
  transition-delay: calc(var(--i, 0) * 110ms);
}

/* ── splits ── */
.split { display: grid; gap: clamp(36px, 6vw, 88px); align-items: center; }
.split.wide-left { grid-template-columns: minmax(0, 7fr) minmax(0, 5fr); }
.split.wide-right { grid-template-columns: minmax(0, 5fr) minmax(0, 7fr); }

.spec { margin: 30px 0 0; display: grid; border-top: 1px solid var(--line); }
.spec div { display: grid; grid-template-columns: 92px 1fr; gap: 16px; padding: 13px 0; border-bottom: 1px solid var(--line); }
.spec dt { font-size: 10.5px; font-weight: 600; letter-spacing: .16em; text-transform: uppercase; color: var(--ink3); padding-top: 4px; }
.spec dd { margin: 0; font-size: 15px; line-height: 1.5; color: var(--ink2); }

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
.faces { display: grid; grid-template-columns: repeat(5, minmax(0, 1fr)); gap: 14px; margin-top: clamp(48px, 6vw, 76px); }
.face {
  position: relative; overflow: hidden;
  display: flex; flex-direction: column; text-align: left; padding: 8px 8px 16px; border-radius: 20px; cursor: pointer;
  font: inherit; color: var(--ink); border: 1px solid transparent; background: transparent;
  transition: background .25s ease, border-color .25s ease, transform .25s ease;
}
.face:hover { background: rgba(246, 243, 238, .04); transform: translateY(-3px); }
.face[aria-pressed='true'] { background: rgba(246, 243, 238, .07); border-color: color-mix(in srgb, var(--sw) 45%, transparent); }
.face-img { display: block; border-radius: 13px; overflow: hidden; aspect-ratio: 5 / 3; background: #000; box-shadow: 0 0 0 1px var(--line); }
.face-img img { display: block; width: 100%; height: 100%; }
.face b { display: flex; align-items: center; gap: 8px; margin: 14px 6px 0; font-size: 15px; font-weight: 600; }
.face b::before { content: ''; width: 8px; height: 8px; border-radius: 50%; background: var(--sw); }
.face > span:last-child { margin: 4px 6px 0; font-size: 13px; line-height: 1.45; color: var(--ink3); }

/* ── drawers ── */
.trio { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: clamp(20px, 3.4vw, 44px); max-width: 1040px; }
.trio figure { margin: 0; }
.trio figure:nth-child(2) { margin-top: 40px; }
.trio figcaption { display: flex; flex-direction: column; gap: 5px; padding: 22px 6px 0; }
.trio figcaption b { font-size: 17px; font-weight: 600; }
.trio figcaption span { font-size: 14.5px; line-height: 1.5; color: var(--ink3); }
#rooms .wrap { display: grid; grid-template-columns: minmax(0, 4fr) minmax(0, 8fr); gap: clamp(32px, 5vw, 72px); align-items: center; }
#rooms .sh { margin-bottom: 0; }

/* ── chips ── */
.chips { list-style: none; margin: 28px 0 0; padding: 0; display: flex; flex-wrap: wrap; gap: 8px; }
.chips li { padding: 8px 15px; border-radius: 999px; font-size: 14px; font-weight: 500; color: var(--ink); background: rgba(246, 243, 238, .06); border: 1px solid var(--line); }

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
.page.off { cursor: default; }
.page.off b { color: var(--ink2); }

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
.steps li { display: grid; grid-template-columns: 30px 1fr; gap: 12px; align-items: start; padding: 15px 0; border-bottom: 1px solid var(--line); font-size: 15px; line-height: 1.55; color: var(--ink2); }
.steps .n {
  width: 26px; height: 26px; border-radius: 50%; display: grid; place-items: center;
  font-size: 12.5px; font-weight: 700; color: var(--acc); border: 1px solid color-mix(in srgb, var(--acc) 40%, transparent);
}
.steps-card .fine { margin-top: 14px; text-align: center; }

.homes { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 14px; margin-top: clamp(56px, 7vw, 96px); }
.homes figure { margin: 0; border-radius: 18px; overflow: hidden; aspect-ratio: 4 / 3; box-shadow: 0 0 0 1px var(--line); background: #111; }
.homes img { display: block; width: 100%; height: 100%; object-fit: cover; transition: transform .8s var(--out); }
.homes figure:hover img { transform: scale(1.04); }
.homes + .fine { margin-top: 20px; }

/* ── stats ── */
.stats { padding-top: 0; }
.stats .fine { margin-top: 0; }

/* ── footer ── */
.ft { border-top: 1px solid var(--line); padding: 56px 0 64px; }
.ft-in { display: grid; grid-template-columns: minmax(0, 4fr) minmax(0, 8fr); gap: 48px; }
.ft-brand p { margin: 16px 0 0; max-width: 30em; font-size: 13.5px; line-height: 1.6; color: var(--ink3); }
.ft-links { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 24px; }
.ft-links p { margin: 0 0 12px; font-size: 10.5px; font-weight: 600; letter-spacing: .18em; text-transform: uppercase; color: var(--ink3); }
.ft-links a { display: block; padding: 4px 0; font-size: 14px; color: var(--ink2); }
.ft-links a:hover { color: var(--acc); }

/* ── tablet ── */
@media (max-width: 1080px) {
  .hero { min-height: 0; }
  .copy, .stage { grid-column: 1 / -1; }
  .stage { max-width: 760px; margin: 28px auto 0; width: 100%; }
  .stage :deep(.af) { margin: 0; }
  .readout { margin-left: 0; }
  .split.wide-left, .split.wide-right { grid-template-columns: 1fr; }
  .split.wide-right > .txt { order: 2; }
  #rooms .wrap { grid-template-columns: 1fr; }
  .need { grid-template-columns: 1fr; }
  .faces { grid-template-columns: repeat(5, minmax(150px, 1fr)); overflow-x: auto; padding-bottom: 6px; scrollbar-width: none; }
  .ft-in { grid-template-columns: 1fr; }
  .b1 { width: 110vw; right: -30%; top: 20%; }
  .b2 { width: 90vw; left: -20%; top: 44%; }
  .b3 { width: 60vw; top: 60%; }
  .b4 { width: 90vw; }
  .pulse { left: 50%; top: 66%; }
}
@media (max-width: 900px) {
  .hd-links {
    display: none; position: absolute; left: 0; right: 0; top: 100%; flex-direction: column; align-items: stretch;
    padding: 10px 20px 18px; background: rgba(11, 11, 12, .96); border-bottom: 1px solid var(--line);
  }
  .hd.open .hd-links { display: flex; }
  .hd-links a { padding: 13px 8px; font-size: 16px; border-radius: 12px; }
  .menu-btn { display: inline-flex; }
}
/* ── phone ── */
@media (max-width: 720px) {
  .wrap, .hd-in { padding: 0 20px; }
  .hd-in { height: 60px; }
  .hero { padding-top: 24px; }
  h1 { font-size: clamp(3.1rem, 16vw, 4.2rem); }
  .btn { height: 52px; padding: 0 24px; flex: 1 1 auto; }
  .facts { grid-template-columns: repeat(4, auto); justify-content: space-between; }
  .facts div { padding: 0 0 0 12px; }
  .facts dt { letter-spacing: .12em; font-size: 10px; }
  .facts dd { font-size: 13.5px; }
  .readout { margin-top: 30px; }
  /* The three drawers become one row to swipe. */
  .trio {
    display: flex; gap: 16px; max-width: none; margin: 0 -20px; padding: 0 20px 8px;
    overflow-x: auto; scroll-snap-type: x mandatory; scrollbar-width: none;
  }
  .trio::-webkit-scrollbar { display: none; }
  .trio figure { flex: 0 0 66%; scroll-snap-align: center; }
  .trio figure:nth-child(2) { margin-top: 0; }
  .boards { grid-template-columns: 1fr; }
  .also { grid-template-columns: 1fr; }
  .homes { grid-template-columns: 1fr 1fr; }
  .spec div { grid-template-columns: 80px 1fr; }
  .steps-card { padding: 22px; }
  .ft-links { grid-template-columns: 1fr 1fr; }
  .rec { padding: 14px; gap: 12px; }
}
@media (prefers-reduced-motion: reduce) {
  .hp { transition: none; }
  .btn, .more span, .rec, .face, .page, .hd, .homes img { transition: none; }
  .hd, .copy > *, .readout, .aurora, .bl, .pulse, .st-in, .st-float,
  .dots button::after, .rec::after, .face::after { animation: none !important; }
  .hero { animation: none; --p: 0; }
  .pulse { display: none; }
  .copy, .st-scroll, .au-in { transform: none; opacity: 1; }
}
</style>
