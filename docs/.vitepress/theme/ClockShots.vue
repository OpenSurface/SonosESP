<script setup lang="ts">
import AuraFrame from './AuraFrame.vue'

/* Clock captures for the guide pages, two to a line (one on a phone), each
   captioned. Same frames as DrawerShots and the home page.
   - set="faces": the six faces, in the order the panel lists them.
   - set="aura":  one face, four ways: what its switches change.
   `acc` and `tone` light each frame from behind: the accent the panel painted
   in that capture (the cover's terracotta, lifted for the page as on the home
   page; the Almanac's amber cover; Tuner's own gold; the night face's dim red). */
type Item = { name: string; src: string; alt: string; acc: string; tone: string }
const CLAY = { acc: '#C48C7B', tone: '#8A5446' }
const EMBER = { acc: '#CE7A2A', tone: '#9A4E14' }
const GOLD = { acc: '#F6B35A', tone: '#B87A20' }
const NIGHT = { acc: '#B85A46', tone: '#6E2A1E' }

const SETS: Record<'faces' | 'aura', Item[]> = {
  faces: [
    { name: 'Aura', src: '/aura/clock-aura.webp', ...CLAY,
      alt: 'The Aura clock face: a heavy hour and a light minute, the date, the weather and the playing track at the bottom' },
    { name: 'Sleeve', src: '/aura/clock-sleeve.webp', ...CLAY,
      alt: 'The Sleeve clock face: the album cover fills the left half, the time, the date and the weather beside it' },
    { name: 'Almanac', src: '/aura/clock-almanac.webp', ...EMBER,
      alt: 'The Almanac clock face: the time under a sun arc for the day, the forecast placed along it, the playing track at the bottom' },
    { name: 'Tuner', src: '/aura/clock-tuner.webp', ...GOLD,
      alt: 'The Tuner clock face: the time in gold, a day band and a track band with needles, the weather and a small player' },
    { name: 'Orbit', src: '/aura/clock-orbit.webp', ...CLAY,
      alt: "The Orbit clock face: clock hands inside a ring that shows the track's progress, with the date, the weather and the track beside it" },
    { name: 'Hairline', src: '/aura/clock-hairline.webp', ...CLAY,
      alt: 'The Hairline clock face: the date and the weather above a light time, one thin line under it, and the playing track' },
  ],
  aura: [
    { name: 'The default switches', src: '/aura/clock-aura.webp', ...CLAY,
      alt: 'The Aura face with its default switches: the time, the date, the weather and the playing track with its controls' },
    { name: 'Now playing and Weather off', src: '/aura/clock-aura-minimal.webp', ...CLAY,
      alt: 'The Aura face with Now playing and Weather off: only the time and the date, centred' },
    { name: 'Low light at night', src: '/aura/clock-aura-night.webp', ...NIGHT,
      alt: 'The Aura face at night with Low light at night on: the time and the date in dim red on black' },
    { name: 'Photo background on', src: '/aura/clock-aura-photo.webp', ...CLAY,
      alt: "The Aura face with Photo background on: the same clock over Bing's photo of a river under a dusk sky" },
  ],
}

const props = withDefaults(defineProps<{ set?: 'faces' | 'aura' }>(), { set: 'faces' })
const items = SETS[props.set]
</script>

<template>
  <div class="clock-shots">
    <figure v-for="s in items" :key="s.src" :style="{ '--acc': s.acc, '--tone': s.tone }">
      <AuraFrame :spill="false" :shots="[{ src: s.src, alt: s.alt }]" />
      <figcaption>{{ s.name }}</figcaption>
    </figure>
  </div>
</template>

<style scoped>
.clock-shots {
  display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: clamp(18px, 3vw, 30px) clamp(14px, 2.6vw, 26px);
  max-width: 760px; margin: 34px auto 38px; align-items: start;
}
.clock-shots figure { margin: 0; }
.clock-shots :deep(img) { border-radius: 0; box-shadow: none; max-height: none; aspect-ratio: auto; }
.clock-shots figcaption {
  margin-top: 12px; text-align: center; font-size: 13.5px; font-weight: 600; line-height: 1.4; color: var(--au-ink2);
}
/* Phones: one capture per line, wide enough to read. */
@media (max-width: 639px) {
  .clock-shots { grid-template-columns: minmax(0, 1fr); gap: 24px; }
}
</style>
