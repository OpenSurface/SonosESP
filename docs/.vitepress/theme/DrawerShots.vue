<script setup lang="ts">
import AuraFrame from './AuraFrame.vue'

/* The three drawers, for the guide pages: Rooms, Queue and Sleep timer, each
   cropped to the drawer itself (the right-hand part of the screen). A drawer
   opens over a dimmed player, so the whole 800x480 capture is mostly dark;
   the crop shows the part that matters. Same frames as on the home page. */
const shots = [
  { name: 'Rooms', src: '/aura/rooms.webp',
    alt: 'The Rooms drawer: the room this panel controls with its volume, and Find my other speakers' },
  { name: 'Queue', src: '/aura/queue.webp',
    alt: 'The Queue drawer: the tracks with their lengths, the current one highlighted' },
  { name: 'Sleep timer', src: '/aura/sleep-timer.webp', short: true,
    alt: 'The Sleep timer drawer with presets from 15 to 90 minutes' },
]
</script>

<template>
  <div class="drawer-shots">
    <figure v-for="s in shots" :key="s.src">
      <AuraFrame :crop="s.short ? 'drawer-short' : 'drawer'" :spill="false" :shots="[{ src: s.src, alt: s.alt }]" />
      <figcaption>{{ s.name }}</figcaption>
    </figure>
  </div>
</template>

<style scoped>
/* The frames read their glow from --acc and --tone. These captures have a
   black and white cover, so the light is neutral. */
.drawer-shots {
  --acc: #eee6de; --tone: #8c8780; --tone2: #55524d;
  display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: clamp(12px, 2.4vw, 24px);
  max-width: 760px; margin: 34px auto 38px; align-items: start;
}
.drawer-shots figure { margin: 0; }
.drawer-shots :deep(img) { border-radius: 0; box-shadow: none; max-height: none; aspect-ratio: auto; }
.drawer-shots figcaption {
  margin-top: 12px; text-align: center; font-size: 13.5px; font-weight: 600; line-height: 1.4; color: var(--au-ink2);
}
/* Phones: one drawer per line, wide enough to read. */
@media (max-width: 600px) {
  .drawer-shots { grid-template-columns: minmax(0, 320px); justify-content: center; gap: 26px; }
}
</style>
