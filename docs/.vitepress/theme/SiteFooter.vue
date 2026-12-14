<script setup lang="ts">
import { withBase } from 'vitepress'
</script>

<template>
  <footer class="site-ft">
    <div class="site-ft-in">
      <div class="site-ft-brand">
        <a class="site-ft-logo" :href="withBase('/')">
          <img :src="withBase('/logo.svg')" alt="" width="30" height="30" />
          <span>Sonos<span class="site-esp">ESP</span></span>
        </a>
        <p>
          Free and open source, GPL-3.0 licensed. An independent project, not
          affiliated with or endorsed by Sonos, Inc.
        </p>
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
          <a href="https://github.com/OpenSurface/SonosESP/blob/main/LICENSE" target="_blank" rel="noopener">License</a>
          <a href="https://ko-fi.com/pizzapasta" target="_blank" rel="noopener">Ko-fi</a>
        </div>
      </nav>
    </div>
  </footer>
</template>
