# Shaders

The compiled programs (`.gxp`) are embedded into the executable at build time
(`tools/embed_gxp.py`); their Cg sources are next to them. The build does not
compile shaders.

| Program | Source SHA-256 | GXP SHA-256 | Compiled with | Use |
|---|---|---|---|---|
| draw_v.gxp | e23241c3…aaade | a866427a…918f5 | open-shacccg (touhou-modern-vita) | vertex program for every draw |
| proven_tint_f.gxp | b97240c8…26856 | 85fb0396…2c38a | open-shacccg (touhou-modern-vita) | texel × uniform `tint` (present, surface copies) |
| th08_diffuse_a4_f.gxp | ff720c32…1700d | 63cc35ee…90db7 | Sony shader compiler | vertex colour, TH08 alpha test |
| th08_texture_a4_f.gxp | 6f70a9a8…d921e | 9ebf8474…83377 | Sony shader compiler | texel × vertex colour, TH08 alpha test |
| th08_fog_a4_f.gxp | 91944b1f…37cbf | bbb9747f…7ce5c | Sony shader compiler | texel × factor, TH08 alpha test, per-pixel fog |

[open-shacccg](https://github.com/frangarcj/open-shacccg) is MIT. The three
`th08_*_a4_f` programs were compiled from the sources here with Sony's
`libshacccg` (from the PS Vita PSM Runtime), profile `sce_fp_psp2`, `-O2`;
the compiler is not part of this repository or the VPK. open-shacccg does not
yet produce equivalents of these three programs that were verified on the device.

The TH08 programs discard a fragment when its 8-bit alpha, rounded, is below
4 (the game's alpha reference). Full hashes: `sha256sum src/modern/vita/shaders/*`.
