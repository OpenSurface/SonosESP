/* The "What's new" page (docs/changelog.md) is drawn from this list by
   Changelog.vue. Newest first.

   Adding a release: copy an entry, set `version` and `date` (YYYY-MM-DD, the
   day the GitHub release was published), write one headline, then one item
   per change a person using the panel would notice.

   The entry with `version: null` is work that is merged or in testing but not
   released yet. When it ships, give it the version and date, and start a new
   `version: null` entry only when there is something to put in it. With no
   such entry the page simply starts at the latest release.

   Write for someone holding the panel, not for someone reading the code: say
   what they see, where the setting is, and what to do. Internal work that
   nobody can see does not belong here; the GitHub release has it. */

export type ChangeTag = 'new' | 'better' | 'fix'

export interface Change {
  tag: ChangeTag
  /** A few words in bold that name the change. */
  lead: string
  /** One or two plain sentences. */
  text: string
}

export interface Release {
  /** '2.6.1', or null for work that is not released yet. */
  version: string | null
  /** YYYY-MM-DD. Empty for the unreleased entry. */
  date: string
  title: string
  /** Optional line under the list, for something that is not a change. */
  note?: string
  items: Change[]
}

export const RELEASES: Release[] = [
  {
    version: null,
    date: '',
    title: 'Pinned favourites, queue buttons, and a clock that finds its own time zone',
    note: 'These changes are being tested on real panels. They reach the Nightly channel first, then Stable.',
    items: [
      { tag: 'new', lead: 'Pinned favourites.', text: 'Star up to six favourites in Library → Favorites. They sit at the top of the Library and, on Aura with nothing loaded, on the player itself. One tap plays.' },
      { tag: 'new', lead: 'Add to queue and Play next.', text: 'Playlist, album and track rows in the Library have two small buttons, so you can build the queue without stopping the music.' },
      { tag: 'new', lead: 'A volume slider for each room.', text: 'When your room is in a group, the Aura Rooms drawer has a slider per room under the group volume.' },
      { tag: 'new', lead: 'Swipe the cover to skip.', text: 'Left for the next track, right for the previous one.' },
      { tag: 'new', lead: 'Tidy song titles.', text: 'Tags such as "- Remastered 2011" or "(Mono)" at the end of a title are hidden. On by default, with a switch in Settings → Appearance.' },
      { tag: 'new', lead: 'Automatic time zone.', text: 'Settings → Clock → Time zone has an Automatic row that takes the zone from the weather lookup. A panel that never picked a zone moves from UTC to local time.' },
      { tag: 'new', lead: 'Install updates automatically.', text: 'Off by default. When on, a Stable release that is at least three days old installs between 03:00 and 05:00 while nothing is playing.' },
      { tag: 'new', lead: 'A guided first run.', text: 'A fresh panel shows a Set up Wi-Fi button, then looks for your speakers by itself and opens Rooms.' },
      { tag: 'better', lead: 'Accented letters.', text: 'Polish, Czech, Hungarian, Turkish and Romanian letters in titles and artists show as letters instead of empty boxes.' },
      { tag: 'better', lead: 'Mute follows the speaker.', text: 'Mute a room in the Sonos app and the panel icon follows, so the next tap on the panel does what it shows.' },
      { tag: 'better', lead: 'Every room after a normal start.', text: 'The panel learns the whole household from the speaker it remembers, without "Find my other speakers".' },
      { tag: 'better', lead: 'A faster first start.', text: 'A panel with no Wi-Fi saved no longer waits about 20 seconds for a network that cannot be there.' },
      { tag: 'fix', lead: 'Cover art.', text: 'A cover skipped while Wi-Fi was down is fetched when Wi-Fi returns, and JPEG covers that carry comment blocks keep their picture data whole.' },
      { tag: 'fix', lead: 'A bad update rolls back.', text: 'An update that cannot start the display or touch now restarts into the previous version, and Recent restarts says "Update rolled back". Before, the panel stayed dark until it was unplugged.' },
    ],
  },
  {
    version: '2.6.1',
    date: '2026-12-17',
    title: 'One Show the clock setting, and the TV no longer pulls up the player',
    items: [
      { tag: 'better', lead: 'Show the clock is one row.', text: 'Never, When music stops, or Always, in Settings → Clock. Your old setting moves over by itself.' },
      { tag: 'fix', lead: 'TV audio and line-in are not music.', text: 'A soundbar on its TV input no longer keeps the clock away all evening or opens an empty player.' },
      { tag: 'fix', lead: 'Always means always.', text: 'The clock now comes during an album. Before, every new song restarted the wait.' },
      { tag: 'fix', lead: 'Night hours.', text: 'Music never brings the player back by itself at night, so a phone or an alarm does not light up a dark bedroom.' },
    ],
  },
  {
    version: '2.6.0',
    date: '2026-12-16',
    title: 'Six new clock faces, and a boot screen that waits for your speaker',
    items: [
      { tag: 'new', lead: 'Six clock faces.', text: 'Aura, Sleeve, Almanac, Tuner, Orbit and Hairline. Each has its own switches for Now playing, Weather, Photo background and Low light at night.' },
      { tag: 'new', lead: 'When music starts.', text: 'Choose whether the clock stays or the player comes back.' },
      { tag: 'better', lead: 'The boot screen waits.', text: 'If Wi-Fi is slow to join, it stays up with "Connecting…" and "Searching…" until your saved speaker is found, then goes straight to the player.' },
      { tag: 'better', lead: 'The clock only covers the player.', text: 'It no longer opens over Settings, the Library or an open drawer, so you do not lose a half-typed password.' },
      { tag: 'better', lead: 'Smaller firmware.', text: 'About 200 KB smaller on the 4-inch and 300 KB on the 7-inch.' },
      { tag: 'fix', lead: 'Wi-Fi setup on mesh routers.', text: 'On Orbi, Deco and Eero the panel retries and waits up to 45 seconds instead of saying "Timed out".' },
    ],
  },
  {
    version: '2.5.2',
    date: '2026-12-16',
    title: 'The 7-inch no longer restarts on Rooms → Search',
    items: [
      { tag: 'fix', lead: 'Speaker search on the 7-inch.', text: 'Rooms → Search restarted the panel every time. It now runs to the end.' },
    ],
  },
  {
    version: '2.5.1',
    date: '2026-12-16',
    title: 'Settings pages are back on the 7-inch',
    items: [
      { tag: 'fix', lead: 'Blank settings pages on the 7-inch.', text: 'Every settings page showed its title and nothing else, so Wi-Fi could not be set up.' },
    ],
  },
  {
    version: '2.5.0',
    date: '2026-12-15',
    title: 'Aura: a new look for every screen',
    note: 'From 2.5.0, SonosESP is licensed under GPL-3.0. Earlier releases stay under MIT.',
    items: [
      { tag: 'new', lead: 'Aura.', text: 'Every screen is redrawn. The colour comes from the album cover and follows it from track to track.' },
      { tag: 'new', lead: 'Lyrics that scroll.', text: 'Synced lyrics run as a reel that slides from line to line.' },
      { tag: 'new', lead: 'Rooms and grouping in one drawer.', text: 'Tap the room name: every room, grouped speakers under their group, + to add a room.' },
      { tag: 'new', lead: 'Queue and sleep timer drawers.', text: 'The queue slides in from the side with Shuffle and Clear. The sleep timer offers 15 to 90 minutes.' },
      { tag: 'new', lead: 'The Library.', text: 'It replaces Sources: Favorites, Sonos Playlists, Internet Radio, Music Library, Music Shares and Line-In.' },
      { tag: 'new', lead: 'An update popup.', text: 'When a new version is out, a small popup says so.' },
      { tag: 'better', lead: 'Settings in six sections.', text: 'Appearance, Screen, Clock, Speakers, Network and System.' },
      { tag: 'fix', lead: 'Album art.', text: 'Covers that failed to load no longer show a pink square, and covers that used to answer "not found" load again.' },
      { tag: 'fix', lead: 'Playlists on a group.', text: 'A playlist started on a grouped speaker now plays on the whole group.' },
    ],
  },
  {
    version: '2.4.1',
    date: '2026-12-11',
    title: 'No more blue flashes, and fewer Wi-Fi restarts',
    items: [
      { tag: 'fix', lead: 'No more blue flashes.', text: 'The screen no longer flashes blue when settings are saved, when the panel restarts, or while an update is written.' },
      { tag: 'fix', lead: 'Fewer Wi-Fi restarts.', text: 'A fault in the Wi-Fi chip driver used to restart the panel. It now drops one packet and carries on.' },
      { tag: 'better', lead: 'Bonded Subs are hidden.', text: 'Sub, Sub Mini and surround speakers no longer appear as separate speakers.' },
      { tag: 'better', lead: 'Safer updates.', text: 'The download is checked against the fingerprint GitHub publishes, and an image built for the wrong board is refused.' },
      { tag: 'new', lead: 'A build for 7-inch V3 boards.', text: 'The installer asks which board you have, by the sticker on it.' },
    ],
  },
  {
    version: '2.4.0',
    date: '2026-12-10',
    title: 'A faster 4-inch screen, and memory handed back',
    items: [
      { tag: 'better', lead: 'A faster 4-inch screen.', text: 'The panel redraws only what changed. Scrolling a list went from 50 to 20 milliseconds a frame.' },
      { tag: 'better', lead: 'Animations at their real speed.', text: 'Fades, screen changes and the volume glide ran two to four times too slowly whenever the screen was busy.' },
      { tag: 'better', lead: 'More free memory.', text: 'About 45 KB of the scarce internal memory is back.' },
      { tag: 'fix', lead: 'A cover download that never ended.', text: 'It could block every command until a restart. It now gives up after 8 seconds without data.' },
      { tag: 'fix', lead: 'Play/Pause that undid itself.', text: 'A grouped stereo pair can be slow to answer; the panel now waits for it instead of showing the old state.' },
      { tag: 'new', lead: 'A build for newer ESP32-P4 chips.', text: 'The first Stable release with a build for revision 3 chips.' },
    ],
  },
  {
    version: '2.3.1',
    date: '2026-10-06',
    title: 'Next up on radio, and Wi-Fi on mesh networks',
    items: [
      { tag: 'fix', lead: 'Next up went stale on radio.', text: 'Clearing the queue in the Sonos app while a station played left the old Next up on the panel.' },
      { tag: 'better', lead: 'Mesh Wi-Fi.', text: 'The panel joins the strongest node instead of the first one that answers.' },
      { tag: 'new', lead: 'Live Wi-Fi signal.', text: 'The Wi-Fi card shows four bars and the signal level.' },
    ],
  },
  {
    version: '2.3.0',
    date: '2026-10-05',
    title: 'A clock on the Amber player',
    items: [
      { tag: 'new', lead: 'A clock on the Amber player.', text: 'Time, date and weather on the shelf under the artwork. Off by default.' },
      { tag: 'fix', lead: 'The LRC chip that would not leave.', text: 'The lyrics chip could stay on the player when it should have gone.' },
    ],
  },
  {
    version: '2.2.6',
    date: '2026-09-30',
    title: 'The artwork placeholder could become permanent',
    items: [
      { tag: 'fix', lead: 'Radio artwork after a pause.', text: 'Pausing and resuming a station left the "no artwork" placeholder up for good. Four ways into that state are closed.' },
    ],
  },
  {
    version: '2.2.5',
    date: '2026-09-30',
    title: 'Radio artwork, and an update notice that could go missing',
    items: [
      { tag: 'fix', lead: 'Radio artwork stayed hidden.', text: 'The placeholder was drawn over artwork that had already loaded.' },
      { tag: 'fix', lead: 'The update notice.', text: 'If the clock came up while the notice was showing, that version was never announced again.' },
    ],
  },
  {
    version: '2.2.4',
    date: '2026-09-28',
    title: 'A restart loop in 2.2.1, fixed',
    items: [
      { tag: 'fix', lead: 'Restart every ten minutes.', text: 'On some networks the background update check in 2.2.1 could restart the panel again and again.' },
      { tag: 'fix', lead: 'The update notice opened a blank screen.', text: 'Tapping it now shows the update.' },
      { tag: 'fix', lead: 'Night hours were slow to set.', text: 'From and To are now dropdowns instead of eighteen taps.' },
    ],
  },
  {
    version: '2.2.1',
    date: '2026-09-27',
    title: 'The clock gets its photos back, and the panel tells you when an update lands',
    items: [
      { tag: 'fix', lead: 'Clock photo backgrounds.', text: 'The photo service the clock used stopped answering. Photos now come from a new source, picked by region.' },
      { tag: 'new', lead: 'Update notice.', text: 'The panel checks once a day and says when a new version is out.' },
    ],
  },
  {
    version: '2.2.0',
    date: '2026-09-25',
    title: 'A touch fault, and a speaker that vanished',
    items: [
      { tag: 'fix', lead: 'A rare crash on touch.', text: 'Waking a dimmed screen could disturb an animation in progress. Present since 2.0.8.' },
      { tag: 'fix', lead: 'A speaker that vanished.', text: 'A battery speaker such as a Move 2 could drop out of the list after a search while music played.' },
      { tag: 'fix', lead: 'The wrong room after a search.', text: 'A new search could leave the panel driving a different room than the one shown.' },
      { tag: 'fix', lead: 'Favourites queued twice.', text: 'A slow answer from the speaker could add the same favourite two or three times.' },
      { tag: 'new', lead: 'Count this panel.', text: 'An anonymous count of panels in use, with a switch to turn it off.' },
    ],
  },
  {
    version: '2.1.2',
    date: '2026-09-22',
    title: 'The Amber shelf comes back, and smoother drawing on the 4-inch',
    items: [
      { tag: 'fix', lead: 'Amber shelf went blank.', text: 'At the end of every track with lyrics, the shelf showed neither lyrics nor Next up until the next track.' },
      { tag: 'fix', lead: 'The shelf flipped mid-song.', text: 'A long bridge or solo no longer swaps the lyrics for Next up and back.' },
      { tag: 'better', lead: 'Screen rotation in hardware.', text: 'The 4-inch turns each frame with the chip\'s graphics unit.' },
    ],
  },
  {
    version: '2.1.1',
    date: '2026-09-21',
    title: 'Far fewer crashes, and artwork that fades in',
    items: [
      { tag: 'fix', lead: 'Crashes during and after a speaker search.', text: 'The search now takes turns with everything else on the Wi-Fi link, and three screens stopped reading data while it was being changed.' },
      { tag: 'fix', lead: 'The boot screen ticked checks that failed.', text: 'A tick no longer sits next to "Not connected".' },
      { tag: 'better', lead: 'Album art fades in.', text: 'The new cover no longer snaps in between two frames.' },
      { tag: 'better', lead: 'Volume glides.', text: 'The slider moves smoothly when the level changes from the app.' },
    ],
  },
  {
    version: '2.1.0',
    date: '2026-09-19',
    title: 'A progress bar that moves smoothly, and lyrics on the beat',
    items: [
      { tag: 'better', lead: 'A smooth progress bar.', text: 'It used to climb in visible steps. The panel now keeps its own clock between readings from the speaker.' },
      { tag: 'better', lead: 'Lyrics on the beat.', text: 'Lines are timed in milliseconds instead of whole seconds.' },
    ],
  },
  {
    version: '2.0.8',
    date: '2026-09-19',
    title: 'Battery and sleep timer on every player, and night hours',
    items: [
      { tag: 'new', lead: 'Night hours.', text: 'Set the hours, the level the screen rests at, and what a touch wakes it to. Zero means off.' },
      { tag: 'better', lead: 'Battery and sleep timer on every player.', text: 'Both were on Amber only.' },
      { tag: 'fix', lead: 'The title landed on the artist.', text: 'On Amber, after radio followed by music, the title climbed into the artist line.' },
      { tag: 'fix', lead: 'Favourites queued twice.', text: 'A favourite is no longer added again after a slow answer.' },
    ],
  },
  {
    version: '2.0.7',
    date: '2026-09-13',
    title: 'A sleep timer, and a dark panel at night',
    items: [
      { tag: 'new', lead: 'Sleep timer.', text: '15, 30, 45, 60 or 90 minutes. A timer set in the Sonos app shows on the panel too, and the clock says when the music stops.' },
      { tag: 'fix', lead: 'A dark panel at night.', text: 'With the clock up, a new track no longer snaps the screen to full brightness.' },
      { tag: 'better', lead: 'Dimmer.', text: 'The dimmed level goes down to 1% on the 4-inch.' },
      { tag: 'fix', lead: 'Some favourites would not play.', text: 'Their address was changed on the way to the speaker.' },
    ],
  },
  {
    version: '2.0.6',
    date: '2026-09-11',
    title: 'Why the panel restarted, and battery levels for Move and Roam',
    items: [
      { tag: 'new', lead: 'Recent restarts.', text: 'Settings lists the last eight restarts with the reason for each.' },
      { tag: 'new', lead: 'Battery level.', text: 'Move and Roam show their charge on every speaker row and on the player.' },
      { tag: 'fix', lead: 'A memory fault on every start.', text: 'The touch driver wrote past its buffer at boot. Found by the new restart history.' },
    ],
  },
  {
    version: '2.0.5',
    date: '2026-09-07',
    title: 'Album art that never loaded',
    items: [
      { tag: 'fix', lead: 'A cover retried for ever.', text: 'A cover too large to show was downloaded again every two seconds, which also held up everything else.' },
      { tag: 'better', lead: 'Larger covers.', text: 'The size limit for a cover was raised.' },
    ],
  },
  {
    version: '2.0.4',
    date: '2026-09-07',
    title: 'Updates that failed while you watched',
    items: [
      { tag: 'fix', lead: 'Failed updates.', text: 'An update could fail when the browser debug console was closed part-way through.' },
      { tag: 'fix', lead: 'Blue flash on restart.', text: 'A blue flash that showed as the panel restarted.' },
    ],
  },
  {
    version: '2.0.3',
    date: '2026-09-07',
    title: 'A frozen screen on a track change, and a Restart button',
    items: [
      { tag: 'fix', lead: 'A frozen panel.', text: 'A cover download that hung could freeze the screen until a power cycle. It now has a 45 second ceiling.' },
      { tag: 'fix', lead: '7-inch forecast.', text: 'The clock\'s forecast showed icons without temperatures.' },
      { tag: 'new', lead: 'Restart from Settings.', text: 'No need to pull the plug.' },
      { tag: 'better', lead: 'One album, one cover download.', text: 'The cover is kept between tracks of the same album.' },
    ],
  },
  {
    version: '2.0.2',
    date: '2026-09-06',
    title: 'Playing from Sources keeps the group together',
    items: [
      { tag: 'fix', lead: 'Groups.', text: 'Playing from Sources no longer pulls the selected speaker out of its group.' },
      { tag: 'fix', lead: 'A paused group shown as playing.', text: 'After a restart, a paused group shows as paused.' },
    ],
  },
  {
    version: '2.0.1',
    date: '2026-09-06',
    title: 'Long titles on Amber, and overlapping rows in Rooms',
    items: [
      { tag: 'fix', lead: 'Long text on Amber.', text: 'Long titles scroll instead of being cut.' },
      { tag: 'fix', lead: 'Rooms rows overlapped.', text: 'Rows in Rooms and the queue no longer run into each other.' },
      { tag: 'fix', lead: 'Groups → Scan.', text: 'The button now really scans.' },
    ],
  },
  {
    version: '2.0.0',
    date: '2026-09-06',
    title: 'Amber: a new player and a matching clock',
    items: [
      { tag: 'new', lead: 'Amber.', text: 'A new player theme and clock face, with the queue and rooms as overlays on the player.' },
      { tag: 'new', lead: 'Volume for each speaker.', text: 'On the Speakers list and in Rooms.' },
      { tag: 'new', lead: 'A boot screen with checks.', text: 'Display, Wi-Fi and Speakers, ticked as they come up.' },
      { tag: 'better', lead: 'An update safety net.', text: 'An update that fails to start is undone by itself.' },
      { tag: 'fix', lead: 'Shuffle and repeat.', text: 'Shuffle turned repeat on, and repeat turned shuffle off.' },
      { tag: 'fix', lead: 'Line-In.', text: 'It never appeared in Sources.' },
    ],
  },
]
