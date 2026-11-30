# GPFIX

> **Very experimental:** GPFIX hooks and patches parts of the Fallout 4 VR rendering pipeline. It may produce broken visuals, crash the game, or conflict with other graphics plugins. Keep a working mod profile available while testing.

GPFIX is a native Fallout 4 VR plugin that corrects image-space effects the game renders wrongly in stereo. It patches the game's own shaders and render resources so each eye gets a matching result, and adds an optional ambient occlusion pipeline.

**GPFIX is a personal mod.** The author will not release it on Nexus Mods, so do not expect it there: what is in this repository is all that is provided. It has no packaged release and no support, and you build and use it at your own risk. You may use its code in your own mods. You may not release it, or bundle it into your own mod, mod list or pack, without the author's explicit permission. See [License](#license).

## What it covers

| Area | Source |
| --- | --- |
| Native ambient occlusion (SAO), with HBAO and GTAO alternatives | `src/fixes/SaoFix.*`, `src/fixes/GtaoPipeline.*`, `shaders/Sao*`, `shaders/Hbao*`, `shaders/Gtao*` |
| Screen space reflections: blur, prepass, ray trace and retained world radiance | `src/fixes/Sslr*`, `shaders/Sslr*` |
| Reflection composite and cubemap lookup | `src/fixes/ReflectionComposite*` |
| Water reflections | `src/fixes/WaterReflection*`, `src/fixes/WaterShaderTransformer.*` |
| Focus shadow resources | `src/fixes/FocusShadowResourceFix.*` |
| World frustum and far plane | `src/fixes/WorldFrustumFix.*` |
| Shader catalog and shadow profiling diagnostics | `src/diagnostics/` |

The notes in [docs/research](docs/research/) record the investigations behind these fixes. They are working notes: some describe designs that were never built, and they name files by the author's local paths.

## Requirements

- Fallout 4 VR `1.2.72.0`.
- F4SEVR `0.6.21`.

## Runtime files

```text
Documents\My Games\Fallout4VR\Mods_Config\GPFIX\GPFIX.ini    settings
Documents\My Games\Fallout4VR\F4SE\GPFIX.log                 log
```

## Building from source

There is no packaged release. The build needs Visual Studio 2022, CMake, vcpkg with `VCPKG_ROOT` set, and a CommonLibF4VR checkout whose path is passed as `COMMON_LIB_F4VR_PATH`.

```powershell
cmake --preset fast -DCOMMON_LIB_F4VR_PATH=<path to CommonLibF4VR>
cmake --build build-fast --config Release
```

To copy the plugin into a mod folder after each build, also set `POST_BUILD_COPY_PLUGIN=ON` and `COPY_PLUGIN_BASE_PATH=<mod folder>`. The tests are outside the default build:

```powershell
cmake --build build-fast --config Release --target build_tests
ctest --test-dir build-fast -C Release --output-on-failure
```

## Credits

- **Intel** for XeGTAO, the design the GTAO pipeline follows, and **Michal Drobot** for the Shader Fast Math approximations. Their notices are in [licenses/GTAO_THIRD_PARTY_NOTICES.txt](licenses/GTAO_THIRD_PARTY_NOTICES.txt).
- **doodlum and the Community Shaders contributors** for [Skyrim Community Shaders](https://github.com/community-shaders/skyrim-community-shaders), and **northaxosky and the contributors** of [FO4 Community Shaders](https://github.com/northaxosky/fallout4-community-shaders). Their open work on replacing and patching the engine's shaders is the reference this plugin learned from, and its DXBC container checksum follows theirs.
- The **F4SE team** and the **CommonLibF4 and CommonLibF4VR maintainers**.
- The authors of MinHook, spdlog, xbyak, rapidcsv and rsm-mmio.

## License

[Personal Mod License](LICENSE): the GNU GPL v3's terms with two added rules. In short:

- You may read, build, run and change GPFIX for yourself.
- You may copy parts of its code into a different mod of your own. Those parts are then under the GNU GPL v3.
- You may not release GPFIX, a build of it or a renamed or repackaged version of it, on Nexus Mods or any other mod site, mod list, collection or pack, without the author's explicit permission.
- You may not bundle it into your own mod, mod list or pack without that permission. Name it as a requirement and link to this repository.

The license text decides; this summary does not replace it.

The third-party work named in [licenses](licenses/) stays under its own authors' terms.
