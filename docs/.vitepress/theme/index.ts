import DefaultTheme from 'vitepress/theme'
// Montserrat is the firmware's own typeface (the panel's fonts are built from
// it), so the site sets in it too. Bundled from @fontsource, not a font CDN.
import '@fontsource/montserrat/400.css'
import '@fontsource/montserrat/500.css'
import '@fontsource/montserrat/600.css'
import '@fontsource/montserrat/700.css'
// AFTER the default theme on purpose: these are overrides, and :root vs .dark
// is a specificity tie that source order decides. Imported first, every token
// below would lose to VitePress's own palette.
import './custom.css'
// The top bar and the phone menu, on their own.
import './nav.css'
import type { Theme } from 'vitepress'
import InstallPanel from './InstallPanel.vue'
import HomePage from './HomePage.vue'
import StatsPanel from './StatsPanel.vue'
import Layout from './Layout.vue'
import DrawerShots from './DrawerShots.vue'
import ClockShots from './ClockShots.vue'
import Changelog from './Changelog.vue'

export default {
  extends: DefaultTheme,
  Layout,
  enhanceApp({ app }) {
    app.component('InstallPanel', InstallPanel)
    app.component('HomePage', HomePage)
    app.component('StatsPanel', StatsPanel)
    app.component('DrawerShots', DrawerShots)
    app.component('ClockShots', ClockShots)
    app.component('Changelog', Changelog)
  }
} satisfies Theme
