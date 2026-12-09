# Web migration: Svelte + Astro Starlight

**Status: complete.** This records the plan and decisions; file names below may predate the final layout.

Plan to move the site from VitePress + vanilla tools to Astro Starlight (docs) and Svelte 5 + TypeScript (Preset Editor, MIDI Monitor). Every phase ships on its own and leaves `main` deployable.

## Goals

- Editor and monitor UI built from reactive state instead of hand-called `render*` functions.
- Pure logic (validator, page text, zip, models, MIDI messages) as typed ES modules, framework-free and unit-tested.
- Docs on Starlight: zero-JS pages, Pagefind search, MDX for interactive snippets.
- No user-visible regressions: same URLs, same drafts, same features.

## Non-goals

- Visual redesign. Tokens and the device face carry over.
- Tailwind or a styled component kit. Custom CSS stays, scoped per component (see [Styling](#styling)).
- Changing the firmware parser or the WASM interface.

## Current state

| Area | Today |
| --- | --- |
| Docs | VitePress 1.6, 8 pages in `docs/`, rewrites + link rewriting in `.vitepress/config.mjs` |
| URLs | `cleanUrls: false` → `/docs/features.html`, `/editor/`, `/monitor/`; README links to these |
| Tools | `editor/*.js` classic scripts sharing globals; `editor.js` is one 1230-line `mountPresetEditor` closure |
| Embedding | `ToolPage.vue` imports tool HTML `?raw`, injects scripts in order, caches the DOM across SPA navigation |
| WASM | `build-validator.py` compiles firmware C with WASI SDK, embeds base64 in `validator-wasm.js`; CI fails if stale |
| Offline | README: open `editor/index.html` from a clone (`standalone.js`) |
| Storage | `localStorage` keys `open-captain.editor-drafts.v1` and the model key in `models.js` |
| Browser APIs | Web MIDI (`midi-learn.js`, `midi-monitor.js`), File System Access (`setup.js`) |
| Tests | `.cjs` tests load sources with `vm.runInThisContext`; Playwright test serves raw `editor/` files and uses `#id` selectors |
| Home page | `SiteLayout.vue` renders the device face with lit switches |

## Target layout

```
astro.config.mjs            Starlight + Svelte integrations, srcDir: "site"
site/
  content.config.ts         docs collection via docsLoader()
  content/docs/index.mdx    home (splash template, device face)
  content/docs/docs/*.md    → /docs/... (same URLs as today)
  pages/editor/index.astro  editor island (client:only="svelte")
  pages/monitor/index.astro monitor island
  components/CaptainFace.astro
  styles/tokens.css         app tokens mapped to --sl-* variables
editor/
  lib/                      typed ES modules: models, page-text, zip, midi-messages, validator, validator-wasm
  editor/                   Svelte components + state.svelte.ts
  monitor/                  Svelte components
  validator.c, build-validator.py, validator-notices.txt
tests/                      bun test (unit) + Playwright against the built site
```

Starlight always loads docs from `<srcDir>/content/docs`, which is why `srcDir` points at `site/`. Markdown leaves the top-level `docs/` folder.

## Phase 0: Spike (throwaway branch)

Prove the risky parts before changing anything on `main`:

1. Astro + Starlight + `@astrojs/svelte` build and dev server under Bun (`bun run --bun astro build`).
2. `base` from `CAPTAIN_SITE_BASE` works on GitHub Pages.
3. Keeping `.html` URLs: try `build.format: "file"` with Starlight. If it fights Starlight, fall back to Astro `redirects` (static meta-refresh pages) from each old `.html` path.
4. A custom `site/pages/editor/index.astro` with a Svelte island, full width, with and without `<StarlightPage hasSidebar={false}>`.
5. Import the validator WASM from an ES module inside the island.
6. Pagefind ignores the tool pages (`pagefind: false`).

**Exit:** a deployed preview showing a docs page, the home face, and a stub island that calls the validator.

### Results (branch `chore/astro-starlight-spike`)

Built with `CAPTAIN_SITE_BASE=open-captain` and checked in `astro preview`.

| Check | Result |
| --- | --- |
| Toolchain | Astro 7.4.14, Starlight 0.43.2, `@astrojs/svelte` 9.1.6, Svelte 5.60.2. `bun run --bun astro build` works on Bun 1.4.5 (about 2 s). |
| Vite | Astro 7 needs Vite 8. The root `overrides: { vite: ^6.4.4 }` (added for VitePress) had to go. While both coexist, VitePress uses its bundled Vite 5.4. Phase 3 removes VitePress, so this is temporary. |
| Markdown | Astro 7 renders Markdown with Sätteri by default, so remark plugins need the `unified` pipeline. The link rewriting is a Sätteri HAST plugin instead ([site-links.mjs](../site/plugins/site-links.mjs)): `x.md` → `x/`, tool HTML → `/editor/` and `/monitor/`, `download` on example files. Links come out page-relative, so any base works. |
| Clean URLs | `trailingSlash: "always"` with directory output: `/docs/features/`. |
| Old URLs | Astro `redirects` writes `/docs/x.html/index.html`, which GitHub Pages does not serve for `/docs/x.html`. [legacy-redirects.mjs](../site/plugins/legacy-redirects.mjs) writes meta-refresh files at the exact old paths. Verified: `/docs/features.html` lands on `/docs/features/`. |
| Base path | Sidebar, title and nav get the base automatically. Hero `actions[].link` and `<LinkCard href>` do not, so the home page uses relative links. |
| Svelte island | `client:only="svelte"` inside `<StarlightPage hasSidebar={false}>` with `pagefind`, `tableOfContents`, `prev` and `next` off. The firmware WASM loads in the island and `$derived` validation updates as you type. (The spike loads the classic scripts with `?raw`; phase 1 replaces that with modules.) |
| Search | Pagefind indexes the docs; the home and tool pages are excluded. |
| Static files | An `astro:build:done` integration copies `LICENSE`, the validator notices and `examples/**/*.txt`. |
| Home face | Rendered through `hero.image.html`, a raw string, so the face markup cannot come from a shared component there. In phase 3, either override Starlight's `Hero` component or render the face below the hero. |
| Warnings left | No `i18n` collection (harmless), no content `404` page (Starlight's default is used), sitemap skipped without `site` (set it from the Pages URL in CI). |
| Coexistence | `site/**` added to VitePress `srcExclude`, otherwise VitePress publishes the copied docs. |

## Phase 1: Logic to ES modules (still on VitePress)

No visible change, no framework yet.

1. Convert `models`, `page-text`, `zip`, `midi-messages`, `validator`, `validator-wasm` to ES modules under `editor/lib/`, written in TypeScript (or JS with `// @ts-check` and JSDoc as a first step).
2. Change `build-validator.py` to emit `export const captainValidatorWasm = ...`. The CI staleness check keeps working, with an updated path.
3. Add types for the validator model (sections, settings, keys, events, feedback, diagnostics). This is the main payoff of the phase.
4. Tests: replace `vm.runInThisContext` with imports and move to `bun test`. Keep `scripts/build-release.sh` calling the same entry points.
5. `editor.js`, `setup.js`, `midi-learn.js`, `midi-monitor.js` become modules that export their `mount*` functions. `ToolPage.vue` uses `import()` in place of script injection.
6. Make the Playwright test independent of the DOM: use `getByRole` / `getByLabel` instead of `#id`, and serve the built site instead of raw `editor/` files. This test is the safety net for phases 3–4.
7. Settle the offline decision (see [Open decisions](#open-decisions)). ES modules do not load over `file://`, so `standalone.js` and the README instructions change here.

## Phase 2: Session persistence (vanilla)

Moving to Astro makes every page change a full reload, so the in-memory workspace cache in `ToolPage.vue` goes away. Replace it before the site swap:

- Persist the editor session in IndexedDB: open pages, active slot, selected key, loaded setup files (`File` objects can be cloned into IndexedDB) and the chosen directory handle where supported.
- Migrate the existing `open-captain.editor-drafts.v1` drafts on first load. Keep the model key unchanged.
- Restore on load and say so in the status line.

This also fixes losing work on reload or a closed tab, which the current cache does not survive.

## Phase 3: Site swap to Starlight (tools still vanilla)

1. Scaffold the target layout; move `docs/*.md` to `site/content/docs/docs/`.
2. Sidebar, nav links, social links and footer move into the Starlight config.
3. Keep the spike's Sätteri link plugin, which replaces the VitePress `link_open` rewriting.
4. Copy `LICENSE`, `validator-notices.txt` and `examples/**/*.txt` into the build with a small Astro integration (the replacement for VitePress `buildEnd`).
5. Port the home face to `CaptainFace.astro`. Add a tiny island only if the lit-switch animation needs JS.
6. Editor and monitor pages render the existing tool HTML as Astro markup and call the phase 1 `mount*` functions from a client script.
7. Update `pages.yml` (output directory, path filters) and `checks.yml` (site build). Remove `.vitepress/`, `vue` and `vitepress`.
8. Update README links if the URLs or source paths changed.

**Exit:** the production site is on Starlight, the URLs resolve, the Playwright and unit tests pass, and the tools behave as before.

### As built

- Docs link to each other as `page.md` and to site files and tools as `/editor/`, `/monitor/` and `/examples/...`. The link plugin makes both page-relative, so the base path never appears in Markdown.
- The tool HTML became `editor/PresetEditor.astro` and `editor/MidiMonitor.astro`, each with a module `<script>` that calls its `mount*` function. Starlight renders the page title, so the tools dropped their own `<h1>`, and their `<main>` became `.tool-body` to avoid nesting inside Starlight's.
- The home face stays in `hero.image.html`; `CaptainFace.astro` waits until the editor's face becomes a component.
- Tool colors come from Starlight's scales through the existing `--tool-*` hooks in [theme.css](../site/styles/theme.css).
- Output stays in `build-site/`, so CI and the browser test kept their paths. `CAPTAIN_SITE_URL` enables the sitemap in the Pages build.
- README, ROADMAP, the issue template and the firmware notes link to the site or to the new source paths.

## Phase 4: MIDI Monitor to Svelte

Small (600 lines) and self-contained, so it is the trial run for patterns:

- Web MIDI access as a small `$state` module; message log and decoding from `editor/lib/midi-messages`.
- Keep `applyTest(hash)` behaviour: the editor's "test switch" links open `/monitor/#...`.
- Settle the component conventions here: file naming, props, where state lives, how styles are scoped.

### Conventions (as built)

- **Layout.** One folder per tool: `editor/monitor/` holds `MidiMonitor.svelte` (the root) and one PascalCase component per panel. The Astro page only wraps the root in `.captain-tool.not-content` and loads it with `client:load`.
- **State.** Behaviour lives in classes in kebab-case `*.svelte.ts` files (`MidiConnection`, `ActivityLog`, `ClockInput`, `ClockOutput`, `MessageDraft`), with `$state` and `$derived` fields. The root creates them and passes them to panels as props. Panels hold only view state such as element refs and one-off status text.
- **Wiring.** Classes don't import each other's instances. Where one reacts to another (a port disconnects, so the clock stops) the root connects them through a callback object, keeping the order of side effects explicit rather than hidden in `$effect`s.
- **Browser APIs.** The server render uses defaults. Everything that reads `window`, `navigator`, `localStorage` or the URL hash runs in the root's `onMount`, so hydration matches the HTML.
- **Shared modules.** `captainModels.subscribe()` returns an unsubscribe; components use it in `onMount`. `editor/lib` stays framework-free.
- **Forms.** Use `bind:value` on fields held by state classes, and function bindings (`bind:value={() => get, (v) => set(v)}`) where setting a value has side effects. Fieldsets that don't apply are removed with `{#if}`; their values persist in the class.
- **Styles.** Each component has a scoped `<style>` block. `editor.css` stays the tool-wide base: tokens, form controls, `.section-heading`, `.form-grid`, `.hint`, `[data-error]`, `.visually-hidden`. Status lines are `<p role="status" data-error>`.
- **Types.** `tsc` checks `*.svelte.ts`. `svelte-check` cannot check `.svelte` and `.astro` files until TypeScript 7.1: its TS 6 path needs the JS API that TS 7.0 lacks, and `--experimental-ts7` requires 7.1. Until then, `astro build` catches compile errors and the browser tests catch behaviour.
- **Tests.** `tests/test_midi_monitor_browser.ts` stubs Web MIDI with `addInitScript`. It was written against the vanilla monitor and passes unchanged on the Svelte one.

## Phase 5: Preset Editor to Svelte

Port incrementally inside the running app:

1. **State first.** Move state out of the closure into `editor/editor/state.svelte.ts`: page text as `$state`, the parsed text and firmware model as `$derived`, plus pages, active slot, selected key, and undo/redo stacks. The vanilla code reads and writes through it. The hand-written parse caches (`readPage`, `readModel`) disappear.
2. **Panels one at a time**, each mounted into its existing DOM slot with Svelte's `mount()` until the shell itself is Svelte:
   1. Device face and summary
   2. Switch inspector (gesture, cycle steps, LED, feedback, commands)
   3. Page picker and page management (new, open, close, download, ZIP)
   4. Global settings and model selection
   5. Diagnostics and navigation results
   6. Setup dialog (backup, compare, restore, apply through File System Access)
   7. MIDI Learn
3. **Shell last.** Once no panel uses `byId`, the page becomes a single `<PresetEditor client:only="svelte">` island and `mountPresetEditor` is deleted.

Run the Playwright suite after every panel.

### Progress

- **State (done).** `EditorState` in [editor/preset/editor-state.svelte.ts](../editor/preset/editor-state.svelte.ts) holds the model, the firmware validator, the active page's text and slot, and the selected switch, gesture and step. The firmware model of the text is `$derived`, which replaces `readModel`'s cache; `state.read(text)` covers other pages. The page-model queries (`setting`, `eventName`, `assignmentSummary`, `previewProgram`, ...) moved to framework-free [editor/lib/page-model.ts](../editor/lib/page-model.ts). The folder is `editor/preset/` rather than `editor/editor/`.
  - The vanilla code writes the textarea through `setText()`, which updates both.
- **Device face and summary (done).** `SwitchPicker.svelte` (heading, test link, model warning, the 10s face or the switch grid) and `DisplayPreview.svelte` are mounted with `mount()` into empty slots in `PresetEditor.astro`. `renderSummary`, `updateSwitchTest` and the hand-built switch buttons are gone. `SwitchPicker` exports `focusSelected()` for the navigation results. `.lcd` and `.footswitch` styles stay in `editor.css` because the simulator shares them.
- **Switch inspector (done).** `SwitchInspector.svelte` with `FeedbackFields.svelte` and `LedColorField.svelte`. Gesture and step now live in `EditorState`; `currentStep` clamps the picked step to the cycle length, and `selectSwitch()` resets it. `renderSwitch` and the inspector's listeners are gone, and `editor.js` writes through one `onset(name, value, list)` callback. MIDI Learn reads `gestureLabel`, `step` and `currentCommands()` from the editor API and writes with `setCommands()` instead of touching the inspector's fields.
  - Fields that show a committed value and accept edits are writable `$derived`s: typing overrides them, and they reset when the page text or the selection changes. Custom validity is cleared in an `$effect` on the committed value.
  - Selects that sit inside a `<label>` keep `aria-labelledby` on a span: otherwise the selected option's text becomes part of the accessible name.
- **Page management (done).** `PageManager.svelte` renders the file toolbar, undo/redo, the page picker, the status line and the autosave status. The open pages are a `SvelteMap` of `$state` page drafts on `EditorState` (made with `pageDraft()`), so picker labels follow edits without `renderPagePicker`. Undo/redo stacks moved to [edit-history.svelte.ts](../editor/preset/edit-history.svelte.ts), which also owns the typing-pause merge. `busy` replaces the manual disabling of file controls.
  - The commands themselves (create, open files, close, download, restore) stay in `editor.js` as callbacks, because they also drive validation, navigation and autosave, which have not ported yet. They move into the state with the shell.
  - `renderPagePicker` became `pagesChanged`, since it now only schedules an autosave.
- **Global settings and model selection (done).** `PageSettings.svelte` renders the page name, slot, display, LED, expression and MIDI settings through `SettingField.svelte`, and shows the screen and 10s-only controls with `{#if}` on the model instead of hiding them. The slot field calls `onmove`, which is `moveSlot` in `editor.js` and resets the field when the move is refused. `renderPage` and the global settings' listeners are gone; `checkEditorFields` queries `[data-setting]` when it runs, since the fields come and go with the model.
  - [editor/components/ModelSelect.svelte](../editor/components/ModelSelect.svelte) is shared by the editor and the monitor, so `captainModels.bind` is gone.
- **Diagnostics and navigation results (done).** `ValidationPanel.svelte` and `NavigationPanel.svelte` render `state.validation` (the last firmware check of the active page) and `state.navigation`. The link rows are built by framework-free `linkReport()` in [page-links.ts](../editor/preset/page-links.ts), which also maps the firmware's event numbers to gestures. The checks themselves and the source line jump stay in `editor.js` as `oncheck`/`onjump`/`onopen` callbacks until the shell ports. `tsconfig.json` now includes `editor/preset/*.ts`.
- **Setup dialogs (done).** `setup.js` is gone. Drive and archive handling (reading a setup, the restore plan, reading and writing the drive) moved to framework-free [setup-files.ts](../editor/lib/setup-files.ts). `SetupState` in [setup-state.svelte.ts](../editor/preset/setup-state.svelte.ts) holds the loaded setup, opens its pages and builds the edited setup. `SetupDialog.svelte` and `ApplyDialog.svelte` keep their status, busy flag and previews as component state and export `show()`; `editor.js` mounts them before the Learn dialog and passes a `SetupHost` with the page commands that have not moved into the state yet.
  - `exportText()` and `markSaved()` moved to `EditorState`'s module, and the validator's unavailable message to `validator.ts`.
- **MIDI Learn (done).** `midi-learn.js` is gone. `LearnSession` in [learn-session.svelte.ts](../editor/preset/learn-session.svelte.ts) holds one opening of the dialog: its MIDI access, port list, capture and captured messages, and stops writing once the dialog closes or reopens. `LearnDialog.svelte` renders it and reads the target and existing commands from `EditorState`. The line-length check and the write stay in `editor.js` as `onapply`, because they go through the vanilla text helpers. The editor API object for `setup.js` and `midi-learn.js` is gone with them, and all three dialogs are mounted at the top of the editor.
- **Shell (done).** `editor.js` and `mountPresetEditor` are gone; `PresetEditor.astro` renders `<Editor client:only="svelte">` between its static intro and footer. [PresetEditor.svelte](../editor/preset/PresetEditor.svelte) composes the panels inside a `display: contents` wrapper, so the layout is unchanged, and owns the undo shortcuts and the unload and visibility listeners.
  - The commands moved to typed [preset-controller.ts](../editor/preset/preset-controller.ts): `PresetController` wraps `EditorState`, `EditHistory` and `SetupState`. Focus, the source selection and field validity reach it through an `EditorView` the root component supplies.
  - Autosave is [autosave.ts](../editor/preset/autosave.ts), including the one-time import of the `localStorage` drafts. Text edits use `captainPageText.withProperty()`, so the parse cache went with `readPage`.
  - `SourcePanel.svelte` binds the textarea to `state.text` and derives `aria-invalid` from the validation; `Simulator.svelte` renders the firmware simulation from `$state` instead of building buttons.
- **Tests.** `checkSwitchPicker`, `checkSwitchInspector`, `checkPageManagement`, `checkPageSettings` and `checkValidationAndNavigation` in the editor browser test cover selection, the test link, the display preview, model changes, every inspector field, undo and the MIDI Learn target, and new, download, undo/redo, close and ZIP download with the picker labels, and every page setting, the slot move and the model-gated controls, and diagnostics with their line jump and a page link that opens its gesture. `checkRestorePreview` covers the original, destination and restore downloads and a restore preview from a folder on disk, and the apply flow checks a drive that already matches. [test_midi_learn_browser.ts](../tests/test_midi_learn_browser.ts) drives MIDI Learn with an `EventTarget` Web MIDI stand-in: capture, the SysEx opt-in, removing a message, append, replace and an input unplugged mid-capture. Each passed on the vanilla panels before its port.

## Styling

- Keep the existing tokens (`--accent`, `--border`, `--muted`, `--danger`, `--panel`, ...) in `site/styles/tokens.css`, defined in terms of Starlight's `--sl-color-*` so the tools follow the site's theme and dark mode.
- Layer order: `@layer base, starlight, app;`.
- Component styles live in Svelte `<style>` blocks (scoped). `captain-face.css` becomes `CaptainFace.astro` styles, shared with the editor's face component.
- Native `<dialog>`, `<select>` and `<details>` stay. Add a headless primitive (Bits UI / Melt UI) only for a widget native HTML handles badly, such as a searchable CC combobox.

## Testing and CI

| Check | Change |
| --- | --- |
| Unit (validator, parity, monitor) | `bun test` importing `editor/lib` modules; same coverage |
| WASM staleness | Same job, new output path |
| Browser | Playwright against `astro build` + `astro preview`; role/label selectors |
| Site build | `astro build` in `checks.yml` and `pages.yml` |
| Type check | `tsc` for `.ts` and `*.svelte.ts`; add `svelte-check --experimental-ts7` once TypeScript 7.1 is stable (`astro check` needs TS ≤ 6) |
| Release script | Still runs the validator and monitor tests |

## Open decisions

1. **Offline use.** Today a clone can open `editor/index.html` directly. Options:
   - (a) Drop it; the site is the tool.
   - (b) Attach a single-file HTML build of the editor and monitor to each release (everything inlined, including the WASM).
   - (c) A service worker so the hosted site works offline and can be installed.

   Decided: (a), in phase 1. (c) later if users ask.
2. **URL format.** Decided: clean directory URLs (`/docs/features/`), with redirect files at the old `/docs/*.html` paths. Update the README links in phase 3.
3. **Full TypeScript vs JSDoc + `checkJs`.** Decided: TypeScript in `editor/lib` and the Svelte components.
4. **Bun as the runtime for Astro.** Keep it if phase 0 builds cleanly. Otherwise run Astro on Node and keep Bun as the package manager and test runner.

## Risks

| Risk | Mitigation |
| --- | --- |
| Starlight has no built-in client-side routing, so the editor reloads on navigation | Phase 2 IndexedDB session; open docs links from the tools in a new tab |
| Broken inbound links (README, forums) | Phase 0 URL decision; check every old URL in CI |
| Lost user drafts | Migrate `open-captain.editor-drafts.v1`; keep the model storage key |
| Regressions during the editor port | Role-based Playwright suite landed in phase 1; one panel per PR |
| Bun/Astro incompatibility | Phase 0 spike; Node fallback |
| Web MIDI / File System Access behave differently inside islands | Browser APIs only in `onMount` (or `client:only`); Playwright stubs Web MIDI and the file pickers |

## Suggested PR sequence

1. `chore(site): spike astro starlight` (not merged; findings recorded here)
2. `refactor(editor): convert logic to typed es modules`
3. `test(editor): role-based browser tests against built site`
4. `feat(editor): persist session in indexeddb`
5. `build(site): migrate docs to astro starlight`
6. `refactor(monitor): port to svelte`
7. `refactor(editor): extract reactive state`
8. `refactor(editor): port <panel> to svelte` (one per panel)
9. `refactor(editor): svelte shell, remove vanilla mount`
10. `docs: update readme links and offline instructions`
