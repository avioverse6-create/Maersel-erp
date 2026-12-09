# SOLS texture import staging

Source catalogue: https://solsroleplay.com/dev/gtasa_samp_game_texture/

The catalogue reports 33,910 textures in 4,239 TXD dictionaries. Its page says the source images are lossless WebP, pixel-identical to the PNG sources, and asks anyone reusing the data to link back to the source. The curated list in `sols_texture_manifest.json` identifies station, railway, road, park, tree and prop dictionaries relevant to the first spawn area.

## Current status

- [x] Record source attribution and catalogue URL.
- [x] Create a curated TXD import target list for the station/park scene.
- [ ] Download the actual texture image binaries.
- [ ] Verify permissions/terms for packaging those binaries in this standalone game.
- [ ] Convert permitted textures to Android GPU formats and preserve alpha/mipmaps.
- [ ] Add UVs and material-to-TXD/texture-name mappings to the scene meshes.
- [ ] Validate the textured build on an Android device.

**Important:** this directory currently contains an import manifest, not the original texture image files. The GitHub integration available in this session can edit text files but cannot bulk-download and commit binary images from the SOLS website. I will not mark the textures as imported until the actual image files are present and referenced by the renderer.

The SOLS catalogue itself describes the images as extracted from GTA San Andreas/SA-MP TXD files and requests a source link. Public visibility and that attribution request do not, by themselves, establish permission to redistribute every extracted Rockstar asset in a standalone commercial game. Confirm rights before shipping those files.
