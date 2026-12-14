<script setup lang="ts">
import { withBase } from 'vitepress'
import { useLayout } from 'vitepress/theme'
import CupIcon from './CupIcon.vue'

/* On guide pages the sidebar is fixed down the left edge, so the footer
   starts where the content does. */
const { hasSidebar } = useLayout()
</script>

<template>
  <footer class="site-ft" :class="{ 'has-sidebar': hasSidebar }">
    <div class="site-ft-in">
      <div class="site-ft-top">
        <div class="site-ft-brand">
          <a class="site-ft-logo" :href="withBase('/')">
            <img :src="withBase('/logo.svg')" alt="" width="32" height="32" />
            <span>Sonos<span class="site-esp">ESP</span></span>
          </a>
          <p>A touchscreen controller for Sonos, on the ESP32-P4. Free and open source.</p>
        </div>
        <div class="site-ft-support">
          <p>SonosESP is free. If you use it, you can support its development on Ko-fi.</p>
          <a class="au-btn" href="https://ko-fi.com/pizzapasta" target="_blank" rel="noopener">
            <CupIcon /><span>Buy me a coffee</span>
          </a>
        </div>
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
          <a href="https://ko-fi.com/pizzapasta" target="_blank" rel="noopener">Ko-fi</a>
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
