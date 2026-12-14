<script setup lang="ts">
import { ref, computed, onMounted, onUnmounted, nextTick } from 'vue'
import { withBase } from 'vitepress'
import AuraFrame from './AuraFrame.vue'

/* ── The colours ────────────────────────────────────────────────────────────
   On the panel, the accent comes from the album cover. On this page it comes
   from the CAPTURE in view: `acc` is the colour the firmware actually painted
   there, sampled with PIL from the webp (the play disc, the clock colon, the
   progress fill), and `tone` is the cover's own hue, lifted, for the glow
   around the frame.

   Sampled values, docs/public/aura/*.webp:
     player            play disc   #EEE6DE   (Alcest: ink on navy, so warm white)
     clock-aura        colon       #FFAE73   (Neurosis)
     update-popup      play disc   #FFAE73
     settings-screen   slider fill #FFAE73
     clock-duo-photo   play disc   #DEC993   (Cbarrgs)
     clock-amber       minutes     #E7B252   (the Amber theme's own gold)
     lyrics, rooms, queue, library, clock-duo/dial/quiet, the other settings
                       play disc   #EEE6DE   (Slomosa: a black and white cover)
   Every one of them is light enough to pass WCAG AA as text on the page's
   #0B0B0C ground (the lowest, #E7B252, is 10.3:1), and the buttons filled with
   them carry #14110E ink (10:1 or better). */
type Pal = { acc: string; tone: string }
const PAL = {
  navy:   { acc: '#EEE6DE', tone: '#4F6BB5' },
  orange: { acc: '#FFAE73', tone: '#C2470F' },
  sand:   { acc: '#DEC993', tone: '#5B63B0' },
  mono:   { acc: '#EEE6DE', tone: '#8C8780' },
  gold:   { acc: '#E7B252', tone: '#B87A20' },
  ok:     { acc: '#7FD6A0', tone: '#2F8F64' },   // AURA_HEX_OK, "this is live"
} satisfies Record<string, Pal>

/* ── Hero: the slab cycles through five captures ─────────────────────────── */
const heroShots = [
  { src: '/aura/player.webp', pal: PAL.navy, name: 'Player', track: 'Le miroir · Alcest',
    alt: 'The SonosESP player: the album cover on the left, and on the right the room, the track Le miroir by Alcest, a progress bar, transport buttons and volume' },
  { src: '/aura/clock-aura.webp', pal: PAL.orange, name: 'Aura clock', track: 'Blind · Neurosis',
    alt: 'The Aura clock face: 4:26 in large digits with an orange colon, an hourly forecast and a mini player' },
  { src: '/aura/clock-duo-photo.webp', pal: PAL.sand, name: 'Duo clock', track: 'Almohada · Cbarrgs',
    alt: 'The Duo clock face over a photo of a lake at dusk: the album cover beside the time, the forecast and transport buttons' },
  { src: '/aura/lyrics.webp', pal: PAL.mono, name: 'Lyrics', track: 'Slomosa',
    alt: 'Synced lyrics over the dimmed cover, the current line lit, with the player controls beside them' },
  { src: '/aura/clock-amber.webp', pal: PAL.gold, name: 'Amber clock', track: 'Almohada · Cbarrgs',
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

/* ── Colour from the cover: four records ─────────────────────────────────── */
const records = [
  { src: '/aura/clock-aura.webp', pal: PAL.orange, title: 'Blind', artist: 'Neurosis',
    note: 'A cover in burnt orange and red. The panel takes the orange.',
    alt: 'The Aura clock face while Blind by Neurosis plays: an orange colon, an orange play disc and a warm brown ground' },
  { src: '/aura/clock-duo-photo.webp', pal: PAL.sand, title: 'Almohada', artist: 'Cbarrgs',
    note: 'A pale sky over a green hill. The panel takes the sand.',
    alt: 'The Duo clock face while Almohada by Cbarrgs plays: a sand-coloured colon, play disc and progress bar' },
  { src: '/aura/player.webp', pal: PAL.navy, title: 'Le miroir', artist: 'Alcest',
    note: 'Pale ink on deep navy. Navy is too dark to draw with, so the panel uses warm white.',
    alt: 'The player while Le miroir by Alcest plays: a warm white play disc and progress bar on a near-black ground' },
  { src: '/aura/clock-duo.webp', pal: PAL.mono, title: 'There is Nothing New Under the Sun', artist: 'Slomosa',
    note: 'A black and white cover has no colour to give, so: warm white again.',
    alt: 'The Duo clock face while Slomosa plays: a black and white cover, and every control in warm white' },
]
const recIdx = ref(0)

/* ── Clock faces ─────────────────────────────────────────────────────────── */
const faces = [
  { src: '/aura/clock-duo-photo.webp', pal: PAL.sand, name: 'Duo',
    note: 'The cover beside the time, here over the photo of the day.',
    alt: 'The Duo clock face over a photo background: the album cover, the time, the forecast and transport buttons' },
  { src: '/aura/clock-aura.webp', pal: PAL.orange, name: 'Aura',
    note: 'Large digits, the forecast and a mini player.',
    alt: 'The Aura clock face: large digits, an hourly forecast and a mini player' },
  { src: '/aura/clock-dial.webp', pal: PAL.mono, name: 'Dial',
    note: 'An analogue dial, with what is playing beside it.',
    alt: 'The Dial clock face: an analogue clock, the date and weather, and the current track with transport buttons' },
  { src: '/aura/clock-quiet.webp', pal: PAL.mono, name: 'Quiet',
    note: 'Only the time and one line for the track.',
    alt: 'The Quiet clock face: the time in large digits and one line naming the current track' },
  { src: '/aura/clock-amber.webp', pal: PAL.gold, name: 'Amber',
    note: 'Stacked digits in gold, with the weather in detail.',
    alt: 'The Amber clock face: stacked hour and minutes, weather details, a mini player and an hourly forecast' },
]
const faceIdx = ref(0)

/* ── Settings ────────────────────────────────────────────────────────────────
   Six sections on the panel, five pictured. The Network page is left out on
   purpose: a capture of it shows the owner's Wi-Fi name and address. */
const pages = [
  { name: 'Appearance', src: '/aura/settings-appearance.webp', pal: PAL.mono,
    note: 'The theme (Aura, Immersive or Amber), the home screen and the colour.',
    alt: 'Settings, Appearance: three theme cards, a Player or Clock home screen switch and the colour setting' },
  { name: 'Screen', src: '/aura/settings-screen.webp', pal: PAL.orange,
    note: 'Brightness, auto-dim and night mode.',
    alt: 'Settings, Screen: a brightness slider, auto-dim times, a dim level and night mode' },
  { name: 'Clock', src: '/aura/settings-clock.webp', pal: PAL.mono,
    note: 'When the clock shows, which face, 24-hour time and the photo background.',
    alt: 'Settings, Clock: when to show the clock, the delay, the face, 24-hour time and the photo background switch' },
  { name: 'Speakers', src: '/aura/settings-speakers.webp', pal: PAL.mono,
    note: 'The room this panel controls, its volume and its group.',
    alt: 'Settings, Speakers: the Living Room speaker with its volume, and a button to find other speakers' },
  { name: 'Network', src: '', pal: PAL.mono,
    note: 'Wi-Fi. Not pictured, because a capture would show a network name.', alt: '' },
  { name: 'System', src: '/aura/settings-system.webp', pal: PAL.mono,
    note: 'Version and updates, the Stable or Nightly channel, restart and recent restarts.',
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
  clock:    () => faces[faceIdx.value].pal,
  rooms:    () => PAL.mono,
  library:  () => PAL.mono,
  settings: () => pages[pageIdx.value].pal,
  updates:  () => PAL.orange,
  install:  () => PAL.gold,
  stats:    () => PAL.ok,
}
const active = ref('hero')
const rootVars = computed(() => {
  const p = sectionPal[active.value]()
  return { '--acc': p.acc, '--tone': p.tone }
})
/* Each section also carries its own colours as --sa / --st. They are only USED
   when the page cannot follow the scroll (no JS, or a viewport tall enough to
   show several sections at once): then every section is lit by its own
   capture instead of by the page. */
const secVars = (key: string) => {
  const p = sectionPal[key]()
  return { '--sa': p.acc, '--st': p.tone }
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
function onScroll() { scrolled.value = window.scrollY > 8 }

/* ── A live clock, the visitor's own time, like the panel's corner clock ─── */
const now = ref('')
let clockTimer: ReturnType<typeof setInterval> | undefined
function tick() {
  now.value = new Date().toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' })
}

let io: IntersectionObserver | null = null
let heroIo: IntersectionObserver | null = null
const root = ref<HTMLElement | null>(null)
const heroEl = ref<HTMLElement | null>(null)

onMounted(async () => {
  reduced = !!window.matchMedia?.('(prefers-reduced-motion: reduce)').matches
  document.addEventListener('pointerdown', onDocPointer)
  document.addEventListener('keydown', onKey)
  window.addEventListener('scroll', onScroll, { passive: true })
  onScroll()
  tick()
  clockTimer = setInterval(tick, 15000)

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
})
onUnmounted(() => {
  clearInterval(heroTimer)
  clearInterval(clockTimer)
  io?.disconnect(); heroIo?.disconnect()
  document.removeEventListener('pointerdown', onDocPointer)
  document.removeEventListener('keydown', onKey)
  window.removeEventListener('scroll', onScroll)
  window.removeEventListener('resize', onResize)
})

const one = (src: string, alt: string) => [{ src, alt }]
</script>

<template>
  <div ref="root" class="hp" :class="{ live }" :style="rootVars">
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
          <a :href="withBase('/guide/features')">Features</a>
          <a :href="withBase('/guide/hardware')">Guide</a>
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
        <div class="wrap hero-grid">
          <div class="copy">
            <p class="status">
              <span class="dot" aria-hidden="true"></span>
              <span v-if="now" class="clock">{{ now }}</span>
              <span>Version 2.5 &middot; Aura</span>
            </p>
            <h1>Now playing,<br>in <span class="word">colour.</span></h1>
            <p class="lede">
              SonosESP turns a GUITION ESP32-P4 touchscreen into a Sonos controller
              and now-playing display. The whole screen takes its colour from the
              album cover, and follows it from track to track.
            </p>
            <div class="cta">
              <a class="btn acc" :href="withBase('/guide/install')">
                Install it <span aria-hidden="true">&#8594;</span>
              </a>
              <a class="btn ghost" href="#colour">See it</a>
            </div>
            <dl class="facts">
              <div><dt>Price</dt><dd>Free</dd></div>
              <div><dt>Source</dt><dd>Open, MIT</dd></div>
              <div><dt>Panels</dt><dd>4&Prime; and 7&Prime;</dd></div>
              <div><dt>Cloud</dt><dd>None, no account</dd></div>
            </dl>
          </div>

          <figure class="stage">
            <AuraFrame slab eager :shots="heroShots" :index="heroIdx" />
            <figcaption class="readout">
              <span class="sw" aria-hidden="true"></span>
              <span class="hex">{{ heroShots[heroIdx].pal.acc }}</span>
              <span class="what">
                <b>{{ heroShots[heroIdx].name }}</b>
                <span class="trk">{{ heroShots[heroIdx].track }}</span>
              </span>
              <span class="dots" role="group" aria-label="Screen shown">
                <button v-for="(s, i) in heroShots" :key="s.src" type="button"
                        :aria-pressed="i === heroIdx" :aria-label="s.name"
                        @click="pickHero(i)"></button>
              </span>
            </figcaption>
          </figure>
        </div>
      </section>

      <!-- ══ Colour from the cover ═════════════════════════════════════════ -->
      <section id="colour" class="sec" data-sec="colour" :style="secVars('colour')">
        <div class="wrap">
          <header class="sh center">
            <p class="kicker"><span class="dot" aria-hidden="true"></span>Colour from the cover</p>
            <h2>The cover picks the <span class="word">colour.</span></h2>
            <p class="lede">
              When a track starts, the panel reads its artwork, takes one colour
              from it and repaints with that: the play disc, the progress bar, the
              clock&rsquo;s colon, even the tint of the ground. This page does the
              same with the screenshot in view. Pick a record.
            </p>
          </header>

          <div class="split wide-left">
            <AuraFrame :shots="records" :index="recIdx" />
            <ul class="records">
              <li v-for="(r, i) in records" :key="r.src">
                <button type="button" class="rec" :aria-pressed="i === recIdx"
                        :style="{ '--sw': r.pal.acc }" @click="recIdx = i">
                  <span class="rec-sw" aria-hidden="true"></span>
                  <span class="rec-t">
                    <b>{{ r.title }}</b>
                    <span class="rec-a">{{ r.artist }}</span>
                    <span class="rec-n">{{ r.note }}</span>
                  </span>
                  <code>{{ r.pal.acc }}</code>
                </button>
              </li>
            </ul>
          </div>
          <p class="fine center">
            Real captures from a 4&Prime; panel. Aura is one of three themes:
            Immersive fills the screen with the cover, and Amber keeps its own gold.
            <a :href="withBase('/guide/themes')">About themes</a>
          </p>
        </div>
      </section>

      <!-- ══ Player ════════════════════════════════════════════════════════ -->
      <section id="player" class="sec" data-sec="player" :style="secVars('player')">
        <div class="wrap split wide-left">
          <AuraFrame :shots="one('/aura/player.webp', heroShots[0].alt)" />
          <div class="txt">
            <p class="kicker"><span class="dot" aria-hidden="true"></span>The player</p>
            <h2>One screen for the music.</h2>
            <p class="lede">
              The cover on the left, the controls on the right, and nothing you
              have to hunt for. It plays whatever the speaker already plays.
            </p>
            <dl class="spec">
              <div><dt>Room</dt><dd>The pill at the top names the room and opens the others.</dd></div>
              <div><dt>Track</dt><dd>Title, artist and album, with a progress bar you can drag.</dd></div>
              <div><dt>Transport</dt><dd>Previous, play or pause, next, and volume underneath.</dd></div>
              <div><dt>Bottom row</dt><dd>Shuffle, repeat, lyrics and the sleep timer.</dd></div>
              <div><dt>Corner</dt><dd>The time, the weather and a shortcut to the queue.</dd></div>
            </dl>
          </div>
        </div>
      </section>

      <!-- ══ Lyrics ════════════════════════════════════════════════════════ -->
      <section id="lyrics" class="sec" data-sec="lyrics" :style="secVars('lyrics')">
        <div class="wrap split wide-right">
          <div class="txt">
            <p class="kicker"><span class="dot" aria-hidden="true"></span>Synced lyrics</p>
            <h2>Lyrics that keep time.</h2>
            <p class="lede">
              Tap the lyrics button and the cover dims into a reel: the line
              being sung is lit, the next ones wait below it.
            </p>
            <ul class="ticks">
              <li>Time-synced lines from <a href="https://lrclib.net/" target="_blank" rel="noopener">LRCLIB</a>, a free database. No account.</li>
              <li>A song without synced lyrics just keeps its cover.</li>
              <li>The controls stay where they were.</li>
            </ul>
            <p class="fine">The lines in this capture were made up for the screenshot.</p>
          </div>
          <AuraFrame :shots="one('/aura/lyrics.webp', heroShots[3].alt)" />
        </div>
      </section>

      <!-- ══ Clock faces ═══════════════════════════════════════════════════ -->
      <section id="clock" class="sec" data-sec="clock" :style="secVars('clock')">
        <div class="wrap">
          <header class="sh center">
            <p class="kicker"><span class="dot" aria-hidden="true"></span>Clock faces</p>
            <h2>Five clocks. Each one still plays.</h2>
            <p class="lede">
              The panel can turn into a clock when the music pauses, when it stops,
              or after a while without a touch. Every face keeps the track and the
              transport in reach, most show the weather, and night mode dims the
              screen between two times you choose.
            </p>
          </header>
          <div class="faces-stage">
            <AuraFrame :shots="faces" :index="faceIdx" />
          </div>
          <div class="faces" role="group" aria-label="Clock face">
            <button v-for="(f, i) in faces" :key="f.src" type="button" class="face"
                    :aria-pressed="i === faceIdx" :style="{ '--sw': f.pal.acc }"
                    @click="faceIdx = i">
              <span class="face-img">
                <img :src="withBase(f.src)" alt="" width="800" height="480" loading="lazy" decoding="async" />
              </span>
              <b>{{ f.name }}</b>
              <span>{{ f.note }}</span>
            </button>
          </div>
        </div>
      </section>

      <!-- ══ Rooms, queue, sleep ═══════════════════════════════════════════ -->
      <section id="rooms" class="sec" data-sec="rooms" :style="secVars('rooms')">
        <div class="wrap">
          <header class="sh">
            <p class="kicker"><span class="dot" aria-hidden="true"></span>Rooms and drawers</p>
            <h2>Rooms, queue and sleep slide in from the side.</h2>
            <p class="lede">
              Three drawers open over the player and close again. The music and
              the cover stay behind them.
            </p>
          </header>
          <div class="trio">
            <figure>
              <AuraFrame crop="drawer" :spill="false"
                         :shots="one('/aura/rooms.webp', 'The Rooms drawer: the Living Room speaker with its volume, and a button to find other speakers')" />
              <figcaption><b>Rooms</b><span>Choose a room, set its volume, and group speakers so they play together.</span></figcaption>
            </figure>
            <figure>
              <AuraFrame crop="drawer" :spill="false"
                         :shots="one('/aura/queue.webp', 'The Queue drawer: numbered tracks with their lengths, the current one marked, and Shuffle and Clear buttons')" />
              <figcaption><b>Queue</b><span>See what is next, tap a track to jump to it, shuffle it or clear it.</span></figcaption>
            </figure>
            <figure>
              <AuraFrame crop="drawer" :spill="false"
                         :shots="one('/aura/sleep-timer.webp', 'The Sleep timer drawer: buttons for 15, 30, 45, 60 and 90 minutes')" />
              <figcaption><b>Sleep timer</b><span>15 to 90 minutes. A timer set by voice or in the Sonos app shows up here too.</span></figcaption>
            </figure>
          </div>
        </div>
      </section>

      <!-- ══ Library ═══════════════════════════════════════════════════════ -->
      <section id="library" class="sec" data-sec="library" :style="secVars('library')">
        <div class="wrap split wide-left">
          <AuraFrame :shots="one('/aura/library.webp', 'The Library screen: tiles for Favorites, Sonos Playlists, Internet Radio, Music Library, Music Shares and Line-In, with a mini player underneath')" />
          <div class="txt">
            <p class="kicker"><span class="dot" aria-hidden="true"></span>Library</p>
            <h2>What you saved in Sonos is already here.</h2>
            <p class="lede">
              The panel asks the speaker what it has and lists that. Anything saved
              in the Sonos app plays from here, whichever service it came from, and
              there is nothing to sign in to on the panel.
            </p>
            <ul class="chips">
              <li>Favorites</li><li>Sonos Playlists</li><li>Internet Radio</li>
              <li>Music Library</li><li>Music Shares</li><li>Line-In</li>
            </ul>
            <a class="more" :href="withBase('/guide/sources')">How sources work <span aria-hidden="true">&#8594;</span></a>
          </div>
        </div>
      </section>

      <!-- ══ Settings ══════════════════════════════════════════════════════ -->
      <section id="settings" class="sec" data-sec="settings" :style="secVars('settings')">
        <div class="wrap split wide-right">
          <div class="txt">
            <p class="kicker"><span class="dot" aria-hidden="true"></span>Settings</p>
            <h2>Six sections, all on the panel.</h2>
            <p class="lede">
              No companion app and no web page to find. Everything is set on the
              screen itself, and the music keeps its corner while you do.
            </p>
            <ol class="pages">
              <li v-for="(p, i) in pages" :key="p.name">
                <button v-if="p.src" type="button" class="page" :aria-pressed="i === pageIdx" @click="pageIdx = i">
                  <span class="n">{{ String(i + 1).padStart(2, '0') }}</span>
                  <span><b>{{ p.name }}</b><span class="d">{{ p.note }}</span></span>
                </button>
                <div v-else class="page off">
                  <span class="n">{{ String(i + 1).padStart(2, '0') }}</span>
                  <span><b>{{ p.name }}</b><span class="d">{{ p.note }}</span></span>
                </div>
              </li>
            </ol>
          </div>
          <AuraFrame :shots="pictured" :index="pageShot" />
        </div>
      </section>

      <!-- ══ Updates ═══════════════════════════════════════════════════════ -->
      <section id="updates" class="sec" data-sec="updates" :style="secVars('updates')">
        <div class="wrap split wide-left">
          <AuraFrame :shots="one('/aura/update-popup.webp', 'The player with a pill across the top reading Version 2.5.0 is ready, and an Update button')" />
          <div class="txt">
            <p class="kicker"><span class="dot" aria-hidden="true"></span>Updates</p>
            <h2>New versions arrive over Wi-Fi.</h2>
            <p class="lede">
              When one is out, a pill appears on the player. Tap Update and the
              panel downloads it, installs it and restarts. The cable is for the
              first install only.
            </p>
            <ul class="ticks">
              <li>Stable is the default channel. Nightly carries test builds.</li>
              <li>If a new version fails in its first minute, the panel goes back to the one before.</li>
              <li>Wi-Fi and speaker settings are kept.</li>
            </ul>
            <a class="more" :href="withBase('/guide/updates')">How updating works <span aria-hidden="true">&#8594;</span></a>
          </div>
        </div>
      </section>

      <!-- ══ What you need, and install ════════════════════════════════════ -->
      <section id="install" class="sec" data-sec="install" :style="secVars('install')">
        <div class="wrap">
          <header class="sh">
            <p class="kicker"><span class="dot" aria-hidden="true"></span>What you need</p>
            <h2>One panel, one cable, a browser.</h2>
            <p class="lede">
              The panels arrive as a finished touchscreen with the electronics on
              the back. There is nothing to solder and nothing to install on your
              computer.
            </p>
          </header>

          <div class="need">
            <div class="boards">
              <article class="board">
                <p class="b-size">4&Prime;</p>
                <dl>
                  <div><dt>Part</dt><dd>GUITION JC4880P443C</dd></div>
                  <div><dt>Screen</dt><dd>800 &times; 480, capacitive touch</dd></div>
                  <div><dt>Suits</dt><dd>A bedside table, a desk, a shelf</dd></div>
                </dl>
              </article>
              <article class="board">
                <p class="b-size">7&Prime;</p>
                <dl>
                  <div><dt>Part</dt><dd>GUITION JC1060P470C</dd></div>
                  <div><dt>Screen</dt><dd>1024 &times; 600, capacitive touch</dd></div>
                  <div><dt>Suits</dt><dd>A kitchen or a living room, read from across it</dd></div>
                </dl>
              </article>
              <ul class="ticks also">
                <li>A Sonos system, on the same network as the panel.</li>
                <li>2.4 GHz Wi-Fi. The panel does not join 5 GHz networks.</li>
                <li>A USB-C <em>data</em> cable, and Chrome, Edge or Opera on a computer.</li>
              </ul>
              <a class="more" :href="withBase('/guide/hardware')">Which panel to buy <span aria-hidden="true">&#8594;</span></a>
            </div>

            <div class="steps-card">
              <p class="steps-h">Install</p>
              <ol class="steps">
                <li><span class="n">01</span><span><b>Plug the panel in.</b> USB-C, to a computer.</span></li>
                <li><span class="n">02</span><span><b>Pick your panel</b> on the install page and press Connect. Writing takes about a minute.</span></li>
                <li><span class="n">03</span><span><b>Join your Wi-Fi</b> on the panel. It finds your speakers by itself.</span></li>
              </ol>
              <a class="btn acc block" :href="withBase('/guide/install')">
                Open the installer <span aria-hidden="true">&#8594;</span>
              </a>
              <p class="fine">Free, with no account. The firmware is MIT licensed.</p>
            </div>
          </div>

          <div class="homes">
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
          <p class="fine center">
            Photos sent in by people who built one. They show earlier versions of the interface.
          </p>
        </div>
      </section>

      <!-- ══ Stats ═════════════════════════════════════════════════════════ -->
      <section id="stats" class="sec stats" data-sec="stats" :style="secVars('stats')">
        <div class="wrap">
          <StatsPanel />
          <p class="fine center">
            Counted anonymously at startup, and you can turn it off on the panel.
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
            Free and open source, MIT licensed. An independent project, not
            affiliated with or endorsed by Sonos, Inc.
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
            <a :href="withBase('/guide/features')">Everything it does</a>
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
            <a href="https://ko-fi.com/pizzapasta" target="_blank" rel="noopener">Support on Ko-fi</a>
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
  position: relative; isolation: isolate;
  background: var(--ground); color: var(--ink);
  font-family: var(--au-sans); font-size: 16px; line-height: 1.6;
  /* --acc and --tone are registered colours (custom.css), so this transition
     eases every glow, button and highlighted word on the page together. */
  transition: --acc var(--fade), --tone var(--fade);
}
/* Without a page that follows the scroll, each section wears its own colours. */
.hp:not(.live) .sec { --acc: var(--sa); --tone: var(--st); }

/* The room's light: a soft wash from the top of the viewport. It tints, it
   does not fill: the ground stays near-black. */
.hp-wash {
  position: fixed; inset: 0 0 auto 0; height: min(100vh, 1100px); z-index: -1; pointer-events: none;
  background:
    radial-gradient(64% 58% at 80% -6%, color-mix(in oklab, var(--tone) 30%, transparent), transparent 72%),
    radial-gradient(46% 44% at 4% 4%, color-mix(in oklab, var(--acc) 9%, transparent), transparent 72%);
}
.hp:not(.live) .hp-wash { position: absolute; }

.wrap { max-width: 1240px; margin: 0 auto; padding: 0 32px; }
a { color: inherit; }

/* ── header ── */
.hd {
  position: sticky; top: 0; z-index: 30;
  border-bottom: 1px solid transparent;
  transition: background .25s ease, border-color .25s ease;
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
.sec { position: relative; padding: clamp(72px, 10vw, 136px) 0; }
.kicker, .status {
  display: flex; align-items: center; gap: 10px; margin: 0 0 20px;
  font-size: 11.5px; font-weight: 600; letter-spacing: .18em; text-transform: uppercase; color: var(--ink2);
}
.dot { width: 8px; height: 8px; border-radius: 50%; background: var(--acc); box-shadow: 0 0 14px var(--acc); flex: none; }
h1, h2 { margin: 0; font-weight: 700; color: var(--ink); text-wrap: balance; }
h2 { font-size: clamp(2rem, 4.1vw, 3.25rem); line-height: 1.04; letter-spacing: -.035em; }
.word {
  background: linear-gradient(96deg, var(--acc) 20%, color-mix(in oklab, var(--tone) 62%, var(--acc)) 100%);
  -webkit-background-clip: text; background-clip: text; color: transparent;
  -webkit-text-fill-color: transparent;
}
.lede { margin: 22px 0 0; font-size: clamp(1.02rem, 1.35vw, 1.16rem); line-height: 1.65; color: var(--ink2); max-width: 34em; text-wrap: pretty; }
.fine { margin: 22px 0 0; font-size: 13.5px; line-height: 1.6; color: var(--ink3); }
.fine a, .ticks a { color: var(--acc); font-weight: 600; text-decoration: underline; text-decoration-color: color-mix(in srgb, var(--acc) 40%, transparent); text-underline-offset: 3px; }
.center { text-align: center; }
.fine.center { margin-top: 40px; }
.sh { max-width: 760px; margin-bottom: clamp(44px, 6vw, 76px); }
.sh.center { margin-left: auto; margin-right: auto; }
.sh.center .kicker { justify-content: center; }
.sh.center .lede { margin-left: auto; margin-right: auto; }

.btn {
  display: inline-flex; align-items: center; justify-content: center; gap: 10px;
  height: 54px; padding: 0 28px; border-radius: 999px; font-weight: 600; font-size: 16px;
  transition: transform .16s ease, filter .16s ease, border-color .16s ease, background .16s ease;
}
.btn.acc { background: var(--acc); color: var(--on-acc); box-shadow: 0 14px 44px -14px var(--acc); }
.btn.acc:hover { transform: translateY(-1px); filter: brightness(1.06); }
.btn.ghost { border: 1px solid var(--line2); color: var(--ink); background: rgba(246, 243, 238, .03); }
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
.hero { padding: clamp(36px, 5vw, 72px) 0 clamp(72px, 9vw, 120px); }
.hero-grid { display: grid; grid-template-columns: repeat(12, minmax(0, 1fr)); gap: 24px; align-items: center; }
.copy { grid-column: 1 / span 5; position: relative; z-index: 2; }
.stage { grid-column: 6 / span 7; margin: 0; min-width: 0; }
.status .clock { font-variant-numeric: tabular-nums; color: var(--ink); }
.status .clock::after { content: ''; display: inline-block; width: 1px; height: 10px; margin-left: 10px; background: var(--line2); vertical-align: middle; }
h1 { font-size: clamp(3rem, 5.1vw, 4.6rem); line-height: .98; letter-spacing: -.05em; }
.hero .lede { margin-top: 28px; }
.cta { display: flex; flex-wrap: wrap; gap: 12px; margin-top: 36px; }
.facts {
  display: grid; grid-template-columns: repeat(4, auto); justify-content: start; gap: 0; margin: 44px 0 0;
  border-top: 1px solid var(--line); padding-top: 18px;
}
.facts div { padding: 0 22px; border-left: 1px solid var(--line); }
.facts div:first-child { padding-left: 0; border-left: 0; }
.facts dt { font-size: 10.5px; font-weight: 600; letter-spacing: .18em; text-transform: uppercase; color: var(--ink3); }
.facts dd { margin: 5px 0 0; font-size: 14.5px; font-weight: 600; color: var(--ink); white-space: nowrap; }

.stage :deep(.af) { margin-right: calc(-1 * clamp(0px, 3vw, 48px)); margin-left: 12px; }
.readout {
  display: grid; grid-template-columns: auto auto 1fr auto; gap: 12px; align-items: center;
  margin: 52px 0 0 56px; padding-top: 14px; border-top: 1px solid var(--line);
  font-size: 11px; font-weight: 600; letter-spacing: .16em; text-transform: uppercase; color: var(--ink3);
}
.sw { width: 12px; height: 12px; border-radius: 50%; background: var(--acc); box-shadow: 0 0 14px var(--acc); }
.hex { font-family: var(--au-mono); letter-spacing: .04em; color: var(--ink); font-size: 12px; font-weight: 500; }
.what { display: flex; gap: 10px; min-width: 0; padding-left: 6px; }
.what b { color: var(--ink2); font-weight: 600; white-space: nowrap; }
.what .trk { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.dots { display: inline-flex; gap: 6px; }
.dots button {
  width: 22px; height: 18px; padding: 7px 0; border: 0; background: transparent; cursor: pointer; background-clip: content-box;
  position: relative;
}
.dots button::before { content: ''; position: absolute; left: 0; right: 0; top: 7px; height: 4px; border-radius: 4px; background: var(--line2); transition: background .3s ease; }
.dots button[aria-pressed='true']::before { background: var(--acc); }

/* ── splits ── */
.split { display: grid; gap: clamp(36px, 6vw, 88px); align-items: center; }
.split.wide-left { grid-template-columns: minmax(0, 7fr) minmax(0, 5fr); }
.split.wide-right { grid-template-columns: minmax(0, 5fr) minmax(0, 7fr); }

.spec { margin: 30px 0 0; display: grid; border-top: 1px solid var(--line); }
.spec div { display: grid; grid-template-columns: 112px 1fr; gap: 16px; padding: 13px 0; border-bottom: 1px solid var(--line); }
.spec dt { font-size: 10.5px; font-weight: 600; letter-spacing: .16em; text-transform: uppercase; color: var(--ink3); padding-top: 4px; }
.spec dd { margin: 0; font-size: 15px; line-height: 1.5; color: var(--ink2); }

/* ── records ── */
.records { list-style: none; margin: 0; padding: 0; display: grid; gap: 10px; }
.rec {
  width: 100%; display: grid; grid-template-columns: auto 1fr auto; gap: 16px; align-items: start; text-align: left;
  padding: 16px 18px; border-radius: 20px; cursor: pointer; font: inherit; color: var(--ink);
  border: 1px solid var(--line); background: rgba(246, 243, 238, .025);
  transition: background .25s ease, border-color .25s ease;
}
.rec:hover { background: rgba(246, 243, 238, .05); }
.rec[aria-pressed='true'] { background: rgba(246, 243, 238, .08); border-color: color-mix(in srgb, var(--sw) 50%, transparent); }
.rec-sw { width: 30px; height: 30px; border-radius: 50%; background: var(--sw); margin-top: 2px; box-shadow: 0 0 0 0 var(--sw); transition: box-shadow .3s ease; }
.rec[aria-pressed='true'] .rec-sw { box-shadow: 0 0 22px -2px var(--sw); }
.rec-t { display: flex; flex-direction: column; min-width: 0; }
.rec-t b { font-size: 16px; font-weight: 600; line-height: 1.3; }
.rec-a { font-size: 14px; color: var(--ink2); }
.rec-n { font-size: 13.5px; line-height: 1.5; color: var(--ink3); margin-top: 6px; display: none; }
.rec[aria-pressed='true'] .rec-n { display: block; }
.rec code { font-family: var(--au-mono); font-size: 12px; color: var(--ink3); padding-top: 5px; background: none; }
.rec[aria-pressed='true'] code { color: var(--sw); }

/* ── clock faces ── */
.faces-stage { max-width: 900px; margin: 0 auto; }
.faces { display: grid; grid-template-columns: repeat(5, minmax(0, 1fr)); gap: 14px; margin-top: clamp(48px, 6vw, 76px); }
.face {
  display: flex; flex-direction: column; text-align: left; padding: 8px 8px 16px; border-radius: 20px; cursor: pointer;
  font: inherit; color: var(--ink); border: 1px solid transparent; background: transparent;
  transition: background .25s ease, border-color .25s ease;
}
.face:hover { background: rgba(246, 243, 238, .04); }
.face[aria-pressed='true'] { background: rgba(246, 243, 238, .07); border-color: color-mix(in srgb, var(--sw) 45%, transparent); }
.face-img { display: block; border-radius: 13px; overflow: hidden; aspect-ratio: 5 / 3; background: #000; box-shadow: 0 0 0 1px var(--line); }
.face-img img { display: block; width: 100%; height: 100%; }
.face b { display: flex; align-items: center; gap: 8px; margin: 14px 6px 0; font-size: 15px; font-weight: 600; }
.face b::before { content: ''; width: 8px; height: 8px; border-radius: 50%; background: var(--sw); }
.face > span:last-child { margin: 4px 6px 0; font-size: 13px; line-height: 1.45; color: var(--ink3); }

/* ── drawers ── */
.trio { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: clamp(20px, 3.4vw, 44px); max-width: 1040px; }
.trio figure { margin: 0; }
.trio figure:nth-child(2) { transform: translateY(40px); }
.trio figcaption { display: flex; flex-direction: column; gap: 5px; padding: 22px 6px 0; }
.trio figcaption b { font-size: 17px; font-weight: 600; }
.trio figcaption span { font-size: 14.5px; line-height: 1.5; color: var(--ink3); }
#rooms { padding-bottom: clamp(110px, 13vw, 176px); }
#rooms .wrap { display: grid; grid-template-columns: minmax(0, 4fr) minmax(0, 8fr); gap: clamp(32px, 5vw, 72px); align-items: center; }
#rooms .sh { margin-bottom: 0; }

/* ── chips ── */
.chips { list-style: none; margin: 28px 0 0; padding: 0; display: flex; flex-wrap: wrap; gap: 8px; }
.chips li { padding: 8px 15px; border-radius: 999px; font-size: 14px; font-weight: 500; color: var(--ink); background: rgba(246, 243, 238, .06); border: 1px solid var(--line); }

/* ── settings ── */
.pages { list-style: none; margin: 30px 0 0; padding: 0; display: grid; gap: 4px; }
.page {
  width: 100%; display: grid; grid-template-columns: 30px 1fr; gap: 12px; text-align: left; align-items: baseline;
  padding: 12px 16px; border-radius: 16px; border: 1px solid transparent; background: transparent;
  font: inherit; color: var(--ink); cursor: pointer; transition: background .2s ease, border-color .2s ease;
}
button.page:hover { background: rgba(246, 243, 238, .04); }
.page[aria-pressed='true'] { background: rgba(246, 243, 238, .08); border-color: var(--line); }
.page .n { font-family: var(--au-mono); font-size: 11.5px; color: var(--ink3); }
.page[aria-pressed='true'] .n { color: var(--acc); }
.page b { display: block; font-size: 15.5px; font-weight: 600; }
.page .d { display: block; font-size: 13.5px; line-height: 1.5; color: var(--ink3); margin-top: 2px; }
.page.off { cursor: default; }
.page.off b { color: var(--ink2); }

/* ── need / install ── */
.need { display: grid; grid-template-columns: minmax(0, 7fr) minmax(0, 5fr); gap: clamp(28px, 4vw, 56px); align-items: start; }
.boards { display: grid; grid-template-columns: 1fr 1fr; gap: 14px; }
.board { padding: 22px 22px 10px; border-radius: 20px; border: 1px solid var(--line); background: rgba(246, 243, 238, .03); }
.b-size { margin: 0 0 14px; font-size: 3rem; line-height: 1; font-weight: 700; letter-spacing: -.04em; color: var(--ink); }
.board dl { margin: 0; }
.board dl div { padding: 11px 0; border-top: 1px solid var(--line); }
.board dt { font-size: 10.5px; font-weight: 600; letter-spacing: .16em; text-transform: uppercase; color: var(--ink3); }
.board dd { margin: 3px 0 0; font-size: 14.5px; color: var(--ink2); }
.also, .boards .more { grid-column: 1 / -1; }
.also { margin-top: 14px; }
.boards .more { margin-top: 8px; }
.steps-card {
  padding: 28px; border-radius: 24px; border: 1px solid color-mix(in srgb, var(--acc) 26%, var(--line));
  background:
    radial-gradient(120% 90% at 100% 0%, color-mix(in oklab, var(--acc) 12%, transparent), transparent 62%),
    rgba(246, 243, 238, .03);
}
.steps-h { margin: 0 0 8px; font-size: 11.5px; font-weight: 600; letter-spacing: .18em; text-transform: uppercase; color: var(--acc); }
.steps { list-style: none; margin: 0 0 24px; padding: 0; }
.steps li { display: grid; grid-template-columns: 34px 1fr; gap: 10px; padding: 15px 0; border-bottom: 1px solid var(--line); font-size: 15px; line-height: 1.55; color: var(--ink2); }
.steps .n { font-family: var(--au-mono); font-size: 12px; color: var(--acc); padding-top: 3px; }
.steps b { color: var(--ink); font-weight: 600; }
.steps-card .fine { margin-top: 14px; text-align: center; }

.homes { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 14px; margin-top: clamp(56px, 7vw, 96px); }
.homes figure { margin: 0; border-radius: 18px; overflow: hidden; aspect-ratio: 4 / 3; box-shadow: 0 0 0 1px var(--line); background: #111; }
.homes img { display: block; width: 100%; height: 100%; object-fit: cover; }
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
  .copy, .stage { grid-column: 1 / -1; }
  .stage { max-width: 760px; margin: 20px auto 0; width: 100%; }
  .stage :deep(.af) { margin: 0; }
  .readout { margin-left: 0; }
  .split.wide-left, .split.wide-right { grid-template-columns: 1fr; }
  .split.wide-right > .txt { order: 2; }
  #rooms .wrap { grid-template-columns: 1fr; }
  .need { grid-template-columns: 1fr; }
  .faces { grid-template-columns: repeat(5, minmax(150px, 1fr)); overflow-x: auto; padding-bottom: 6px; scrollbar-width: none; }
  .ft-in { grid-template-columns: 1fr; }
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
  h1 { font-size: clamp(2.7rem, 13.5vw, 3.6rem); }
  .btn { height: 52px; padding: 0 24px; flex: 1 1 auto; }
  .facts { grid-template-columns: 1fr 1fr; row-gap: 16px; }
  .facts div:nth-child(odd) { padding-left: 0; border-left: 0; }
  .readout { margin-top: 26px; grid-template-columns: auto auto 1fr; }
  .readout .what { display: none; }
  .readout .dots { justify-self: end; }
  .trio { grid-template-columns: 1fr; max-width: 340px; margin: 0 auto; gap: 44px; }
  .trio figure:nth-child(2) { transform: none; }
  #rooms { padding-bottom: 72px; }
  .boards { grid-template-columns: 1fr; }
  .homes { grid-template-columns: 1fr 1fr; }
  .spec div { grid-template-columns: 96px 1fr; }
  .steps-card { padding: 22px; }
  .ft-links { grid-template-columns: 1fr 1fr; }
  .rec { padding: 14px; gap: 12px; }
}
@media (prefers-reduced-motion: reduce) {
  .hp { transition: none; }
  .btn, .more span, .rec, .face, .page, .hd { transition: none; }
}
</style>
