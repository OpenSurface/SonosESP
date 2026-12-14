<script setup lang="ts">
import DefaultTheme from 'vitepress/theme'
import { withBase } from 'vitepress'
import SiteFooter from './SiteFooter.vue'

/* The default layout with two additions that every page shares: the Install
   capsule at the end of the bar (the "Install" nav item itself is hidden in
   the bar by custom.css and kept in the phone menu), and the site footer.
   VitePress's own footer is not used: it is hidden on pages with a sidebar,
   which is every guide page. */
const { Layout } = DefaultTheme
</script>

<template>
  <Layout>
    <template #nav-bar-content-after>
      <a class="nav-cta" :href="withBase('/guide/install')">Install</a>
    </template>
    <template #layout-bottom>
      <SiteFooter />
    </template>
  </Layout>
</template>
