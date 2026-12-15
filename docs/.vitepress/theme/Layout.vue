<script setup lang="ts">
import DefaultTheme from 'vitepress/theme'
import { computed } from 'vue'
import { withBase, useData } from 'vitepress'
import SiteFooter from './SiteFooter.vue'
import KofiButton from './KofiButton.vue'

/* The default layout, plus what every page shares:
   - the Ko-fi and Install buttons in the bar, and again in the phone menu
     (nav.css places them);
   - the 404 page;
   - the site footer. VitePress's own footer is not used: it is hidden on
     pages with a sidebar, which is every guide page. */
const { Layout } = DefaultTheme
const { page, frontmatter } = useData()
const onHome = computed(() => frontmatter.value.pageClass === 'home-page')
/* On the install page the Install button is the current page, not a call. */
const onInstall = computed(() => page.value.relativePath === 'guide/install.md')
</script>

<template>
  <Layout>
    <!-- Each button sits in its own box; nav.css orders them among the bar's
         own parts. -->
    <template #nav-bar-content-after>
      <div class="nav-slot nav-slot-support">
        <KofiButton class="nav-kofi" size="sm" label="Ko-fi" />
      </div>
      <div class="nav-slot nav-slot-cta">
        <a class="nav-cta" :href="withBase('/guide/install')" :aria-current="onInstall ? 'page' : undefined">Install</a>
      </div>
    </template>
    <template #nav-screen-content-after>
      <div class="screen-cta">
        <a class="nav-cta" :href="withBase('/guide/install')" :aria-current="onInstall ? 'page' : undefined">Install</a>
        <KofiButton size="lg" />
      </div>
    </template>
    <template #not-found>
      <div class="nf">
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
      <SiteFooter :kofi="!onHome" />
    </template>
  </Layout>
</template>
