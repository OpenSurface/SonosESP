<script setup lang="ts">
import { computed } from 'vue'
import DefaultTheme from 'vitepress/theme'
import { useData, withBase } from 'vitepress'
import SiteFooter from './SiteFooter.vue'
import CupIcon from './CupIcon.vue'

/* The default layout, plus what every page shares:
   - the Support and Install capsules in the bar, and again in the phone menu
     (nav.css styles both);
   - a section label above each guide page's title, taken from the sidebar;
   - the 404 page;
   - the site footer. VitePress's own footer is not used: it is hidden on
     pages with a sidebar, which is every guide page. */
const { Layout } = DefaultTheme
const { page, theme } = useData()

const KOFI = 'https://ko-fi.com/pizzapasta'

/* "Getting started", "Using it" or "Help": the sidebar group the page is in. */
const section = computed(() => {
  const here = '/' + page.value.relativePath.replace(/\.md$/, '')
  const groups = (theme.value.sidebar ?? []) as { text: string; items: { link: string }[] }[]
  return groups.find((g) => g.items?.some((i) => i.link === here))?.text ?? ''
})
</script>

<template>
  <Layout>
    <!-- Each capsule sits in its own box: VitePress measures the bar's children
         to decide when links fold into the "more" menu, and it counts a box's
         padding but not a margin. nav.css orders them among the bar's own parts. -->
    <template #nav-bar-content-after>
      <div class="nav-slot nav-slot-support">
        <a class="nav-support" :href="KOFI" target="_blank" rel="noopener" aria-label="Support SonosESP on Ko-fi">
          <CupIcon /><span>Support</span>
        </a>
      </div>
      <div class="nav-slot nav-slot-cta">
        <a class="nav-cta" :href="withBase('/guide/install')">Install</a>
      </div>
    </template>
    <template #nav-screen-content-after>
      <div class="screen-cta">
        <a class="nav-cta" :href="withBase('/guide/install')">Install</a>
        <a class="nav-support" :href="KOFI" target="_blank" rel="noopener">
          <CupIcon /><span>Buy me a coffee</span>
        </a>
      </div>
      <p class="screen-note">SonosESP is free. If you use it, you can support its development on Ko-fi.</p>
    </template>
    <template #doc-before>
      <p v-if="section" class="doc-section">{{ section }}</p>
    </template>
    <template #not-found>
      <div class="nf">
        <div class="nf-screen" aria-hidden="true"><span>4<i>:</i>04</span></div>
        <h1>Page not found</h1>
        <p>This address does not match a page on the site.</p>
        <div class="nf-actions">
          <a class="au-btn acc" :href="withBase('/')">Home</a>
          <a class="au-btn" :href="withBase('/guide/features')">Documentation</a>
          <a class="au-btn" :href="withBase('/guide/install')">Install</a>
        </div>
      </div>
    </template>
    <template #layout-bottom>
      <SiteFooter />
    </template>
  </Layout>
</template>
