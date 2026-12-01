# Changelog

## [1.17.0](https://github.com/h4570/openbeach/compare/v1.16.0...v1.17.0) (2026-12-01)


### Features

* **game:** add a frame profiler with hitch logs and traces ([#246](https://github.com/h4570/openbeach/issues/246)) ([f3707d9](https://github.com/h4570/openbeach/commit/f3707d96a1574e271da69acdc1342f00d92352ff))
* **game:** add objective marks to compact progress dialogs ([#245](https://github.com/h4570/openbeach/issues/245)) ([82ad7ca](https://github.com/h4570/openbeach/commit/82ad7ca58419346c1b53c16ab1ae604251144c7a))
* **platform:** add vsync and display-rate frame pacing ([#249](https://github.com/h4570/openbeach/issues/249)) ([8af4e4d](https://github.com/h4570/openbeach/commit/8af4e4d36a77b820873b850ca1864a4416767aee))


### Bug Fixes

* **game:** accept slash separators in patched GUI layouts ([23582f4](https://github.com/h4570/openbeach/commit/23582f4503c1c95a79b28589b1d6dcc9b3234d93))
* **game:** hover buttons before a press that a finger started ([#273](https://github.com/h4570/openbeach/issues/273)) ([00fed2d](https://github.com/h4570/openbeach/commit/00fed2d9314130295b063c3b8021bbbf78ae1194))
* **game:** ignore staff past the last building slot ([#276](https://github.com/h4570/openbeach/issues/276)) ([004621f](https://github.com/h4570/openbeach/commit/004621f46639430da22c5cf57b87c081778ef560)), closes [#274](https://github.com/h4570/openbeach/issues/274)
* **game:** restore waiter action state without corrupting the heap ([#277](https://github.com/h4570/openbeach/issues/277)) ([64bea72](https://github.com/h4570/openbeach/commit/64bea72eb436380e9389c17b34689533d81c0cf1))
* **tools:** reword the spawn-waiter undefined staff key message ([#288](https://github.com/h4570/openbeach/issues/288)) ([8294566](https://github.com/h4570/openbeach/commit/8294566e81c8582b1e167c66e0612bb490d74adf))


### Performance Improvements

* **game:** cache rendered terrain buffer and speed up water blit ([#291](https://github.com/h4570/openbeach/issues/291)) ([b714c13](https://github.com/h4570/openbeach/commit/b714c13b43eb8b7a3c210c78ea7b921c2b15a9be))
* **game:** keep background blocks in memory ([#248](https://github.com/h4570/openbeach/issues/248)) ([dd2a596](https://github.com/h4570/openbeach/commit/dd2a596a19b3030f9b0e2c4328ab7c9f149f97d1))
* **game:** prefetch animated building parts ([#285](https://github.com/h4570/openbeach/issues/285)) ([b55de06](https://github.com/h4570/openbeach/commit/b55de06a0898e31b9245e8017886eb276dd32ec2))
* **game:** prefetch sprite animations on desktop and in the browser ([#259](https://github.com/h4570/openbeach/issues/259)) ([93533ef](https://github.com/h4570/openbeach/commit/93533ef5be214ffc17307b3cf109764d64d65ca5))
* **game:** profile sprite installation and prefetch waits ([#289](https://github.com/h4570/openbeach/issues/289)) ([d13f682](https://github.com/h4570/openbeach/commit/d13f6820c82569b45cdef88e25e4931b5d3335b4))
* **game:** shorten scenario start and save load frames ([#286](https://github.com/h4570/openbeach/issues/286)) ([b7b4422](https://github.com/h4570/openbeach/commit/b7b442266cce2818ee6a49e69912cc7cf8286909))
* **game:** split draw.objects into profiler sub-zones ([#287](https://github.com/h4570/openbeach/issues/287)) ([69e43f9](https://github.com/h4570/openbeach/commit/69e43f97e01aa44b6d305462e414e510dc7a660e)), closes [#280](https://github.com/h4570/openbeach/issues/280)
* **game:** warm sprites ahead of the camera and across the map ([#290](https://github.com/h4570/openbeach/issues/290)) ([18850ca](https://github.com/h4570/openbeach/commit/18850ca409694f949ddab639f67fc445ce7e7c14))

## [1.16.0](https://github.com/h4570/openbeach/compare/v1.15.0...v1.16.0) (2026-11-29)


### Features

* **game:** add mod headroom for all catalog categories ([#221](https://github.com/h4570/openbeach/issues/221)) ([84779a5](https://github.com/h4570/openbeach/commit/84779a559b8c088a229789d7960820f4d3aa8ab9))
* **game:** allow mods to add music tracks ([#222](https://github.com/h4570/openbeach/issues/222)) ([8cfe361](https://github.com/h4570/openbeach/commit/8cfe361e355d53b105a45d2ea25aa95a3a85394a))
* **game:** expand the free l0 pack ([#227](https://github.com/h4570/openbeach/issues/227)) ([cb57013](https://github.com/h4570/openbeach/commit/cb5701328d5121d7b05ad7a93ae7e74244d2b1b4))
* **game:** let mods add scenario sets beside the campaign ([#199](https://github.com/h4570/openbeach/issues/199)) ([765acd9](https://github.com/h4570/openbeach/commit/765acd98d758d1f954cfba88e8d09e03225e89c8)), closes [#196](https://github.com/h4570/openbeach/issues/196)
* **game:** list mod scenarios in the scenario menu ([#201](https://github.com/h4570/openbeach/issues/201)) ([56b8273](https://github.com/h4570/openbeach/commit/56b8273ca6896729275c0dbf206e4872ea315d04)), closes [#197](https://github.com/h4570/openbeach/issues/197)
* **game:** support scaled HD depth, lightmap, and shadow planes ([#231](https://github.com/h4570/openbeach/issues/231)) ([0079f17](https://github.com/h4570/openbeach/commit/0079f174bdc5eb84a938aa0e669506c469a13d67))
* **game:** support scaled HD UI sprites and screen images ([#226](https://github.com/h4570/openbeach/issues/226)) ([9b02f2c](https://github.com/h4570/openbeach/commit/9b02f2c7f52f21e34e11f2559a988bc2e5fc0c85))
* **game:** support scaled HD world sprites, hotspots, and picking ([#229](https://github.com/h4570/openbeach/issues/229)) ([d110a2a](https://github.com/h4570/openbeach/commit/d110a2a6f8715d9857489c7e8b9115a172d1dc73))
* **tools:** add scale metadata to authored sprites ([#220](https://github.com/h4570/openbeach/issues/220)) ([ceb5ea1](https://github.com/h4570/openbeach/commit/ceb5ea135bd58f1258fc0c998f44f7bc12076c06))


### Bug Fixes

* **game:** tear down game subsystems in dependency order on exit ([#240](https://github.com/h4570/openbeach/issues/240)) ([829f93b](https://github.com/h4570/openbeach/commit/829f93b1c04de87f98d15e0c21b19f02f5eab76c))
* **platform:** keep nearest scaling on the software renderer ([#219](https://github.com/h4570/openbeach/issues/219)) ([a400e17](https://github.com/h4570/openbeach/commit/a400e17a76283f7cbd5c58b550807f9702d26d4c))
* **platform:** keep pixel fonts even at fractional window scales ([#215](https://github.com/h4570/openbeach/issues/215)) ([bd31da3](https://github.com/h4570/openbeach/commit/bd31da384b28c6df1341a856e7511f56e82a1533)), closes [#213](https://github.com/h4570/openbeach/issues/213)
* **saves:** keep guest missed-desire and souvenir flags on reload ([#218](https://github.com/h4570/openbeach/issues/218)) ([398ff97](https://github.com/h4570/openbeach/commit/398ff97003be373de873d9b3de4878c4a9837e10))


### Performance Improvements

* **game:** avoid post-intro freeze and redundant mod sprite probes ([#204](https://github.com/h4570/openbeach/issues/204)) ([1d778d5](https://github.com/h4570/openbeach/commit/1d778d51ec690ffcc7c02b7b20ca50ec8ae67465)), closes [#202](https://github.com/h4570/openbeach/issues/202)

## [1.15.0](https://github.com/h4570/openbeach/compare/v1.14.0...v1.15.0) (2026-11-27)


### Features

* **game:** let mods and catalogs describe themselves ([4d93080](https://github.com/h4570/openbeach/commit/4d9308028e6c63eb969538c3e8397f41bee15448))
* **game:** list a community mod catalog by default ([#188](https://github.com/h4570/openbeach/issues/188)) ([2ab3739](https://github.com/h4570/openbeach/commit/2ab373938048de7b6a32551b844728dec000f058))
* **game:** split the mods screen into installed, browse and sources ([3afb326](https://github.com/h4570/openbeach/commit/3afb3267be5d677d6db81fdfb110fe4f9ae3b918))
* **game:** switch a mod on when it is installed ([d751bdb](https://github.com/h4570/openbeach/commit/d751bdb8f21bf78ed64f139093ca1106249fd92f))


### Bug Fixes

* **game:** offer update only for an older installed mod ([766fa15](https://github.com/h4570/openbeach/commit/766fa1543b6fb67bb018d2515bbb5d1d1fa00354))
* **game:** show the whole "needs a newer game" text in every language ([4284c93](https://github.com/h4570/openbeach/commit/4284c9368c2108acff7c178f6e4b4d25cd8b87ef))

## [1.14.0](https://github.com/h4570/openbeach/compare/v1.13.0...v1.14.0) (2026-11-27)


### Features

* **game:** add a headless mod checker ([#161](https://github.com/h4570/openbeach/issues/161)) ([01d69f1](https://github.com/h4570/openbeach/commit/01d69f1b983d2af275795221812caced316b35b9))
* **game:** add a mod template, guides and dev mode ([#165](https://github.com/h4570/openbeach/issues/165)) ([9e39ca9](https://github.com/h4570/openbeach/commit/9e39ca9756aee9900194ca6da0b06715cfff894b))
* **game:** add a mods screen to the main menu ([#148](https://github.com/h4570/openbeach/issues/148)) ([7d6ee0f](https://github.com/h4570/openbeach/commit/7d6ee0f5610d0e843ca2f82ec8cacf88af0b2371)), closes [#118](https://github.com/h4570/openbeach/issues/118)
* **game:** add generic object script functions for mod characters ([#168](https://github.com/h4570/openbeach/issues/168)) ([e3dc77d](https://github.com/h4570/openbeach/commit/e3dc77d5f446f5b9f72404871d9274a6680b5e22))
* **game:** add mod variables and world events to scripts ([#167](https://github.com/h4570/openbeach/issues/167)) ([a96b2f4](https://github.com/h4570/openbeach/commit/a96b2f4d7791606640f0c4cbb5a45ba69dc7d654)), closes [#131](https://github.com/h4570/openbeach/issues/131)
* **game:** add scope, packs and api to mod manifests ([5e9393d](https://github.com/h4570/openbeach/commit/5e9393d99657c0df46bd49f9a557824d711089b4))
* **game:** add the official frame counter mod ([#156](https://github.com/h4570/openbeach/issues/156)) ([bceea4d](https://github.com/h4570/openbeach/commit/bceea4d1cfeb9a93156f3248d46e24ba4a33f95d))
* **game:** bind hotkeys to named actions that mods and players can move ([#152](https://github.com/h4570/openbeach/issues/152)) ([779a9eb](https://github.com/h4570/openbeach/commit/779a9eb56eab32c7ee80cf0550acc236ca581937))
* **game:** give mod scripts input, camera and overlay drawing ([#144](https://github.com/h4570/openbeach/issues/144)) ([0cf1721](https://github.com/h4570/openbeach/commit/0cf172106a597208a5ecec857f54d3286c65277b))
* **game:** give the mods screen the pack's own look ([#169](https://github.com/h4570/openbeach/issues/169)) ([7360f13](https://github.com/h4570/openbeach/commit/7360f130f2ac90fa0bc415851c24a133dd30d1da))
* **game:** install and remove mods from zip files ([#159](https://github.com/h4570/openbeach/issues/159)) ([1ceaa2c](https://github.com/h4570/openbeach/commit/1ceaa2cb517d32333a79449aea20b6297964c597))
* **game:** install mods from catalogs players add ([#162](https://github.com/h4570/openbeach/issues/162)) ([a9c160f](https://github.com/h4570/openbeach/commit/a9c160fa50ae1ef2eb3012b10df670f7a6ae39c3))
* **game:** let mods add buildings players can build ([#145](https://github.com/h4570/openbeach/issues/145)) ([41391be](https://github.com/h4570/openbeach/commit/41391becb2eba402ffa9ba956dffec1114e6e8d6)), closes [#125](https://github.com/h4570/openbeach/issues/125)
* **game:** let mods add guest needs ([#184](https://github.com/h4570/openbeach/issues/184)) ([24e7333](https://github.com/h4570/openbeach/commit/24e7333bb53b8f30bd77e2000f876d270a0e1c9e))
* **game:** let mods append catalog records ([#113](https://github.com/h4570/openbeach/issues/113)) ([16bdf43](https://github.com/h4570/openbeach/commit/16bdf43726e54410b0fd8f575b470998be409740)), closes [#104](https://github.com/h4570/openbeach/issues/104)
* **game:** let mods combine building traits ([#174](https://github.com/h4570/openbeach/issues/174)) ([5e8b5dd](https://github.com/h4570/openbeach/commit/5e8b5dd7e4bce1ea7bea7463466515eccc7868de))
* **game:** let mods declare settings kept out of the simulation ([#146](https://github.com/h4570/openbeach/issues/146)) ([5d3ddac](https://github.com/h4570/openbeach/commit/5d3ddacbb76255306193be13c3e3efa2599f8b17))
* **game:** let mods name the oldest game version they need ([#177](https://github.com/h4570/openbeach/issues/177)) ([441ade5](https://github.com/h4570/openbeach/commit/441ade53bee289552d20c3fd72b103ea858708e9))
* **game:** let mods patch any json data file by key ([#139](https://github.com/h4570/openbeach/issues/139)) ([faaaf18](https://github.com/h4570/openbeach/commit/faaaf187e35d3a829407d7a46222dee5ef88a274))
* **game:** let mods patch gui layouts with ids, slots and anchors ([#141](https://github.com/h4570/openbeach/issues/141)) ([16a5d1c](https://github.com/h4570/openbeach/commit/16a5d1c51543e4e0b72b9513c56db71e3a6ae5a8))
* **game:** let mods ship object scripts for their guests and staff ([#149](https://github.com/h4570/openbeach/issues/149)) ([9cc11ef](https://github.com/h4570/openbeach/commit/9cc11efaeb205e5d017d61426899bd8256227d2e))
* **game:** let presentation mods list and rebind actions ([#179](https://github.com/h4570/openbeach/issues/179)) ([828701f](https://github.com/h4570/openbeach/commit/828701f3b4bd26d065ce16007238fed9b4084c56))
* **game:** let world mods run scripts beside the scenario ([#151](https://github.com/h4570/openbeach/issues/151)) ([06301df](https://github.com/h4570/openbeach/commit/06301df488775364f227adf7d1752c66b5b70f33))
* **game:** load mods as packages with a manifest and load order ([#111](https://github.com/h4570/openbeach/issues/111)) ([2aaa4e8](https://github.com/h4570/openbeach/commit/2aaa4e87a88cc1cea7eb5cd765093045f172a0b8))
* **game:** merge text tables from mods by key ([#112](https://github.com/h4570/openbeach/issues/112)) ([20f9a06](https://github.com/h4570/openbeach/commit/20f9a068b2f2a8a55b20697be8d3db7a3303bd74)), closes [#105](https://github.com/h4570/openbeach/issues/105)
* **game:** rework the mods screen layout ([#186](https://github.com/h4570/openbeach/issues/186)) ([b17eb7c](https://github.com/h4570/openbeach/commit/b17eb7cf8cc003550c9fb22cd3d927d0f8c77be5))
* **game:** run sandboxed presentation scripts from mods ([c7dd8b5](https://github.com/h4570/openbeach/commit/c7dd8b59aeeb9868843e28ce8a4b50c5607e9410))
* **importer:** build mod assets from the player's copy by recipe ([a07ddf6](https://github.com/h4570/openbeach/commit/a07ddf623b2f98b3cff9f80757d05e758e86be31)), closes [#122](https://github.com/h4570/openbeach/issues/122)
* **saves:** record active mods in saves and replays ([#135](https://github.com/h4570/openbeach/issues/135)) ([d62deb7](https://github.com/h4570/openbeach/commit/d62deb7e831a8c40cd024cdb7bf2d7dfbe6fbaa8)), closes [#103](https://github.com/h4570/openbeach/issues/103)
* **site:** add google tag manager snippet to site pages ([#150](https://github.com/h4570/openbeach/issues/150)) ([5f5faed](https://github.com/h4570/openbeach/commit/5f5faed985fdaa9aaaf5067fa1c65118fde60fbd))
* **site:** improve titles, game copy and metadata for beach life search ([#178](https://github.com/h4570/openbeach/issues/178)) ([63bfd6f](https://github.com/h4570/openbeach/commit/63bfd6f96798b787be73ea78dace4b6aa5d57dc8))
* **site:** say "beach life game" in titles and descriptions ([#147](https://github.com/h4570/openbeach/issues/147)) ([925cc0b](https://github.com/h4570/openbeach/commit/925cc0be012cd991f93da049c15bf7ee22446463))
* **tools:** let linux_check pick the wsl user ([#136](https://github.com/h4570/openbeach/issues/136)) ([a458597](https://github.com/h4570/openbeach/commit/a4585971206fcbf2bd90388c54a8327860173547))
* **tools:** publish official mods as a signed catalog ([#163](https://github.com/h4570/openbeach/issues/163)) ([117c226](https://github.com/h4570/openbeach/commit/117c226f13147d78782b0645bcdd543d6a9f5553))
* **tools:** ship the catalog signer and a catalog template ([#181](https://github.com/h4570/openbeach/issues/181)) ([8f1b4af](https://github.com/h4570/openbeach/commit/8f1b4afade4d08048db2f685e2edce8968530016))


### Bug Fixes

* **game:** accept crlf line ends in mod scripts ([#160](https://github.com/h4570/openbeach/issues/160)) ([5c1cf31](https://github.com/h4570/openbeach/commit/5c1cf31901567de328bc7b0ce928b190c84bec26))
* **game:** list a save's scenario by its registry entry ([#143](https://github.com/h4570/openbeach/issues/143)) ([76757ae](https://github.com/h4570/openbeach/commit/76757aeda6352418ce532ebff9e0172c44cd087b))
* **importer:** keep mod_pack out of the save document reader ([#137](https://github.com/h4570/openbeach/issues/137)) ([37eef7e](https://github.com/h4570/openbeach/commit/37eef7e1877cb8aec013ea0ae012e189dfcd5a26))
* **tools:** read the test INI as Latin-1 in Windows PowerShell too ([#108](https://github.com/h4570/openbeach/issues/108)) ([3fcce2d](https://github.com/h4570/openbeach/commit/3fcce2d79563ba8411fe4bfc6d98dafb62d818b6))

## [1.13.0](https://github.com/h4570/openbeach/compare/v1.12.5...v1.13.0) (2026-11-22)


### Features

* **platform:** add Android release APK, data importer and PC export ([f08be17](https://github.com/h4570/openbeach/commit/f08be17ddb0bbabcab21665d6cfc6caa84097251))
* **platform:** add initial Android build and APK support ([616f216](https://github.com/h4570/openbeach/commit/616f2162b8bcfcb525f901e441645b6e38a1231f))


### Bug Fixes

* **platform:** accept minSdkVersion in Android smoke check ([#96](https://github.com/h4570/openbeach/issues/96)) ([25d2f51](https://github.com/h4570/openbeach/commit/25d2f51c17b1e5ea90efe1db1a0192ce872b5341))
* **platform:** declare uses-sdk in Android manifest ([#95](https://github.com/h4570/openbeach/issues/95)) ([d210007](https://github.com/h4570/openbeach/commit/d210007954e8f12007b525e2794a0a1312245852))
* **site:** add crawlable language links and drop ?import anchor ([#92](https://github.com/h4570/openbeach/issues/92)) ([ea340c2](https://github.com/h4570/openbeach/commit/ea340c27f82ed9c5c5b3bb8d647f402cf6c53a1d))

## [1.12.5](https://github.com/h4570/openbeach/compare/v1.12.4...v1.12.5) (2026-11-20)


### Bug Fixes

* **game:** center oversized zoomed-out map and clip sea blocks ([#90](https://github.com/h4570/openbeach/issues/90)) ([016cb00](https://github.com/h4570/openbeach/commit/016cb009eb1cc6a0cd4ab4cf8d278550ba67983e))

## [1.12.4](https://github.com/h4570/openbeach/compare/v1.12.3...v1.12.4) (2026-11-19)


### Bug Fixes

* **site:** resume audio after async suspend on Firefox ([#87](https://github.com/h4570/openbeach/issues/87)) ([4ee71af](https://github.com/h4570/openbeach/commit/4ee71afb5ed2cd18ac88d6038ac8564d331f205e)), closes [#86](https://github.com/h4570/openbeach/issues/86)

## [1.12.3](https://github.com/h4570/openbeach/compare/v1.12.2...v1.12.3) (2026-11-19)


### Bug Fixes

* **site:** drop the audio handler of a disconnected node ([#83](https://github.com/h4570/openbeach/issues/83)) ([70fb7a4](https://github.com/h4570/openbeach/commit/70fb7a4758a2df86bb2e0f7530f59eecfb089be5)), closes [#81](https://github.com/h4570/openbeach/issues/81)


### Performance Improvements

* **game:** avoid full mp3 decode when opening a music track ([#85](https://github.com/h4570/openbeach/issues/85)) ([5fdb01e](https://github.com/h4570/openbeach/commit/5fdb01e3655739c5410d53141d738755a7e67a39)), closes [#82](https://github.com/h4570/openbeach/issues/82)

## [1.12.2](https://github.com/h4570/openbeach/compare/v1.12.1...v1.12.2) (2026-11-19)


### Bug Fixes

* **game:** place objects as a base instead of a scenery ([#80](https://github.com/h4570/openbeach/issues/80)) ([89850da](https://github.com/h4570/openbeach/commit/89850da085c1e8da40640d1a9ab7933f9cc1d174))
* **site:** import the cursors and log a missing one once ([ad0ff1e](https://github.com/h4570/openbeach/commit/ad0ff1ed8370fce5fd0664f63356b1614b17902c)), closes [#75](https://github.com/h4570/openbeach/issues/75)

## [1.12.1](https://github.com/h4570/openbeach/compare/v1.12.0...v1.12.1) (2026-11-18)


### Bug Fixes

* **game:** clear the ticker strip of a new gui manager ([#76](https://github.com/h4570/openbeach/issues/76)) ([9ad9087](https://github.com/h4570/openbeach/commit/9ad9087a058b9cf5f477a9d90232d1f80c14953d))

## [1.12.0](https://github.com/h4570/openbeach/compare/v1.11.1...v1.12.0) (2026-11-18)


### Features

* **platform:** run on anbernic handhelds with their stock firmware ([cdf395e](https://github.com/h4570/openbeach/commit/cdf395ee545afcec874286cc1b3357da67238a48))


### Bug Fixes

* **game:** let scenery take urgent repair and cleaning calls ([61435ee](https://github.com/h4570/openbeach/commit/61435ee7984e7b9084cdecc5a9abee8354d346ae)), closes [#70](https://github.com/h4570/openbeach/issues/70)
* **site:** show a failed layer and keep the log when the game stops ([d0bff33](https://github.com/h4570/openbeach/commit/d0bff33f6a99b08a193e89d7c6a4c599503b5139)), closes [#69](https://github.com/h4570/openbeach/issues/69)

## [1.11.1](https://github.com/h4570/openbeach/compare/v1.11.0...v1.11.1) (2026-11-09)


### Bug Fixes

* **platform:** repair the settings window's size, language and start ([#65](https://github.com/h4570/openbeach/issues/65)) ([3d10e68](https://github.com/h4570/openbeach/commit/3d10e680e2acfc16a80b084a0e61a7e50e129052))

## [1.11.0](https://github.com/h4570/openbeach/compare/v1.10.1...v1.11.0) (2026-11-09)


### Features

* **importer:** add --prefer-language to obl-convert import ([0695072](https://github.com/h4570/openbeach/commit/069507222e7bc4da20e8fc261e412b83462b85ab))
* **platform:** add a settings window before the game starts ([6bc22ee](https://github.com/h4570/openbeach/commit/6bc22ee3656990419d6a9f4051deba731e4274fd))
* **platform:** add a windows installer ([c848c85](https://github.com/h4570/openbeach/commit/c848c855d6c8d0d87cd4736468ef371efb5c116f))
* **platform:** add a windows installer ([4053d5c](https://github.com/h4570/openbeach/commit/4053d5c88fe7f7d17a0febceb4b3f4d313b8042a))
* **platform:** add an experimental macos release ([d4eba9a](https://github.com/h4570/openbeach/commit/d4eba9a25d22e233afcc18efe75e639e5745dccb))
* **platform:** add an experimental macos release ([3fea142](https://github.com/h4570/openbeach/commit/3fea142f9a3dad342a7fa36cb7c32ebbb37b2366))
* **platform:** release the mouse while the game is paused with p ([aca9ee1](https://github.com/h4570/openbeach/commit/aca9ee1255e5ec134bee5c83f8905b6d188737d7))
* **platform:** release the mouse while the game is paused with p ([5f62713](https://github.com/h4570/openbeach/commit/5f62713dcc37aad03510188092de9a7863e278ff))


### Bug Fixes

* **platform:** log the audio driver and warn when run as root on linux ([eff929b](https://github.com/h4570/openbeach/commit/eff929bea37f99fa5f79689689d56d281b45cde5))
* **platform:** log the audio driver and warn when run as root on linux ([44313d7](https://github.com/h4570/openbeach/commit/44313d7ee522e3f3efa3fa5b2329f65e0dc79fb5))
* **platform:** split release readmes by language ([caaa416](https://github.com/h4570/openbeach/commit/caaa416a09bd3c5f310cca24be006e1de7cc0a1e))
* **platform:** split release readmes by language ([721afff](https://github.com/h4570/openbeach/commit/721afff18348eb532274b5681aba1fed99f5b9a5))

## [1.10.1](https://github.com/h4570/openbeach/compare/v1.10.0...v1.10.1) (2026-11-08)


### Bug Fixes

* **site:** keep the game filling the frame beside the map hint ([9f352a2](https://github.com/h4570/openbeach/commit/9f352a276463a4efa9a50e9e9280e6dba999e058))
* **site:** keep the game filling the frame beside the map hint ([fa12bf8](https://github.com/h4570/openbeach/commit/fa12bf8ea5655b2e0bf7bd9cafdbed1b78ba4315))

## [1.10.0](https://github.com/h4570/openbeach/compare/v1.9.0...v1.10.0) (2026-11-08)


### Features

* **site:** show how to move the map with a mouse ([3a3ce09](https://github.com/h4570/openbeach/commit/3a3ce0920d046f496cf4160e2798508f11355f84))
* **site:** show how to move the map with a mouse ([8af764f](https://github.com/h4570/openbeach/commit/8af764fa28beecd3bb3e76e707dde4636bc0ad34))

## [1.9.0](https://github.com/h4570/openbeach/compare/v1.8.0...v1.9.0) (2026-11-08)


### Features

* **platform:** add Alt+Enter fullscreen and keep the mouse in the game ([1b6444b](https://github.com/h4570/openbeach/commit/1b6444b3e571bd38c384848b85579165c610e583))
* **platform:** hold the mouse in gameplay only ([abb9a47](https://github.com/h4570/openbeach/commit/abb9a47685f5867dd43909cebc36d6e9054da415))
* **platform:** let the mouse go while the in-game options are open ([233577a](https://github.com/h4570/openbeach/commit/233577a1d7f84085d00dc22255ee8e34d15709d6))
* **site:** add pages for each language and a Windows 11 guide ([db47db2](https://github.com/h4570/openbeach/commit/db47db21537e7e8ef5d85adf5ecd7d1f1c8a7a0a))
* **site:** offer the screen's own resolution in the browser ([ae26a06](https://github.com/h4570/openbeach/commit/ae26a062562a6d758f4a2f6ffe93acb86638b29b))


### Bug Fixes

* **platform:** scroll the map at the screen edge through the bars ([cfdfaf8](https://github.com/h4570/openbeach/commit/cfdfaf88266bd1f2957d2d3fce070f8a8219d5d7))
* scroll at the screen edge and fill the screen in fullscreen ([623bfa6](https://github.com/h4570/openbeach/commit/623bfa6a244d10de41eeaf7ce98a20fccb5cfa36))
* **site:** fill the screen with the game in fullscreen ([cc4ce10](https://github.com/h4570/openbeach/commit/cc4ce10a07965bb55d1d9373ebc7a8a2a34051fe))
* **site:** pad the steps box and center a smaller button on the guide ([1c24a37](https://github.com/h4570/openbeach/commit/1c24a3749c4fcd46088297df0e9dfdb843c88d6d))
* **site:** scroll the map at the screen edge in fullscreen ([f0041e5](https://github.com/h4570/openbeach/commit/f0041e51837ed2178cbf11ed0da3f14747ca0733))

## [1.8.0](https://github.com/h4570/openbeach/compare/v1.7.0...v1.8.0) (2026-11-08)


### Features

* **site:** add pages for each language and a Windows 11 guide ([48f0166](https://github.com/h4570/openbeach/commit/48f0166c4a6acce69d36c62aa3970247c2564a3a))
* **site:** language pages, Windows 11 guide and Beach Life headline ([#48](https://github.com/h4570/openbeach/issues/48)) ([6cf33ac](https://github.com/h4570/openbeach/commit/6cf33ac9405249cb8d6cb6f5cf352fd76c1eed9e))
* **site:** name Beach Life in the headline and the description ([6aaa667](https://github.com/h4570/openbeach/commit/6aaa667fb45681b9793fbae182d4c28cb0d555b0))
* **site:** use a link preview image per language ([8d51a91](https://github.com/h4570/openbeach/commit/8d51a919bfab3faddfc8e7b9e7465608e149511f))

## [1.7.0](https://github.com/h4570/openbeach/compare/v1.6.2...v1.7.0) (2026-11-03)


### Features

* **site:** immersive fullscreen on phones ([4028a4d](https://github.com/h4570/openbeach/commit/4028a4dca50d56a41797c29ecab229e127c90977))
* **site:** immersive fullscreen on phones ([10df22b](https://github.com/h4570/openbeach/commit/10df22b44524d0c0be1ebd4ffed31b26f90f11a1))


### Bug Fixes

* **site:** fewer import helpers and a truthful progress bar ([7b0528e](https://github.com/h4570/openbeach/commit/7b0528e3c8e6069fd6baafe3cff83fb7fec1f9ac))
* **site:** show the helpers' sprites as the sprites step ([6bef155](https://github.com/h4570/openbeach/commit/6bef155bde4fd0790e0794fa23188d43482f5596))
* **site:** start at most two import helpers ([f7c7683](https://github.com/h4570/openbeach/commit/f7c7683143f2f880e5e136904fbb56336c9570f5))
* **site:** start the browser import worker again ([#42](https://github.com/h4570/openbeach/issues/42)) ([fd79922](https://github.com/h4570/openbeach/commit/fd799221dd3b4883c2884b5bbc0bb3ed746a52e9))

## [1.6.2](https://github.com/h4570/openbeach/compare/v1.6.1...v1.6.2) (2026-11-03)


### Performance Improvements

* **importer:** choose the PNG row filter in one pass ([#37](https://github.com/h4570/openbeach/issues/37)) ([2866bc3](https://github.com/h4570/openbeach/commit/2866bc3af4f0a91ade31c31bbdfc6d5e7c30e17d))
* **importer:** encode sprite and map PNGs on a worker pool ([#38](https://github.com/h4570/openbeach/issues/38)) ([30b280b](https://github.com/h4570/openbeach/commit/30b280bc09512bab4d67015fd113258dcbc3d7d4))
* **importer:** skip the map conversion when its inputs have not changed ([#36](https://github.com/h4570/openbeach/issues/36)) ([d0e358d](https://github.com/h4570/openbeach/commit/d0e358dca3a3fe326db2d3384d3473dd1ff9c6fb))
* **site:** split the browser import across web workers ([#41](https://github.com/h4570/openbeach/issues/41)) ([3d9a99f](https://github.com/h4570/openbeach/commit/3d9a99f86a2580eb42c051e09a5ca9983bb4be65)), closes [#39](https://github.com/h4570/openbeach/issues/39)

## [1.6.1](https://github.com/h4570/openbeach/compare/v1.6.0...v1.6.1) (2026-11-03)


### Bug Fixes

* **site:** center the game vertically on a phone ([24431b4](https://github.com/h4570/openbeach/commit/24431b4bb0d9d1c372476e361930fb163d8d41cb))
* **site:** center the game vertically on a phone ([0b8d3c6](https://github.com/h4570/openbeach/commit/0b8d3c6c42e3e3704a97c9fa9f606d05d784cbca))

## [1.6.0](https://github.com/h4570/openbeach/compare/v1.5.0...v1.6.0) (2026-11-03)


### Features

* **site:** caption the phone screenshot "the game on a phone" ([50dbdc2](https://github.com/h4570/openbeach/commit/50dbdc2ecdda9a753875fe3a144b76d508ef2a3b))
* **site:** fade the phone out at the bottom and make it larger ([02641b7](https://github.com/h4570/openbeach/commit/02641b72c6ba41a0a11449c3d7b210f9911e17fc))
* **site:** move the phone screenshot next to the others ([36898c0](https://github.com/h4570/openbeach/commit/36898c0928c89448cf59744e283a2d9c839d8670))
* **site:** show the game on a phone and list phones and computers ([7055f9d](https://github.com/h4570/openbeach/commit/7055f9d5eec95b9f346eaa1ead142022eef4c472))
* **site:** show the game on a phone and list phones and computers ([#28](https://github.com/h4570/openbeach/issues/28)) ([d7f01a4](https://github.com/h4570/openbeach/commit/d7f01a4a7a8231e8a6daa85f67b14b93455ea798))


### Bug Fixes

* **site:** align the screenshot captions ([cd6f50f](https://github.com/h4570/openbeach/commit/cd6f50f1f80e605414ca92266ec7f429848198dc))

## [1.5.0](https://github.com/h4570/openbeach/compare/v1.4.0...v1.5.0) (2026-11-03)


### Features

* attach a windows x64 zip and player guides to each release ([676cef6](https://github.com/h4570/openbeach/commit/676cef6cfc62673d130ca69e7bbf40f7bdaf4f99))
* **game:** show the openbeach logo as the program icon ([03cce54](https://github.com/h4570/openbeach/commit/03cce54f8a54b07db524e21fb48c3b354bde24b8))


### Bug Fixes

* **site:** fullscreen the page, not the canvas ([#25](https://github.com/h4570/openbeach/issues/25)) ([59d3548](https://github.com/h4570/openbeach/commit/59d3548977a422216a88d580bca61732a4ade77b))
* **site:** reword the last faq question in all languages ([#23](https://github.com/h4570/openbeach/issues/23)) ([4a9502b](https://github.com/h4570/openbeach/commit/4a9502b17b5b536a910307314f0fa4939a1b74d2))

## [1.4.0](https://github.com/h4570/openbeach/compare/v1.3.0...v1.4.0) (2026-11-03)


### Features

* **platform:** add touch controls to the browser build ([#16](https://github.com/h4570/openbeach/issues/16)) ([63fd714](https://github.com/h4570/openbeach/commit/63fd714b8ea86349834de7a1b140b17686b2af2f))
* **site:** iso faq, android, simpler drop box and a stargazers list ([#19](https://github.com/h4570/openbeach/issues/19)) ([1330568](https://github.com/h4570/openbeach/commit/1330568004944c2517e0e5c6184886c4a2bedf95))


### Bug Fixes

* **site:** keep the canvas at game size, fix phone landscape ([#20](https://github.com/h4570/openbeach/issues/20)) ([72d5e11](https://github.com/h4570/openbeach/commit/72d5e1127dea79bdd2cb3de58c7c5585541dd7bf))
* **site:** open the github and discord links in a new tab ([#13](https://github.com/h4570/openbeach/issues/13)) ([7144419](https://github.com/h4570/openbeach/commit/7144419e5a3616e4c010420d0ec32715b6c38b37))
* **tools:** do not count the pull request number in the subject length ([#21](https://github.com/h4570/openbeach/issues/21)) ([fdc6535](https://github.com/h4570/openbeach/commit/fdc653573491ffa7f13ffe3d276de85b1e499212))


### Performance Improvements

* **importer:** build the published browser importer with -O3 ([#18](https://github.com/h4570/openbeach/issues/18)) ([8f68545](https://github.com/h4570/openbeach/commit/8f68545f3b78ecf0519e46e8893be38a5d899812))
* **importer:** speed up the browser import of maps and sprites ([#17](https://github.com/h4570/openbeach/issues/17)) ([d26196d](https://github.com/h4570/openbeach/commit/d26196d67a8dd0ae040c3253a85923dd288e0611))

## [1.3.0](https://github.com/h4570/openbeach/compare/v1.2.0...v1.3.0) (2026-11-02)


### Features

* **site:** answer the usual questions in a faq section ([#10](https://github.com/h4570/openbeach/issues/10)) ([e90afe9](https://github.com/h4570/openbeach/commit/e90afe9ca93da0c30899538620e7fb96a89b4e30))

## [1.2.0](https://github.com/h4570/openbeach/compare/v1.1.0...v1.2.0) (2026-11-02)


### Features

* **site:** link the Discord server from the page and the readme ([#9](https://github.com/h4570/openbeach/issues/9)) ([f5ac715](https://github.com/h4570/openbeach/commit/f5ac7150fa993dbd1e0038060570fdbd670d5cc4))
* **site:** say up front that it plays from your own disc ([#7](https://github.com/h4570/openbeach/issues/7)) ([9347583](https://github.com/h4570/openbeach/commit/93475835c412f13ad519d8eed64a61a35013af2e))

## [1.1.0](https://github.com/h4570/openbeach/compare/v1.0.0...v1.1.0) (2026-11-02)


### Features

* **site:** describe the page to search engines and shared links ([#4](https://github.com/h4570/openbeach/issues/4)) ([0191e8a](https://github.com/h4570/openbeach/commit/0191e8a68b10659b29df3a3c808664968d26cd84))


### Bug Fixes

* **importer:** import the french, german and late english discs ([#3](https://github.com/h4570/openbeach/issues/3)) ([fca5de0](https://github.com/h4570/openbeach/commit/fca5de09913cad90fdeb1e9a3fd98bb44ea26683))

## [1.0.0](https://github.com/h4570/openbeach/compare/v0.9.0...v1.0.0) (2026-11-02)


### Features

* publish OpenBeach ([741fd5c](https://github.com/h4570/openbeach/commit/741fd5cdc314f84ef8603f9bb7cfafdfbf0fe28c))
