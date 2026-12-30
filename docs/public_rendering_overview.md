# Rendering overview — `public/materialsystem1`

Short overview of the material system interfaces. Rendering itself (RHI, command recording,
render passes, pipelines) will be described in separate documents.

## Modules

| Project | Kind | Contents |
|---|---|---|
| `eqMatSystem` | shared library | Material system: materials, material variables and proxies, texture loader, dynamic meshes, render manager |
| `eqBaseShaders` | shared library | Built-in material shaders (`core/materialsystem1/Shaders/Base`), loaded with `LoadShaderLibrary` |
| `eqNVRHI`, `eqWGPURHI`, `eqNullRHI` | shared libraries | RHI backends (D3D12/Vulkan, WebGPU, null) implementing `IShaderAPI`; selected by the `MaterialSystem.Renderer` list in `E2.CONFIG` |
| `BaseShader` | static library | `CBaseShader` base class for writing material shaders (`public/materialsystem1/BaseShader.*`) |

`eqNVRHI` creates NVRHI binding sets for bind groups on demand; a bind group with a binding layout
looks up its binding set by pipeline id (`nvrhiFillBindingSets` in `NVRHIStates.cpp`). Binding
layouts are cached by their description (`CNVRHIRenderAPI::GetRHIBindingLayout`), so pipelines with
equal layouts get the same layout objects, and a bind group reuses its binding set for every
pipeline id whose layout and resulting bindings are equal (for example, instanced and non-instanced
permutations of one shader).
On D3D12 every binding set needs a sampler descriptor table, and the shader-visible sampler heap is
limited to 2048 descriptors (`D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE`). The engine's NVRHI fork
(`src_dependency/nvrhi/NVRHI`, branch `insbyte-changes`) therefore shares sampler tables between
binding sets that have the same sampler descriptors (`DeviceResources::acquireSamplerTable`), so heap
usage depends on the number of distinct sampler combinations, not on the number of materials and
pipeline permutations.

`eqWGPURHI` (`-renderer eqWGPURHI`) runs on Dawn. `-rhivalidation` turns the validation on, every error is
logged and asserts; without it the errors are not reported at all. WebGPU is stricter than NVRHI, a binding
layout made in code must match the shader:

- no more than 10 storage buffers per shader stage, read-only ones count too;
- a binding is visible in every stage that uses it;
- the texture dimension (`TEXDIMENSION_2D` / `TEXDIMENSION_2DARRAY`) is the one of the shader variable. The
  texture itself can be of the other kind, the renderer takes the view by the layout.
- offsets of buffer bindings are multiples of `minUniformBufferOffsetAlignment` or
  `minStorageBufferOffsetAlignment`, they are different and depend on the Dawn backend.

`wgpu_backend` selects the Dawn backend (D3D12 by default on Windows). D3D11 has two limits of its own: FXC does
not compile `groupshared` atomics, and there is no `IndirectFirstInstance` feature
(`ShaderAPICapabilities::indirectFirstInstanceSupport`), so GRIM works in software mode there and draws directly.

The device is used from many threads, so it is created with the `ImplicitDeviceSynchronization` feature (a lock
inside Dawn). Callbacks that use the device must have the `AllowProcessEvents` mode: Dawn runs
`AllowSpontaneous` ones with this lock taken.

Public headers:

| Header | Contents |
|---|---|
| `IMaterialSystem.h` | `IMaterialSystem` (`g_matSystem`), init settings, frame and camera API |
| `IMaterial.h`, `IMaterialVar.h` | `IMaterial`, material flags, typed material variable proxies |
| `IMaterialProxy.h` | Material proxies — per-frame variable animation |
| `ITextureLoader.h` | Texture loading |
| `IMatSysShader.h`, `BaseShader.h` | Material shader interface and base class |
| `IDynamicMesh.h`, `MeshBuilder.h` | Per-frame dynamic geometry and its builder |
| `RenderDefs.h`, `SceneDefs.h` | Draw command, render pass, camera and fog definitions |
| `renderers/*` | RHI interfaces (`IShaderAPI`, `ITexture`, `IGPUBuffer`, `IGPUCommandRecorder`, `ISwapChain`, ...) — rendering docs |
| `public/render/IDebugOverlay.h` | Debug drawing (`debugoverlay`), implemented in `renderUtilLib` (`shared/render/DebugOverlay.cpp`) |
| `public/font/IFont.h`, `IFontCache.h` | Fonts and text rendering (`g_fontCache`), implemented in `fontLib` (`shared/font`) |

## Material system — `IMaterialSystem.h`

`g_matSystem` (`extern IMaterialSystem*`) is set by the application host (`shared/sys/sys_host.cpp`)
from `g_eqCore->GetInterface<IMaterialSystem>()` after the material system library is loaded; it
is initialized with `MaterialsInitSettings`: renderer library name, material
and texture paths, `MatSysRenderSettings` (threaded loading, editor mode, shadows, wireframe).

Main responsibilities:

- **Materials:** `GetMaterial(name)` (loads or returns cached), `CreateMaterial(name, params)` (from
  a `KVSection`), `IsMaterialExist`, `GetDefaultMaterial`, `QueueLoading`, `PreloadNewMaterials`,
  `WaitAllMaterialsLoaded`, `ReloadAllMaterials`, `ApplyDeferredChanges`.
- **Deferred changes:** releasing unused materials and reloading free shaders and textures that render
  jobs may be using, so they are applied by `ApplyDeferredChanges(releaseUnused)` at a point where no
  render job uses materials (the game calls it every frame in `CGameWorldRenderer::Draw` after the
  render of the previous frame completed). Until an application calls it, `BeginFrame` applies the
  requested changes.
- **Unused material release:** `ApplyDeferredChanges(true)`, or the next call after the
  `mat_releaseUnused` console command, flushes loaded materials not drawn for
  `MaterialsInitSettings::materialFlushThresh` frames (`CMaterial::Flush`: the shader is
  detached with its textures, vars and proxies are kept) and drops the pipeline caches of shader
  classes no shader object uses. The material loader thread deletes the detached shaders with their
  GPU resources. A newly queued material counts as drawn, a material set up with a zero proxy delta
  time (pause) too, as is a material passed to `MarkMaterialUsed` in this frame. A flushed material is queued for
  loading again by its next `SetupMaterialPipeline` (that draw is skipped) or `GetBaseTexture`.
- **Shaders:** `LoadShaderLibrary`, `RegisterShader`, `RegisterShaderOverride`, `ReloadShader`.
- **Reload:** `mat_reload` reloads shader packages and all materials (`ReloadAllMaterials`);
  `mat_reload <material>...` reloads only the given loaded materials with their textures
  (`ReloadMaterial`), `mat_reloadShader <shader>` the materials of one shader. Material objects stay
  the same, so renderers that hold them (GRIM draw infos) use the reloaded data; the pipeline cache
  of the old shader is dropped. Materials drawn before are queued for loading at once.
  The commands only queue requests, `ApplyDeferredChanges` applies them and waits for the loading.
- **Pipeline vertex input:** a render pipeline takes the vertex attributes of its vertex layouts
  that the vertex shader reads; a buffer with no such attributes gets no input binding and is read
  with stride 0. When the vertex shader also reads attributes no buffer provides (system values like
  `SV_VertexID` excluded), the NVRHI renderer reports the pipeline (shader, query, vertex layout, the
  buffers with their user ids, strides and read attributes) with `MsgError` when it is created: the
  pipeline was created for another vertex layout than the draws use.
  On D3D11 and D3D12 the strides are set with the vertex buffers, and NVRHI sets the buffers only
  when they change. The render pass recorder resets the command list state when a pipeline has other
  strides than the buffers were set with, so pipelines with different strides can draw with the same
  buffers (the GRIM impostor, which reads no EGF stream, and the model LODs of its archetype).
- **Proxies:** `RegisterProxy(factory, name)`, `CreateProxyByName`, `SetProxyDeltaTime`.
- **Global material variables:** `GetGlobalMaterialVarByName(name, default)` — variables shared by
  all materials (`$name` references in material files).
- **Frame:** `CreateSwapChain`, `BeginFrame(swapChain)` / `EndFrame()`, `GetFrameId`,
  `GetCurrentBackbuffer`, `GetDefaultDepthBuffer`, `CaptureScreenshot`, windowed mode and
  backbuffer size.
- **Camera and matrices:** `SetMatrix(mode, m)` / `GetMatrix`, `Setup2D`, `SetupProjection`,
  `SetupOrtho`, `GetViewProjection`, `GetCameraParams`; `SetFogInfo`.
- **Helpers:** `GetDynamicMesh()`, `GetTransientUniformBuffer`, `GetWhiteTexture`,
  `GetErrorCheckerboardTexture`, `GetShaderAPI()` (RHI access).
- **Transient uniform data:** `GetTransientUniformBuffer(data, size)` is thread safe and returns a
  view into a ring of eight 512 KB buffers. The data is written by a command buffer that is queued
  before the next submitted command buffers, so the view is valid in any command buffer submitted
  later; the ring moves to the next buffer only when the current one is full, so a view stays
  valid until about 4 MB more transient data is written. Equal data shares one slice.
  `TakeQueuedCommands` ends the sharing: the taken commands write their slices when they are queued
  again, later than the commands queued meanwhile (the frame of the render thread).
- **Persistent uniform data:** `CreatePooledUniformBuffer(data, size)` is thread safe and returns a
  `PooledBufferView`, a slice of one of the shared 64 KB uniform buffers; new ones are added when the
  others are full. The slice is freed with the last copy of the view. Use it for small constants of
  materials: a separate buffer takes at least 64 KB of video memory.
- **Device loss:** `AddDestroyLostCallbacks` / `RemoveLostRestoreCallbacks`. `BeginFrame` also calls the
  restore callbacks when the size of the default depth buffer changes: it is the window size scaled by
  `r_renderScale`, the application resizes its scene targets there.

## Materials — `IMaterial.h`, `IMaterialVar.h`

A material is a text file in KeyValues format (`materials/<name>.mat`). The root section name is
the shader name; keys are material variables; `materialproxy` holds proxies:

```
DrvSynWater
{
	color				"[0.33 0.34 0.39]";
	bumpmap				"water/water60";
	cubemap				$env_cubemap;			// global material variable
	basetexturescale	"[0.35 0.25]";
	nocull				1;

	materialproxy
	{
		animatedtexture 60
		{
			frameVar	$bumptextureframe;
			framecount	60;
			framerate	#50;
		};
		sin $temp "$basetexturetransform[0]";
	};
};
```

- `IMaterialPtr` (ref-counted) is returned by the material system. `GetName`, `GetShaderName`,
  `GetFlags` (`EMaterialFlags`: culling, depth, decal, shadows, skinned, alpha test, transparency,
  sky, water, ...), `GetState` (`EMaterialLoadingState`), `IsError`, `WaitForLoading`,
  `GetBaseTexture`.
- Materials load asynchronously when the threaded loader is enabled; call `WaitForLoading()` or
  `LoadShaderAndTextures()` when the result is needed immediately.
- `GetMaterial` can be called from several threads. It waits while another thread reads the same
  material file, so the variables of the returned material are always there.
- Variables: `GetMaterialVar(name, default)` creates or returns a variable, `FindMaterialVar(name)`
  only finds existing ones. Both return an untyped `MatVarProxyUnk`; convert it to a typed proxy:

```cpp
MatVec4Proxy colorVar = material->GetMaterialVar("color", "[1 1 1 1]");
colorVar.Set(maVec4(1.0f, 0.5f, 0.5f, 1.0f));

MatTextureProxy baseTex = material->GetMaterialVar("basetexture");
```

Typed proxies: `MatIntProxy`, `MatFloatProxy`, `MatVec2Proxy`, `MatVec3Proxy`, `MatVec4Proxy`,
`MatM3x3Proxy`, `MatM4x4Proxy`, `MatStringProxy`, `MatTextureProxy`, `MatBufferProxy`. A proxy
holds a weak reference to the material's variables: it becomes invalid (`IsValid()`) when the
material is freed; it can be kept and reused across frames.

## Material proxies — `IMaterialProxy.h`

Proxies update material variables every frame (animation, time-based effects). They are declared
in the `materialproxy` section of a material; operands are `$variable`, `#constant`,
`"$var[index]"` for vector elements, and the constants `frametime` / `gametime`.

Custom proxies derive from `IMaterialProxy` (or `CBaseMaterialProxy`, which parses variables and
constants) and implement `InitProxy(material, section)` and `UpdateProxy(dt)`:

```cpp
DECLARE_PROXY(myproxy, CMyProxy);		// factory function

REGISTER_PROXY(myproxy, CMyProxy);		// at init, after g_matSystem is available
```

## Textures — `ITextureLoader.h`

`ITextureLoader` (`g_texLoader`, core interface registered by the material system):
`LoadTextureFromFileSync(name, samplerParams, flags)` and asynchronous
`LoadTextureFromFile(...)` returning `Future<ITexturePtr>`; `GetTexturePath` / `GetTextureSRCPath`.
Usually textures are referenced from materials and loaded by shaders; use the loader directly only
for textures not tied to a material.

## Material shaders — `IMatSysShader.h`, `BaseShader.h`

A material's root section selects a shader registered with the material system. Shaders implement
`IMatSystemShader`; in practice they derive from `CBaseShader` using the `BEGIN_SHADER_CLASS`,
`SHADER_INIT_PARAMS`, `SHADER_PARAM_TEXTURE`, ... macros, and are registered through
`DECLARE_INTERNAL_SHADERS` / `REGISTER_INTERNAL_SHADERS` in a shader library such as
`eqBaseShaders`. Shader authoring: [rendering_matsystem_shaders_overview.md](rendering_matsystem_shaders_overview.md).

## Dynamic geometry — `IDynamicMesh.h`, `MeshBuilder.h`

`g_matSystem->GetDynamicMesh()` returns a per-frame vertex/index buffer for immediate-style
drawing (debug drawing, UI, effects): `AllocateGeom`, `SetPrimitiveType`, `FillDrawCmd`, `Reset`.
`CMeshBuilder` wraps it with a convenient vertex-by-vertex API. `SetupDrawDefaultUP` draws simple
vertex arrays with the default material.

## Debug drawing — `public/render/IDebugOverlay.h`

`debugoverlay` (`extern IDebugOverlay*`, implemented in `renderUtilLib`) draws debug text,
shapes and graphs on top of the frame. Include `render/IDebugOverlay.h`.

Availability:

- `ENABLE_DEBUG_DRAWING` — defined in all configurations except `Profile` and `Retail`;
- `ENABLE_DEBUG_DRAWING_PROFILE` — defined in all configurations except `Retail`.

Wrap debug drawing code in `#ifdef ENABLE_DEBUG_DRAWING` (usually together with a debug ConVar), so
it is compiled out of optimized builds.

### Primitives

Primitives are built with fluent builders and submitted automatically when the builder goes out of
scope (end of the statement for a temporary):

```cpp
#ifdef ENABLE_DEBUG_DRAWING
if (snd_scriptsound_debug.GetBool())
{
	DbgSphere()
		.Position(position).Radius(radius)
		.Color(color_yellow)
		.Name(EqString::Format("emit %x", emitter))
		.Time(30.0f);

	DbgLine().Start(a).End(b).Color(color_red);
	DbgBox().Box(bbox).Color(color_green).Fill(false);
	DbgText3D().Position(pos).Text("speed %.2f", speed).Distance(100.0f);
}
#endif
```

| Builder | Shape | Setters |
|---|---|---|
| `DbgText3D()` | Text at a 3D position | `Text(fmt, ...)`, `Position`, `Distance` (max visible distance), `Color` |
| `DbgLine()` | Line | `Start`, `End`, `Color`, `ColorStart`, `ColorEnd`, `Width` (pixels, up to 1 is a regular line), `Dash` (dash and gap length in pixels, 0 is solid) |
| `DbgBox()` | Axis-aligned box | `Box(bbox)`, `Mins`, `Maxs`, `CenterSize`, `Color`, `Fill`, `Lit` |
| `DbgOriBox()` | Oriented box | box setters + `Position`, `Rotation(quaternion)` |
| `DbgSphere()` | Sphere | `Position`, `Radius`, `Color`, `Fill`, `Lit` |
| `DbgPoint()` | Editable point: a circle with a black outline, only the outline where it is behind the scene geometry | `Position`, `Radius` (pixels, the same at any distance), `Color`, `OnTop` (drawn whole behind the geometry too, for selected points) |
| `DbgCylinder()` | Cylinder | `Position`, `Radius`, `Height`, `Color` |
| `DbgPoly()` | Polygon (up to 20 points) | `Point`, `Points`, `ClipPlane(plane, origin, size)`, `Color`, `Fill`, `Outline`, `Lit` |
| `DbgVolume()` | Convex volume from planes | `Planes`, `Volume(volume)`, `Color` |

`Width(px)` sets the line thickness in pixels: a line wider than one pixel is drawn as a quad
expanded in screen space and keeps its pixel width at any distance, otherwise it is a regular line.

The 3D primitives are drawn with the `DebugDraw` shader (`core/materialsystem1/DefaultShader.cpp`,
GPU source `E2Base/shadersSRC/source_DebugDraw.fx`): the `Default` shader pipelines and bindings plus
the viewport size and the camera position in the material parameters. The effects add no geometry:
the effect of a primitive is packed into its `DynMeshVertex` vertices by `DbgSetupEffect` and
`DbgLineVertex` in `shared/render/DebugOverlay.cpp`:

| Vertex value | Lines | Other primitives |
|---|---|---|
| `_position.xyz` | Line end | Position |
| `_position.w` | Thick line width in pixels, the sign is the quad side; `0` for a regular line | — |
| `_normal.xyz` (half) | Vector to the other end | `0` |
| `_normal.w` (half) | `Dash` in pixels, negative at the end vertices | `Lit` |
| `_texCoord.x` (half) | `pattern * 256 + size` (pattern size in whole pixels up to 255) | same |
| `_texCoord.y` (half) | `GapAlpha` | same |

The vertex shader clips a line by the camera (the vertex behind it moves to the clip point), expands
a thick line across its screen direction and passes the dash start on screen: the line start, or
its end when the start is behind the camera. The dashes stay in place at that point when the
camera moves.

Effect setters of the 3D builders (all but `DbgText3D`, `DbgPoint` and `DbgVolume`):

- `Pattern(pattern, sizePx = 4)` — screen-space transparency pattern: `DBG_PATTERN_CHECKER`,
  `DBG_PATTERN_HATCH` (diagonal stripes), `DBG_PATTERN_DOTS`.
- `GapAlpha(alpha)` — alpha multiplier of the pattern holes and the dash gaps, `0` (default) cuts
  them out.
- `Occluded(pattern = DBG_PATTERN_HATCH)` — the parts behind the scene geometry are drawn too, with
  this pattern (`DBG_PATTERN_NONE` draws them solid). The overlay draws the primitives in two
  passes: the visible parts, then the occluded parts with the inverted depth test.
- `Lit()` of the filled boxes, spheres and polygons — shades the faces by the angle to the camera
  (the face normal comes from the screen derivatives of the world position).

Scripts get the same setters and the `DBG_PATTERN_*` constants.

Common setters (call them last, they return the base builder):

- `Time(seconds)` — keep the primitive visible for the given time; `0` (default) — one frame.
- `Name(name)` — identifies a primitive, so a new primitive with the same name replaces the
  previous one (useful together with `Time` for per-object debug shapes).

The old-style functions `Text3D`, `Line3D`, `Box3D`, `Sphere3D`, `Cylinder3D`, `OrientedBox3D`,
`Polygon3D`, `Volume3D` are kept for compatibility; prefer the builders in new code.

### Text, graphs and custom drawing

- `debugoverlay->Text(color, fmt, ...)` — a line in the on-screen debug text list for the current
  frame; `TextFadeOut(position, color, fadeTime, fmt, ...)` — a message that fades out.
- Graphs: create a `DDGraphBucket(name, color, maxValue, updateTime, dynamicScaling)`, add samples
  with `Graph_AddValue(bucket, value)` and draw it each frame with `Graph_DrawBucket(bucket)`.
- `Draw2DFunc(fn, time, hashId)` / `Draw3DFunc(fn, time, hashId)` — custom drawing callback
  `bool fn(IGPURenderPassRecorder*)` executed in the 2D or 3D debug pass.

The application host calls `SetMatrices(proj, view)` and `Draw(width, height, timeScale)` once per
frame; game code only submits primitives.

### Move gizmo in scripts

`EditGizmo` is the move and rotate modes of `CEditGizmo` (`shared/input/EditGizmo.h`) for Lua tools. It has no
drag handlers: `HandleMouse` moves or rotates the gizmo and the script takes its position or rotation. The
position, the rotation and the ray are in the space of the object that is edited. Without `SetRotation` the
axes of this space are the axes of the gizmo.

```lua
gizmo:SetMode(GIZMO_TRANSLATE)			-- default, or GIZMO_ROTATE
gizmo:SetAxes(AXIS_ALL)					-- AXIS_X, AXIS_Y, AXIS_Z
gizmo:SetPosition(point)				-- not while it is dragged
gizmo:SetRotation(rotation)				-- Matrix3x3, its rows are the axes, right-handed; not while it is dragged
gizmo:HandleMouse(event, rayStart, rayDir, distance)	-- GIZMO_MOUSE_MOVE, _DOWN, _UP, every frame
if gizmo:IsDragging() then
	point = gizmo:GetPosition()
	rotation = gizmo:GetRotation()
end
gizmo:Draw(transform, distance)			-- transform of the object, distance to the camera
```

The mode translates along the axes of the rotation too. `r1`..`r3` of the matrix are references to it: keep the
matrix while they are used.

`HandleMouse` returns true when the gizmo takes the mouse, `GetHighlightAxes()` is not 0 when the cursor
is over it. `Cancel()` stops the drag, the script restores the position and the rotation. `Draw` is
needed every frame and goes through `Draw3DFunc`, so there is no gizmo in `Retail`.

## Fonts — `public/font/IFont.h`, `IFontCache.h`

`g_fontCache` (`extern IEqFontCache*`, implemented in `fontLib`) loads font families and returns
`IEqFont` instances. Include `font/IFontCache.h`.

### Font description

Font families are listed in `resources/fonts.res` (loaded at `Init()`; more files can be added with
`LoadFontDescriptionFile`). Each family has size entries with font files per style; the files are
`resources/fonts/<name>.fnt`:

```
Roboto
{
	30
	{
		reg		"Roboto-Regular";
		bld		"Roboto-Bold";
		itl		"Roboto-Italic";
		b+i		"Roboto-BoldItalic";
	}
}

#include "resources/fonts_game.res";
```

- `reg` is required; `bld`, `itl`, `b+i` are optional.
- `GetFont(name, bestSize, styleFlags, defaultIfNotFound)` picks the last size entry not larger
  than `bestSize` (or the first entry if all are larger), so list sizes in ascending order. The
  requested style (`TEXT_STYLE_BOLD`, `TEXT_STYLE_ITALIC`, both) falls back to regular if that
  file is missing. Unknown family names fall back to the `default` family.
- Family names are case-sensitive.
- `ReloadFonts()` reloads all fonts.

### Drawing text

```cpp
IEqFont* font = g_fontCache->GetFont("Roboto", 30, TEXT_STYLE_BOLD);

FontStyleParam params;
params.styleFlag = TEXT_STYLE_SHADOW | TEXT_STYLE_USE_TAGS;
params.align = TEXT_ALIGN_HCENTER;
params.textColor = color_white;

font->SetupRenderText(L"&#FF4040;Red&; and white", position, params, renderPassRecorder);
const float width = font->GetStringWidth(L"Some text", params);
```

- `SetupRenderText(text, start, params, renderPassRecorder)` records text drawing into a render
  pass (narrow UTF-8 or wide strings). Text is usually drawn from UI or debug draw callbacks that
  provide the `IGPURenderPassRecorder`.
- Measuring: `GetStringWidth(text, params, charCount, breakOnChar)`, `GetLineHeight(params)`,
  `GetBaselineOffs(params)`, `GetCapHeight(params)` (top of `H` above the baseline, or `capheight`
  of an `eqfont` file), `GetCharHeight(chrId, params)` (top of the character outline above the baseline,
  without the distance field border of `eqfont2` glyphs; aligns texts of different sizes); glyph data:
  `GetFontCharById`, `GetScaledCharacter`.
- The text position `start` is on the baseline of the first line; with `TEXT_STYLE_FROM_CAP` it is the
  cap line (the top of capital letters); to center capital letters on `y`, pass `y - GetCapHeight(params) * 0.5f`.
- `FontStyleParam`: `align` (`ETextAlignment`), `styleFlag` (`ETextStyleFlag`), `textColor`,
  shadow settings (`shadowOffset`, `shadowColor`, `shadowAlpha`, `shadowWeight`), `scale` and
  `textWeight` (for SDF fonts), `layoutBuilder`.
- Style flags: `TEXT_STYLE_SHADOW`, `TEXT_STYLE_MONOSPACE`, `TEXT_STYLE_FROM_CAP`,
  `TEXT_STYLE_USE_TAGS`, `TEXT_STYLE_SCISSOR`, `TEXT_STYLE_UPPERCASE`, `TEXT_STYLE_LOWERCASE`.
- Tags (with `TEXT_STYLE_USE_TAGS`): `&#RRGGBB;text&;` — colored text; `&;` closes the tag;
  `&^;text&;` — upper case, `&_;text&;` — lower case.
- Kerning pairs of `eqfont2` fonts are applied by `GetStringWidth` and text drawing.
- Custom layouts: implement `ITextLayoutBuilder` (`OnNewLine`, `LayoutChar`) and set it in
  `params.layoutBuilder`; `CRectangleTextLayoutBuilder` (`shared/font/FontLayoutBuilders.h`) wraps
  text inside a rectangle.

### Font file formats

`CFont::LoadFont` detects the format by the root section of the `.fnt` file:

| Root section | Source | Rendering |
|---|---|---|
| `Font` | fixed grid bitmap font | legacy SDF |
| `eqfont` | customized BMFont (`isSDF 1` for its outer-distance SDF) | bitmap or legacy SDF |
| `eqfont2` | msdf-atlas-gen + `tools/fontconv/msdf_to_eqfont.py` ([tools_overview.md](tools_overview.md)) | MSDF / MTSDF / SDF |

An `eqfont` file may set `capheight` (in its pixels, like `baseline`): BMFont glyphs with fixed cells
and SDF padding do not show the top of capital letters, `GetCapHeight` returns this value instead.

All of them are drawn with the `SDFFont` shader (`_sdfRegular` material of the font cache);
`FontParams.w` selects the legacy or the `eqfont2` path.

### eqfont2 (MSDF) fonts

```
eqfont2
{
	type "mtsdf";                   // msdf, mtsdf, sdf or psdf
	texture "ui/fonts/roboto";      // atlas texture, materials path
	size 48;                        // atlas pixels per em
	distanceRange 8;                // distance range in atlas pixels
	padding 2;                      // extra pixels around each glyph box, 2 by default
	lineheight 1.171875;            // metrics are in ems
	ascender 0.927734;
	descender 0.244141;
	// unicode advance [plane left top right bottom] [atlas left top right bottom]
	glyph 32 0.249023;
	glyph 33 0.271973 -0.027018 -0.802083 0.306315 0.09375 1899.5 530.5 1915.5 573.5;
	kern 65 86 -0.05;               // first second advance (ems)
}
```

- Plane bounds use a Y-down axis with the origin at the baseline; atlas bounds are in atlas
  pixels from the top-left corner. Glyphs without bounds (spaces) only advance.
- `FontStyleParam::scale` is the em size in screen pixels; line height, baseline offset, advances
  and kerning are scaled by it.
- The edge is antialiased over one screen pixel at any scale (the shader derives the screen-space
  distance range from `distanceRange` and texture coordinate derivatives), so one atlas covers all
  text sizes.
- `textWeight` moves the edge outwards (bolder) in normalized distance, `0.5` is the whole outer
  half of the range. `shadowWeight` expands and softens the shadow by the same amount;
  `shadowOffset` is in screen pixels. MTSDF fonts draw the shadow from the true SDF in alpha.
- `r_font_sdfStart` / `r_font_sdfRange` affect only legacy `eqfont` SDF fonts.
