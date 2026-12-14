<script setup lang="ts">
import { withBase } from 'vitepress'

/* One capture, or a stack of them that cross-fades, in the panel's bezel.

   Two bodies share the same screen:
   - the default is the frame used down the page: a bezel with the capture's
     light spilling past it, the way a lit screen colours the wall behind;
   - `slab` is the hero's device: a flat-glass slab at a slight tilt with a
     CSS edge. It untilts and centres on phones.

   Everything that glows reads --acc and --tone from the page (custom.css), so
   a frame is lit by whatever capture the page is currently following. */

export type Shot = { src: string; alt: string }

withDefaults(defineProps<{
  shots: Shot[]
  index?: number
  slab?: boolean
  /* 'drawer' shows only the right-hand 45% of the screen, where a drawer
     opens, at 3:4. */
  crop?: 'full' | 'drawer'
  eager?: boolean
  spill?: boolean
}>(), { index: 0, slab: false, crop: 'full', eager: false, spill: true })
</script>

<template>
  <div class="af" :class="{ slab, drawer: crop === 'drawer' }">
    <div v-if="spill" class="af-spill" aria-hidden="true">
      <img v-for="(s, i) in shots" :key="s.src" :class="{ on: i === index }"
           :src="withBase(s.src)" alt="" width="800" height="480"
           :loading="eager || i === index ? 'eager' : 'lazy'" decoding="async" />
    </div>
    <div class="af-body">
      <span v-if="slab" class="af-cam" aria-hidden="true"></span>
      <div class="af-screen">
        <img v-for="(s, i) in shots" :key="s.src" :class="{ on: i === index }"
             :src="withBase(s.src)" :alt="i === index ? s.alt : ''"
             :aria-hidden="i === index ? undefined : 'true'"
             width="800" height="480"
             :loading="eager || i === index ? 'eager' : 'lazy'"
             :fetchpriority="eager && i === 0 ? 'high' : undefined" decoding="async" />
        <span class="af-glass" aria-hidden="true"></span>
      </div>
    </div>
  </div>
</template>

<style scoped>
.af { position: relative; isolation: isolate; }

/* The spill: the capture itself, blurred and saturated, past the bezel. */
.af-spill { position: absolute; inset: -7% -5%; z-index: -1; pointer-events: none; }
.af-spill img {
  position: absolute; inset: 0; width: 100%; height: 100%; object-fit: cover;
  filter: blur(56px) saturate(2) brightness(1.15); opacity: 0;
  transition: opacity 1.2s ease;
}
.af-spill img.on { opacity: .62; }
/* And the accent itself, so a black and white cover still lights the wall. */
.af::before {
  content: ''; position: absolute; z-index: -2; inset: -14% -9%; pointer-events: none;
  background:
    radial-gradient(46% 56% at 28% 52%, color-mix(in oklab, var(--tone) 46%, transparent), transparent 72%),
    radial-gradient(44% 54% at 76% 46%, color-mix(in oklab, var(--acc) 20%, transparent), transparent 72%);
  filter: blur(40px);
}

.af-body {
  position: relative; padding: clamp(6px, 1.5%, 13px); border-radius: clamp(14px, 3.4%, 28px);
  background: linear-gradient(160deg, #2a2a2d, #0d0d0e 40%, #060606);
  box-shadow:
    inset 0 0 0 1px rgba(255, 255, 255, .08),
    inset 0 1px 0 rgba(255, 255, 255, .12),
    0 0 0 1px rgba(0, 0, 0, .8),
    0 44px 90px -34px rgba(0, 0, 0, .9),
    0 18px 36px -22px rgba(0, 0, 0, .7);
}
/* The rim catches the light from behind. */
.af-body::before {
  content: ''; position: absolute; inset: 0; border-radius: inherit; padding: 1px;
  background: linear-gradient(150deg, rgba(255, 255, 255, .26), rgba(255, 255, 255, .02) 30%,
    transparent 62%, color-mix(in oklab, var(--acc) 46%, transparent));
  -webkit-mask: linear-gradient(#000 0 0) content-box, linear-gradient(#000 0 0);
  -webkit-mask-composite: xor; mask-composite: exclude;
  pointer-events: none;
}
.af-screen {
  position: relative; aspect-ratio: 5 / 3; overflow: hidden; background: #000;
  border-radius: clamp(8px, 2.2%, 16px);
  box-shadow: 0 0 0 1px #000;
}
.af-screen img {
  position: absolute; inset: 0; width: 100%; height: 100%; display: block;
  opacity: 0; z-index: 1; transition: opacity .01s linear .8s;
}
/* The incoming screen fades in OVER the outgoing one, which only drops away
   once it is covered: no dip through black between captures. */
.af-screen img.on { opacity: 1; z-index: 2; transition: opacity .8s ease; }
.af-glass {
  position: absolute; inset: 0; z-index: 3; pointer-events: none;
  background: linear-gradient(114deg, rgba(255, 255, 255, .06) 0%, rgba(255, 255, 255, .015) 30%, transparent 31%);
}

/* ── drawer crop ── */
.af.drawer .af-screen { aspect-ratio: 3 / 4; }
.af.drawer .af-screen img { object-fit: cover; object-position: 100% 0; }
.af.drawer .af-body { padding: 8px; border-radius: 24px; }
.af.drawer .af-screen { border-radius: 16px; }
.af.drawer .af-glass { display: none; }

/* ── the hero slab ── */
.af.slab { perspective: 2200px; }
.af.slab .af-body {
  padding: 3%; padding-left: 3.6%; border-radius: clamp(16px, 2.6vw, 30px);
  background: linear-gradient(155deg, #232326 0%, #0e0e0f 46%, #060606 100%);
  box-shadow:
    inset 0 0 0 1px rgba(255, 255, 255, .07),
    inset 0 1px 0 rgba(255, 255, 255, .16),
    5px 5px 0 -1px #070707,
    9px 10px 0 -2px #040404,
    13px 15px 0 -4px #020202,
    44px 64px 90px -24px rgba(0, 0, 0, .9),
    0 0 130px -10px color-mix(in srgb, var(--tone) 34%, transparent);
  transform: rotateY(-16deg) rotateX(7deg) rotateZ(1.1deg);
  transform-origin: 40% 50%;
}
.af.slab .af-screen { border-radius: clamp(4px, .6vw, 8px); }
.af.slab .af-spill { inset: -4% -2% -8% 4%; transform: rotate(1deg); }
.af.slab .af-spill img.on { opacity: .5; }
.af-cam {
  position: absolute; left: 1.8%; top: 50%; width: 5px; height: 5px; margin-top: -2.5px;
  border-radius: 50%; background: radial-gradient(circle at 35% 35%, #2c3440, #050608 70%);
  box-shadow: 0 0 0 1px rgba(255, 255, 255, .05); transform: translateX(-50%);
}
@media (max-width: 1080px) {
  .af.slab .af-body { transform: rotateY(-11deg) rotateX(6deg) rotateZ(.8deg); }
}
@media (max-width: 720px) {
  /* Phones: flat and centred. A tilt this narrow only costs pixels. */
  .af.slab { perspective: none; }
  .af.slab .af-body {
    transform: none; padding: 2.6%; border-radius: 16px;
    box-shadow:
      inset 0 0 0 1px rgba(255, 255, 255, .07),
      inset 0 1px 0 rgba(255, 255, 255, .16),
      0 30px 60px -24px rgba(0, 0, 0, .9),
      0 0 90px -10px color-mix(in srgb, var(--tone) 34%, transparent);
  }
  .af.slab .af-spill { inset: -8% -4%; transform: none; }
  .af-cam { display: none; }
  .af-spill img { filter: blur(34px) saturate(2) brightness(1.15); }
}
@media (prefers-reduced-motion: reduce) {
  .af-spill img, .af-screen img, .af-screen img.on { transition: none; }
}
</style>
