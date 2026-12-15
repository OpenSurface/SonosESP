<script setup lang="ts">
import { withBase } from 'vitepress'
import KofiButton from './KofiButton.vue'

/* The same full-width footer on every page. `kofi` is off on the home page,
   whose Support section, right above the footer, already has the button. */
withDefaults(defineProps<{ kofi?: boolean }>(), { kofi: true })
</script>

<template>
  <footer class="site-ft">
    <div class="site-ft-in">
      <div class="site-ft-top">
        <div class="site-ft-brand">
          <a class="site-ft-logo" :href="withBase('/')">
            <svg viewBox="4 4 56 56" width="30" height="30" aria-hidden="true">
              <rect x="7.5" y="15.5" width="49" height="33" rx="8" fill="none" stroke="currentColor" stroke-width="5"/>
              <rect x="14" y="22" width="20" height="20" rx="4" fill="#FFAE73"/>
              <rect x="38" y="26" width="13" height="4.5" rx="2.25" fill="currentColor"/>
              <rect x="38" y="33.5" width="8.5" height="4.5" rx="2.25" fill="currentColor" opacity=".5"/>
            </svg>
            <span>Sonos<span class="site-esp">ESP</span></span>
          </a>
          <p>A touchscreen controller for Sonos, on the ESP32-P4. Free and open source.</p>
        </div>
        <KofiButton v-if="kofi" />
      </div>
      <nav class="site-ft-links" aria-label="Footer">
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
          <a :href="withBase('/MULTI_SCREEN_SUPPORT')">7-inch screens</a>
          <a href="https://github.com/OpenSurface/SonosESP/blob/main/PRIVACY.md" target="_blank" rel="noopener">Privacy</a>
        </div>
        <div>
          <p>Project</p>
          <a href="https://github.com/OpenSurface/SonosESP" target="_blank" rel="noopener">GitHub</a>
          <a href="https://github.com/OpenSurface/SonosESP/releases" target="_blank" rel="noopener">Releases</a>
          <a href="https://github.com/OpenSurface/SonosESP/issues" target="_blank" rel="noopener">Issues</a>
        </div>
      </nav>
      <div class="site-ft-base">
        <p>
          <a href="https://github.com/OpenSurface/SonosESP/blob/main/LICENSE" target="_blank" rel="noopener">GPL-3.0</a>
          licensed.
        </p>
        <p>An independent project, not affiliated with or endorsed by Sonos, Inc.</p>
      </div>
    </div>
  </footer>
</template>
