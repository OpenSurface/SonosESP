<script setup lang="ts">
/* The Ko-fi button, in Ko-fi's own look: their blue, their cup with the red
   heart, white bold text. It is the same on every page and does not follow
   the page accent.

   The cup is the Simple Icons "kofi" glyph (CC0), split into its three parts
   so each can take its own colour: the cup, the hole in the handle, the heart.
   Nothing is loaded from ko-fi.com.

   White on Ko-fi's blue is 2.6:1, under the 4.5:1 that text normally needs.
   That is Ko-fi's own button and it is kept as it is on purpose; the label is
   bold with a faint shadow under it, and the cup carries the meaning without
   it. */
withDefaults(defineProps<{
  label?: string
  /* sm: the site bar (36 px). md: footer. lg: home page and the phone menu. */
  size?: 'sm' | 'md' | 'lg'
}>(), { label: 'Support me on Ko-fi', size: 'md' })
</script>

<template>
  <a class="kofi" :class="'kofi-' + size" href="https://ko-fi.com/pizzapasta" target="_blank" rel="noopener">
    <svg class="kofi-cup" viewBox="0 0 24 24" aria-hidden="true">
      <path fill="#fff" d="M11.351 2.715c-2.7 0-4.986.025-6.83.26C2.078 3.285 0 5.154 0 8.61c0 3.506.182 6.13 1.585 8.493c1.584 2.701 4.233 4.182 7.662 4.182h.83c4.209 0 6.494-2.234 7.637-4a9.5 9.5 0 0 0 1.091-2.338C21.792 14.688 24 12.22 24 9.208v-.415c0-3.247-2.13-5.507-5.792-5.87c-1.558-.156-2.65-.208-6.857-.208z" />
      <path class="kofi-hole" d="M17.898 6.949c-.416 0-.65.234-.65.546v2.935c0 .311.234.545.65.545c1.324 0 2.051-.754 2.051-2s-.727-2.026-2.052-2.026z" />
      <path fill="#ff5e5b" d="M7.508 7.131c-1.818 0-3.013 1.48-3.013 3.142c0 1.533.858 2.857 1.949 3.897c.727.701 1.87 1.429 2.649 1.896a1.47 1.47 0 0 0 1.507 0c.78-.467 1.922-1.195 2.623-1.896c1.117-1.039 1.974-2.364 1.974-3.897c0-1.662-1.247-3.142-3.039-3.142c-1.065 0-1.792.545-2.338 1.298c-.493-.753-1.246-1.298-2.312-1.298z" />
    </svg>
    <span class="kofi-t">{{ label }}</span>
  </a>
</template>

<style>
.kofi {
  --kofi: #29abe0;
  display: inline-flex; align-items: center; justify-content: center; flex: none; gap: 9px;
  height: 44px; padding: 0 20px 0 16px; border-radius: 999px;
  background: var(--kofi); color: #fff !important;
  font-family: var(--au-sans); font-size: 15px; font-weight: 700; line-height: 1; letter-spacing: 0;
  white-space: nowrap; text-decoration: none !important; text-shadow: 0 1px 1px rgba(0, 40, 60, .28);
  transition: background-color .16s ease, box-shadow .16s ease, transform .16s ease;
}
.kofi:hover { --kofi: #1f9bcf; transform: translateY(-1px); box-shadow: 0 6px 18px -6px rgba(41, 171, 224, .7); }
.kofi:active { transform: scale(.98); box-shadow: none; }
.kofi:focus-visible { outline: 2px solid #29abe0; outline-offset: 3px; border-radius: 999px; }
.kofi-cup { flex: none; width: 24px; height: 24px; }
.kofi-hole { fill: var(--kofi); transition: fill .16s ease; }

.kofi-sm { height: 36px; padding: 0 14px 0 11px; gap: 7px; font-size: 13.5px; }
.kofi-sm .kofi-cup { width: 20px; height: 20px; }
.kofi-lg { height: 52px; padding: 0 26px 0 20px; gap: 11px; font-size: 16px; }
.kofi-lg .kofi-cup { width: 28px; height: 28px; }

/* The cup alone, on the same blue. The label stays for screen readers. */
.kofi.kofi-icon { width: 36px; padding: 0; }
.kofi.kofi-icon .kofi-t {
  position: absolute; width: 1px; height: 1px; overflow: hidden; clip-path: inset(50%); white-space: nowrap;
}
@media (prefers-reduced-motion: reduce) {
  .kofi, .kofi-hole { transition: none; }
  .kofi:hover, .kofi:active { transform: none; }
}
</style>
