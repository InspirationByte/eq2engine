# Tools overview — `tools/`

Content tools of the engine. The C++ tools are built when `ENABLE_TOOLS` is on (Windows and Linux;
`egfMan2` needs `ENABLE_GUI_TOOLS`) and are not built in `Profile` / `Retail`
configurations (see [architecture.md](architecture.md)).

All C++ tools initialize `e2Core` like a regular application: they read `E2.CONFIG` and use the
engine file system, so run them from the game root directory. Their configuration files
(`*.CONFIG`) are KeyValues files in that directory (see [keyvalues.md](keyvalues.md)). Console
commands and ConVars can be passed with `+name value` on the command line.

| Tool | Kind | Input | Output |
|---|---|---|---|
| `egfca` | console | `.esc` model compile scripts + source models | `.egf` models, `.pod` physics object data, `.skin` skins |
| `animca` | console | `.asc` animation compile scripts + source animations | `.mop` motion packages |
| `egfMan2` | GUI (sysLib + ImGui) | `.egf`, `.mop`, `.pod`, the scripts of `egfca` and `animca`, sources sent from Blender | The scripts and sources it edits, the files of both compilers |
| `fcompress` | console | `PackageCooker.CONFIG` | `.epk` packages |
| `shadercooker` | console | `ShaderCooker.CONFIG` + Slang shader sources | Shader packages for RHI backends (`.shd`, DPK format) |
| `texcooker` | console | `TextureCooker.CONFIG` + materials + source images + `.atl` atlas descriptions + `.font` font descriptions | Batch-converted textures (`.dds`) via external converters, texture atlases (`.atlas` + material), `eqfont2` fonts |
| `localization_tool` | GUI (C#, WinForms) | `resources/text_<language>/*.txt` | Edited localization files |
| `fontconv/msdf_to_eqfont.py` | Python 3 script | msdf-atlas-gen JSON layout + PNG atlas | `eqfont2` `.fnt` files, uncompressed RGBA8 `.dds` atlas |

## egfCA — EGF compiler (`tools/egfca`)

Compiles models into EGF (Entity Geometry Format, see [public_egf_overview.md](public_egf_overview.md))
and POD (Physics Object Data).

```
egfca <script.esc | directory> [<...>] [-outputDir <dir>]
```

- Each `.esc` script (KeyValues) describes the model: source geometry (ESM, FBX, OBJ), LODs,
  body groups, materials and skins, bones, attachments, IK chains, motion packages and physics
  objects.
- `-outputDir <dir>` writes the models under `dir` (the `modelfilename` path appended) instead of
  the game directory; the model name stored in the EGF stays the game path.
- Built on `egfLib` (`shared/egf`: `CEGFGenerator`, `CEGFPhysicsGenerator`, source loaders). The
  script is read into `ModelScriptDesc` (`shared/egf/EGFGenerator.h`) with `KeyValues::ParseDesc`,
  see [keyvalues.md](keyvalues.md); `CEGFGenerator::InitFromDesc` loads the sources from the
  description (FBX sources before the `model` references, `global_scale` / `global_offset` apply to
  all of them), so a tool can make or edit the description and write it back with
  `KeyValues::WriteDesc`. Each `physics` section is a `PhysObjectDesc`
  (`shared/egf/EGFPhysicsGenerator.h`); the keys the generator defaults from the model
  (`massCenter`, `groupdivision`, `compound`, the bone masses) are `KVOptional`.
- The `bones` section of `physics` makes a ragdoll: a section per bone with `mass`, `bodyPart`, the limits
  (`x_axis limit -30 30`, degrees) and `jointFriction`. The friction resists the rotation of the joint, it is the torque
  by the weight of the bone (0 by default); `jointFriction` of the `physics` section is for
  all of its bones. `ignoreCollision <bone> [<bone> ...]` lists the bones that don't collide with this one, it is enough
  in one bone of a pair. The bones of a joint don't collide without it.
- The written EGF has zeroed padding and unused fields, so the same script and sources give the
  same bytes.
- Scripts can override a base script, see [Base scripts](#base-scripts-egfca-and-animca).
- Batch, source control, errors: see [Script batches](#script-batches-egfca-and-animca).

## animCA — motion package compiler (`tools/animca`)

Compiles animations into motion packages (`.mop`).

```
animca <script.asc | directory> [<...>] [-outputDir <dir>]
```

- Each `.asc` script (KeyValues) lists source animations (ESA, FBX), sequences, events and pose
  controllers for a model.
- `-outputDir <dir>` writes the packages under `dir` (the `Package` path of the script appended)
  instead of the game directory.
- Built on `egfLib` (`CMotionPackageGenerator`) and `studioLib`. The script is read into
  `MotionScriptDesc` (`shared/egf/MotionPackageGenerator.h`) with `KeyValues::ParseDesc`, see
  [keyvalues.md](keyvalues.md); `CMotionPackageGenerator::Generate` builds the package from the
  description, so a tool can make or edit the description and write it back with
  `KeyValues::WriteDesc`.
- Animations are loaded in this order. The FBX source (looked up in the `anims` directory of the
  script first) gives its animation stacks, only when the mesh filter mesh has bones: the curves
  are sampled at the scene frame rate (30 when the file has none) by the key times, linearly between
  the keys (exporters simplify the baked keys, so they are not evenly spaced). A bone or skeleton
  without curves keeps its static transform in every frame (Blender drops the curves of a value that
  does not change); a stack without curves of the skeleton is skipped. Then the `animation` keys in the file order:
  the path names an animation loaded before (case insensitive), else an ESA file
  `anims/<path>.esa`, then `<path>.esa` (`SharedModel::FindESAFile`; `.esa` is appended, so a name
  may have dots like `Armature.000Action`). The ESA is read by `SharedModel::LoadESA`
  (`shared/egf/dsm_esm_loader.h`, next to the ESM and ESX loaders) into `DSAnimData` like the FBX
  animations; its bone count must match the model.
- `crop <first> <last>` keeps the frames from first to last (-1: to the last frame; a single frame
  becomes two), `customLength <frames>` then resamples the animation to that many frames.
- A sequence with `weights` blends them by its pose parameter instead of its animation; the
  weights are spread evenly over the pose parameter range in their order.
- `events { <frame> { command <name or number>; options <text>; } }` of a sequence are raised when
  the sequence time passes the frame (`anim_events.h`); options can be omitted, an event without a
  command is skipped. The events may be written in any order, the package has them sorted by frame.
- Scripts can override a base script, see [Base scripts](#base-scripts-egfca-and-animca).

## Source formats ESM, ESX, ESA (`shared/egf/dsm_esm_loader.h`)

ESM (model: bones, meshes with weights), ESX (shape keys) and ESA (bone frames of an animation)
are read into `SharedModel::DSModel`, `DSShapeData` and `DSAnimData`, the structures the FBX and
OBJ loaders fill too.

- Two formats per file, told by the first bytes: the old text format (`ESM1` / text, read with
  `Tokenizer`; read only, written by the old Blender add-on) and the binary `ESM2` / `ESX2` / `ESA2`.
  `LoadSharedModel` (`.esm`), `LoadESXShapes` and `LoadESA` read both.
- A shape key vertex holds the differences of the position and normal from the mesh vertex (the FBX
  loader and the binary ESX give them so; the generator adds them to the vertex and scales them by
  `global_scale`, `global_offset` does not move them). The text ESX holds the shape positions and
  normals with the mesh ones in its first key (basis): `LoadESXShapes` makes the other keys
  differences from it and keeps the basis, by which the generator finds the mesh vertex of a shape
  vertex (`AssignShapeKeyVertexIndexes`).
- The binary format is the transfer format of the Blender link and the format the tools save:
  `WriteESM` / `ReadESM` (and ESX, ESA) on an `IFileStream` (a file, the link payload),
  `SaveSharedModel` (`.esm`), `SaveSharedShapes`, `SaveSharedAnimation` to files.
- Layout: `lumpfilehdr_t` (`egf/model.h`; identifier, version 1, lump count), then each lump as
  `lumpfilelump_t` (type, size) and its data. A reader skips the lump types it doesn't know, so a
  new data stream is a new lump type. ESM: `BONES` (names, parent, indices, position, angles), then
  per mesh `MESH` (material, vertex count) followed by its streams `POSITIONS`, `NORMALS`,
  `TEXCOORDS`, `COLORS`, `WEIGHTS`, `VERTEX_IDS`, `INDICES`; a missing stream leaves the
  `DSVertex` defaults. ESX: `REFERENCE`, a `SHAPE_KEY` per key. ESA: `BONES`, `FRAMES` (frames per
  bone). Lump data is written with `IFileStream::WriteObj`: a string is its length and chars, an
  array (a stream, indices, shape vertices, bone frames) is an `int` count and the elements.
- The data may come from another process, so the reader checks every count and size against the
  rest of the lump and fails on a broken file.
- Python: `tools/python/blink/esm.py` writes and reads the same bytes (`write_esm` / `read_esm` and
  the ESX, ESA pairs, numpy), for the Blender side of the link.

## Base scripts (egfCA and animCA)

A script can be a set of overrides of another script, so model variants (a damaged model, a model
with other LODs) share one description:

```
// corvette_base.esc: no modelfilename, compiled only through the scripts based on it
global_scale	"1 1 1";
materialpath	"models/vehicles";
FBXSource "corvette.fbx" { body1 "car_model_clean_hi"; headlights "headlights"; }
bodygroup "body" "body1";

// corvette_dam.esc
base "corvette_base.esc";
modelfilename "models/vehicles/vette_dam.egf";
FBXSource "corvette.fbx" { body1 "car_model_clean_hi" shapeby "damage"; headlights "headlights" shapeby "damage"; }
```

- `EGFScriptChain` (`shared/egf/ScriptBatch.h`) loads the script and follows its `base <file>` keys;
  `EGFLoadScriptDesc` parses the chain from the root base to the script over one description with
  the KVDesc overlay (see [keyvalues.md](keyvalues.md#overlay-and-difference-writing)). Both
  compilers and the batch output list load scripts this way.
- A base is a script file name in the directory of the script: all scripts of a chain share the
  source directory (`source_path` and source files are relative to it). A base in another
  directory, a missing base and a cycle are errors.
- Single keys of the script replace those of the base. Repeated keys with a name are merged by it:
  `model`, `bodygroup`, `attachment`, `ikchain`, `physics`; `FBXSource` by the file, and its models
  by their names; `animation`, `poseParameter` and `sequence` of animation scripts (a sequence
  override can change one key, such as `framerate`). A `model` key or an FBX model replaces the
  base one whole. Other repeated keys (`lod`, `materialPath`, `skin` and `materialGroup`,
  `addMotionPackage`) replace the base list when the script has any of them.
- Skins: `skin <name> <material1> ... <materialN>;` or `materialGroup <material1> ... <materialN>;`
  (named `skin<index>`, the skin index of the model) in the file order (`EGFSkinDesc`); a skin named
  by its index is written back as `materialGroup`. They go into the `.skin` file of the model
  ([public_egf_overview.md](public_egf_overview.md#file-types)).
- Attachments: `attachment <name> <bone or none> <rotation x y z> <position x y z>;`
  (`EGFAttachmentDesc`, rotation in degrees as `maMat4::setRotation` takes it). With `none` the
  transform is in the model space (scaled by `global_scale`, moved by `global_offset`); on a bone
  it is in the bone space (scaled only) and follows the bone (`studioTransform_t::attachBoneIdx`).
  An unknown bone is an error, the attachment is skipped.
- A script cannot remove what its base defines, so variants that differ by removed parts share a
  common base without those parts.
- A script without outputs (no `modelfilename`; no `Package`) is a base script: the batch skips it.

## Script batches (egfCA and animCA)

Both compilers and the egfMan2 command line collect the scripts with `EGFCollectScriptBatch` and
compile them with `EGFCompileScriptBatch` (`shared/egf/ScriptBatch.h`), which calls
`EGFCompileScripts`. `EGFCompileScripts` takes a list of model and animation scripts (told apart by
the extension, compiled in the given order by `EGFCompileScript`; `EGFScriptOutputs` lists the files
a script writes, `EGFModelScriptOutputs` / `EGFMotionScriptOutputs` those of a parsed description),
so a tool can compile scripts in its own process. Compiling and writing are
separate steps: `EGFCompileScriptFiles` (or `EGFCompileModelScript` / `EGFCompileMotionScript` for
a parsed description) compiles into memory, a list of `EGFScriptOutputFile` (the game path and a
`CMemoryStream`), and `EGFWriteScriptFiles` writes them; a failed script writes nothing. A model
compiled without physics objects or skins removes its `.pod` or `.skin` left from an earlier compile
(`FileRemove`, with source control).

- Arguments are script files with the tool extension and directories, searched with their
  subdirectories for such scripts. A directory right after an option (`-devAddon <dir>`) is the
  option value.
- Base scripts (scripts without outputs) are skipped.
- A failed script does not stop the batch. At the end the tool prints the number of compiled scripts
  and the failed ones and exits with code 1 if any failed (egfCA and animCA wait for a key press
  first).
- Source control (`egfCa`, `animCa`, `egfMan2` in `Applications`, see
  [public_filesystem.md](public_filesystem.md#source-control)): the batch is one `+auto $APP_NAME$`
  changelist scope. Before compiling, the outputs of all scripts (`modelfilename`, its `.pod` when
  the script has `physics` and its `.skin` when it has skins; the `Package` of an animation script)
  are prepared with
  `PrepareSourceControlFiles`: one `p4 fstat` and one `p4 edit`. New files are added and files
  written without changes reverted by one command each when the batch ends; compiling unchanged
  sources leaves nothing in the changelist, since the output bytes are the same.
- `-outputDir <dir>` writes the outputs under `dir` with the game paths appended, without source
  control; used to compare the outputs of two compiler builds.

### Script errors (`shared/egf/EGFScriptErrors.h`)

The generators report the errors of the script data with their place in the script:
`EGFScriptErrorMsg` / `EGFScriptWarningMsg` (key, element, field, message) write the message to the
console as `MsgError` / `MsgWarning` and add an `EGFScriptError` to the innermost
`EGFScriptErrorScope` of the thread, if any; an editor opens a scope around a compile and shows the
errors at their fields. The place is the script key of the value or the list element
(`modelfilename`, `bodygroup`, `FBXSource`, `animation`, `sequence`), the id of the element (its
name; the index of a `lod`) and the key of its field (`model` of a `bodygroup`, `shapeBy`, `files`,
`subtract`, `sequenceLayer`; a model of an `FBXSource` is the field named by the model). Code that
does not know the element (a source model loaded for a model ref, a LOD replacement or a physics
object, an ESA file loaded for an animation or a sequence) reports with a null key, and the
innermost `EGFScriptErrorPlace` of the caller gives the place. An error repeated for every bone or
frame is collected once. The command line tools open no scope, their output is the console as before.

## EGFMan2 — model viewer (`tools/egfMan2`)

Application for inspecting EGF models: geometry, LODs and body groups, materials and skins,
skeleton, animations and sequences, physics objects. Built on `sysLib` with an ImGui interface
(registered as an always-shown ImGui debug handler), `physicsLib` (eqPhysics, see
[physics_overview.md](physics_overview.md)), `renderUtilLib`, `animatingLib`; native file dialogs
come from `nfd` (`src_dependency/nfd`), the compilers from `egfLib`.

- `-model <path>` opens a model on start. The window starts maximized (`vid_maximized 1` before the
  egfMan2 configuration `cfg/egfman2.cfg`, which keeps the last state).
- `egfMan2 <script.esc | script.asc | directory> [<...>] [-outputDir <dir>]` compiles the scripts
  like egfCA and animCA (see [Script batches](#script-batches-egfca-and-animca); directories give
  their `.asc` scripts, then their `.esc` scripts) and exits without opening the viewer; the exit
  code is 1 if a script failed. It runs from `eqAppStateMng::AppStartup` (see
  [sys_application_overview.md](sys_application_overview.md#start-up-and-shutdown)). The output goes
  to the redirected stdout or the console egfMan2 was started from; a windowed application does not
  make the console wait for it, so use `start /wait` in batch files.
- The scene is rendered into a `CHostViewport` (see
  [sys_application_overview.md](sys_application_overview.md)) shown in the ImGui window between the
  model browser and the inspector; camera and drag input and hotkeys work while the mouse is over
  the scene or the scene window is focused.
- The inspector on the right (`egfman2_inspector.cpp`) shows what the EGF holds, in tabs:
  - Script (while a script is open, `*` with unsaved edits): the script file, its base scripts, the
    files it writes; Preview, Compile to disk, Save, Reload and Close script; then the editors of
    the description.
  - Model: the summary (bounds, counts, what the drawn LOD draws), the body groups (on / off) with
    the mesh group of each LOD (distance, manual flag; the drawn one highlighted), the LOD override,
    the skin (a list of the skins with their `.skin` names; showing the script model again keeps
    it, opening a script shows the default one), the mesh groups and their meshes (material,
    vertices, triangles, strip or list, vertex streams), the materials of the skin (EGF name, the
    loaded material or not found) and their search paths. A selected mesh group or mesh is outlined
    in the scene, whatever the LOD. A mesh group placed by a transform
    (`studioMeshGroupDesc_t::transformIdx`, not written by egfCA yet) names it.
  - Skeleton: the bone tree (position, rotation, IK link of the selected bone), the transforms and
    the IK chains with their links. A transform on a bone is an attachment, the others are in the
    model space. The selected bone (yellow) and transform are drawn also when View > Show bones /
    Show attachments is off. The selected transform gets a move / rotate gizmo (`CEditGizmo`,
    `shared/input/EditGizmo.h`) while physics does not run: it edits a copy of the EGF transforms
    (`CAnimatedModel::SetModelSpaceTransform`, the edited ones marked `*`, Reset restores one); Esc
    cancels the drag. When the shown model is the model of the open script (from the game files or
    the preview), the end of a drag sets the attachment of the same name in the script
    (`EGFManModelScript::SetAttachmentTransform`, the inverse of the compiler); otherwise the edit is
    a preview that is not saved. The rotation is shown as the script writes it
    (`EGFManRotationAngles`). The selected transform stays selected when the script model is
    shown again (preview, compile).
  - Motion: the sequence timers (`MAX_SEQUENCE_TIMERS`) play their sequences at once, a row per
    timer with its sequence (None stops the timer) and blend weight (`SetSequenceBlending`; slot 0
    always plays with the weight 1, the other slots are blended over it; `>` marks a playing one).
    A row selects the timer of the frame, the playback rate and Play / Stop below it, disabled when the
    sequence has a time controller. All pose controllers are listed with a value slider each. The
    sequence of the selected timer (activity and slot, flags, frame rate, transition, time and pose controllers, the animations, the
    layers, the events: the ones the sequence time has passed are highlighted, clicking one goes
    to its frame) and the motion packages.
  - Physics: the usage, the objects (mass, surface, shapes; the selected one is drawn brighter than
    the others), the joints with their limits in degrees and friction, Run / Pause, Reset and the timescale.
    Edit shape of the selected object and Make a shape (of a model without physics) open the
    [collision shape editor](#collision-shape-editor).
- Bones are wire octahedra from the joint to each child (a bone without children continues its
  parent), with their axes and names; the parts behind the model are hatched (`Dbg*` with
  `Occluded`). Transforms are axes with names.
- View menu vertex data, drawn over the enabled body groups at the drawn LOD and moved by the current
  pose as the renderer skins them: normals, tangents (tangent red, binormal blue), vertex colors,
  the weights of the selected bone (red full, blue small, gray none).
- View → Show impostor slices: when the drawn LOD is the impostor, it is drawn once more over the
  model with a copy of its material with `Wireframe` and without depth test (the `WIREFRAME`
  variant of the `Impostor` shader: yellow over empty atlas texels, red over covered ones), which
  shows the slice quads and the wasted fill. Wireframe needs the NVRHI renderer.
- Model browser on the left (View → Model browser) lists `.egf` files under `models/` of the `SP_MOD`
  search paths in a table; the `Imp` column marks models with a `<model>.imp`. Clicking a file opens
  it and selects it, clicking a directory label selects it (the arrow or a double click expands it),
  Ctrl + click adds or removes models and directories from the selection. The right click menu and
  the line under the table bake impostors of the selection (directories recursively) or move it to
  an impostor group of `ImpostorPaths.cfg` (Impostor group: the groups and `(none)`, the group of
  all selected paths is checked). The `Group` column shows the group of the model or directory line,
  dimmed when it comes from a listed parent directory. Directories are scanned when first expanded, Refresh and a finished bake
  rescan them. The filter field shows a flat list of files whose names contain the text (case
  insensitive); it scans all directories under `models/`.
- The menus: File (Open model..., Reload model), Script (New..., Open..., Save, Reload, Close,
  Preview, Compile to disk), Tools (Compile scripts..., Impostor baker...), View, BLINK.
- Tools → Compile scripts... compiles the selected scripts in the egfMan2 process with
  `EGFCompileScripts` (`egfLib`, see [Script batches](#script-batches-egfca-and-animca)): the
  `.asc` scripts first, then the `.esc` scripts, one source control changelist (`egfMan2` in
  `Applications`); the output goes to the engine console. When a single model script was compiled
  its model is opened, otherwise the open model is reloaded with the new files.
- Script → New... opens the New script window: the type (model `.esc` or motion `.asc`), the base
  script (None or a script of the type; the new script is saved in its directory, as
  `EGFScriptChain` requires), the model file of a model script, or the model and the package of a
  motion script (the model of the open model script by default, the package defaults to the model
  path with `.mop`). Create... asks for the file (the name of the model by default), writes the
  script with these keys and opens it as Open does; Add to the motion packages adds the package
  name (`addMotionPackage`) to the open model script, which is saved or discarded when the new
  script opens. Without `modelfilename` (`Package`) it is a base script until the General section
  sets it.
- Script → Open... opens a model or animation script (`EGFManScript`, `egfman2_script.h`): the
  script with its base scripts parsed into `ModelScriptDesc` or `MotionScriptDesc` with
  `EGFScriptChain`. It shows the model of the script (`modelfilename`; the `model` of an animation
  script) from the game files, a preview when the model is not compiled yet; a base script is shown
  without a model.
- The Script tab edits the description in memory: `EGFManModelScript` and `EGFManMotionScript`
  derive from `ModelScriptDesc` and `MotionScriptDesc` and draw their editors (`DrawUI`,
  `egfman2_script_ui.cpp`), parsing and writing stay in the base descriptions. An edit marks the
  script modified until it is saved. Opening another script, Script → Reload (reads the script
  files again) and closing the script ask to save or discard unsaved edits and unsaved source files
  received from Blender; closing the egfMan2 window asks whether to save them (Yes / No, closing
  can't be cancelled).
- The model script sections: General, FBX sources, Models, LODs, Body groups, Skins
  (named, `skin` / `materialGroup`), Material paths, Motion packages, IK chains, Attachments (a new
  one is in the model space, `none`), Physics (a node per physics object: the model, the surface
  props, the mass and the shape options, the `KVOptional` keys with a checkbox, unchecked is the
  generator default; Ragdoll is the `bones` section with the joint friction, its bones with the mass, the
  joint friction, the body part, the X / Y / Z joint limits and offsets and the bones it doesn't collide with; a new object is of the first model). `EGFManScript` keeps the description of the base scripts
  (`baseModel`, `baseMotion`) and writes the difference from it. A derived script can't remove what
  a base script adds (see [keyvalues.md](keyvalues.md#overlay-and-difference-writing)), so the
  elements a base adds by id (FBX sources and their models, models, body groups, IK chains,
  attachments) keep their id and can't be removed, and a list a base sets (LODs, skins, material
  paths, motion packages) can't be made empty; the disabled Remove button tells why.
- Add model (above the sections of a model script) adds a model of a source file with a body group
  that shows it (the compiler draws only the models of the body groups): File... picks a file in the
  source directory, Blender source lists the received files the script does not reference
  (`EGFManScript::GetNewSources`; an `.esm` is left out when its `.esx` is received or used). An
  `.esm`, `.esx` (it brings the model it references) or `.obj` becomes a model named by the file;
  an `.fbx` asks for its models and adds them to the FBX source of the file.
- Add animation (above the sections of a motion script) adds an animation of an ESA file (File...
  or Blender source; the path without `anims/` and `.esa`, as `FindESAFile` finds it) or of the
  FBX source (FBX animation lists the ones the script does not have).
- The animation script sections: General (package, model, FBX source and its mesh filter),
  Animations, Pose parameters, Sequences (animation or weights, activity, pose and time parameters,
  layers, events). Animations, pose parameters and sequences a base script adds keep their name and
  can't be removed; the weights, layers and events of a sequence a base sets can't be made empty.
  The animation names are found as the compiler finds them (see
  [animCA](#animca--motion-package-compiler-toolsanimca)): the FBX animations (`LoadFBX` lists the
  animation stacks with their frames) when the mesh filter mesh has bones, the animations of the
  script, and an ESA file for a name the lists don't have (then the name is not red). Crop and
  Custom length of an animation are switched on by a checkbox and start from the frames of the
  source animation: crop the whole animation, custom length the cropped length (the frames of an
  ESA file are not known; a script animation of another has its crop and custom length applied).
  Activities come from `anim_activity.h`, the activity slot is a slider over the
  `MAX_SEQUENCE_TIMERS` slots, the sequence animation is disabled while the weights replace it,
  an event command has a dropdown of the `anim_events.h` names (a number is not checked).
  The weights are reordered by dragging a row (its `=` handle) onto another row and show the pose
  parameter value of each weight.
- The G (move) and R (rotate) buttons next to a vector field put the viewer gizmo on it in the shown
  script model: Position and Rotation of an attachment select its transform (a new attachment after
  the preview), G of Global offset moves `global_offset` (the value changes during the drag, the
  model moves after the preview). A highlighted button shows where the gizmo is, pressing it again
  removes the gizmo. `EGFManScriptGizmo` passes the gizmo state of the viewer to the editors and
  back; selecting a transform in the Skeleton tab moves the gizmo off the offset.
- A field that references a name has a dropdown of the known names and shows an unknown name red
  with the reason in the tooltip; the dropdown of an optional reference (shape by, subtract, pose
  and time parameters) starts with None, it clears the value. Model names (LOD targets, body groups,
  physics) come from the models and the FBX source models of the description; FBX models, shape
  keys, bones (IK chains, attachments) and materials (skins) come from the source models.
  `EGFManSourceCache` (`egfman2_sources.h`) loads a source file as the compiler does (`LoadFBX`,
  `LoadESXShapes`, `LoadSharedModel`) when it is first drawn, relative to the script directory and
  `source_path`, and loads it again when its modification time changes (checked once a second) or
  another file is received from Blender for it (it is loaded through the received package). A
  source file field is red when the file can't be loaded; its `...` button opens a file dialog and
  keeps the path relative to the source directory. The Skins section shows the default skin: the
  materials of the source models in the order the compiler finds them (FBX sources, models, LOD
  replacement files); a new skin starts as its copy, and a skin with another material count is red.
- Script → Preview (F5) compiles the description as it is edited into memory and shows the
  model from there, nothing is written. The reloaded model keeps the skin, the selected transform,
  the sequences of the timers with their frames, weights and playback state and the pose controller
  values (by name). With Auto update checked on the Script tab (`egfman_autoPreview`, saved in the
  egfMan2 configuration) the preview is compiled 0.5 s after the last edit. The errors of the
  preview compile ([Script errors](#script-errors-sharedegfegfscripterrorsh), kept in
  `EGFManScript::errors` until the next compile) are listed at the top of the Script tab with their
  places and shown at them: the section header counts the errors of its keys (red, yellow for
  warnings only), the tree node of the element is red with the messages at the top of the open node,
  and a field label is red when an error names its field (the label names the key: Shape by is
  `shapeBy`; Model file is `modelfilename`); the tooltips give the messages. A failed Preview (F5)
  selects the Script tab instead of a message box. The preview package (`CPreviewPackageReader`
  with the `$preview$` prefix, `egfman2_preview.h`) is added to the file system (`SP_MOD`) while the
  viewer runs: a path under `$preview$/` (not a directory on disk, so the file system looks it up in
  the packages) opens the compiled file, or the game file when no preview compile made it. The model is opened as
  `$preview$/<model>`, so it finds its compiled physics objects and motion packages and its other
  files (motion packages, the impostor) on disk; each preview replaces the files with the same
  paths, a model preview after an animation script preview uses both. Script → Compile to
  disk compiles the saved script (not available with unsaved edits or received source files) with
  source control like Compile scripts..., clears the preview and shows the model
  from the game files; closing the script clears the preview.
- BLINK ([blink_overview.md](blink_overview.md#egfman2-source-files-from-blender)): Blender sends
  the source files of the open script (binary ESM2 / ESX2 / ESA2) as if it exported them. The script
  keeps them in memory (`EGFManScript::receivedSources`, a `CPreviewPackageReader` with the `$blink$`
  prefix, added to the file system while the viewer runs) and the preview compiles the script from
  them: the source directory is given to the compiler as `$blink$/<absolute script directory>`, so
  every source path the compiler makes (the `source_path` models, the model an `.esx` references,
  `anims/<name>.esa` and `FindESAFile`) opens the received file, or the file on disk when none was
  received. The file system gives the package paths lowercased; the files under the script directory
  get its case back when they are opened from disk. A received file is read before it is kept, the
  script is previewed with it at once, and the Script tab lists it (From Blender, not saved) and
  marks the script unsaved. The BLINK menu and the BLINK item of the status bar show the server
  state (off, waiting, connected, port busy) with Start the BLINK server (`egfman_blink`, on), the
  listen port (`egfman_blinkPort`, 27100 like the level editor, Apply restarts the server) and
  Restart. Blender sends with Send to egfMan2 of the level editor BLINK addon
  ([blink_overview.md](blink_overview.md#egfman2-source-files-from-blender)).
- Script → Save (Ctrl+S) writes the received source files (with source control, a missing
  directory is made) and the script when it is modified; an unmodified script is not rewritten.
  Blender is notified (`egf.ScriptChanged`) after the save.
  The script is rewritten whole (`EGFManScript::Save`): the `base` key
  and the difference of the description from the description of its base scripts (from the
  defaults without a base), written by `KeyValues::WriteDesc` with the base (see
  [keyvalues.md](keyvalues.md#overlay-and-difference-writing)). Comments and the key order of the
  file are lost; keys are written in the description order, a new named element (a sequence, an
  attachment) whole with its default values. The script is checked out with source control when
  it is in the depot.
- Camera: right mouse button drag rotates, middle button drag pans, the wheel zooms; Shift + left /
  right / middle button drag also rotates, zooms and pans. The cursor wraps around the scene viewport
  edges while the camera moves. Left button drag pulls physics objects while
  physics simulation runs.
- Physics preview runs eqPhysics with a fixed 1/60 s step on a floor box at zero height. All
  surface params of the model fall back to one built-in `default` param. Ragdolls
  (`CEqRagdoll`, `shared/physics/eqPhysics_Ragdoll.*`) use point and angular limit constraints with the joint limits
  from the `.pod`; ragdoll parts collide with the floor and with the parts they have no joint with. Run and Reset start it from the current
  frame with the velocities the parts have in the animation at this frame, also when it is stopped, plus
  Velocity of the Ragdoll section. Simulated selects the whole body or a bone (with the ones below it,
  the others follow the animation), Weight is the weight of physics in the pose, 0 returns to the
  animation; changes are faded during Fade time. Muscles is the strength with which the body repeats the
  animation while it falls or is held by the mouse (it runs in the air when it is pulled up by the
  head); with 0 and full weight the body is limp and the animation stands still under it. Extra
  joint friction is added to the friction of the `.pod` joints, to choose the value for the script; it works without
  muscles. The shapes follow the animation when physics doesn't run.
- Tools → Impostor baker... (`egfman2_impostor.cpp`) bakes octahedral impostors
  ([rendering_egf_overview.md](rendering_egf_overview.md#impostor-lod)) of the models listed in
  `ImpostorPaths.cfg` or
  selected in the model browser. `ImpostorPaths.cfg` (`SP_MOD` root, KeyValues, rewritten by the
  baker, so comments are not kept) is a list of groups:
  `group <name> { distance; texelsPerMeter; frames; slices; hemi; path "<model or directory>"; ... }`.
  A path is a line of one group; directories are scanned recursively. A model takes the settings
  of the group of its own line, else of the closest listed parent directory, else the archived
  `egfman_imp*` ConVars (defaults, also the settings of a new group). The window has three
  columns: the groups (Add / Rename / Remove; the checkbox selects the group for Bake selected
  groups, the name selects the group; the first entry `(defaults)` edits the ConVars and has no
  paths), the settings of the selected entry with the common options, and the group paths (case insensitive filter, checkboxes, Move selection -> to another
  group or removal, Bake selection); Bake all queues every group. Group settings are saved when an edit ends. Max atlas size, TexCooker run and target
  are archived ConVars for every model; `.imp` files are only written. The atlas size is
  `frames × diameter × texels per meter`, rounded up to a multiple of 64 and limited by the max
  atlas size. Queued models are precached at once; baking starts when all of them, their materials
  (with textures) and the bake materials are loaded, render pipelines are created when drawn
  (`waitForPipelines`). Each model renders all frames with the `ImpostorBake` MRT shader in one frame (lod 0,
  all body groups, invisible materials skipped) and reads the targets back in the next one.
  `FluffyTree` materials are baked with their leaf quads facing the frame camera
  (`E2Base/shadersSRC/common/fluffy_tree_vs.h`, no wind) and with the `FluffyNormal` and `FluffyLight` of the material, its `FluffyShadow` is written
  to the impostor material as `ImpostorShadow`; the bounding sphere grows by
  `FluffyScale × √2`. The albedo and
  normal + depth atlases are dilated inside each cell, the slice extents are computed from the
  alpha, then the baker writes `materialsSRC/<model>_imp_{albedo,normal,slices}.tga`,
  `materialsSRC/<model>_imp.mat` (`Impostor` shader, usages `diffuse_alphatest`, `impostor_normal`,
  `gradients`) and `<model>.imp`, optionally runs `texcooker -target <target>`
  once after the queue, with `-materialList` of the baked materials (written to
  `egfman2_impostor_materials.txt` in the system temp directory, outside source control) and the
  `-game` / `-devAddon` of egfMan2 (the materials are baked into that directory), and reloads the model. Changed textures of an already loaded impostor material need a restart.
  Source control: the queue is baked inside the `+auto bake impostors` changelist scope, and when
  its models are loaded the output files of the whole queue are prepared with
  `PrepareSourceControlFiles` (one `p4 fstat` and one `p4 edit`); new files are added and unchanged
  ones reverted by one command each when the queue is finished, before TexCooker runs.
- Hotkeys (scene window focused): Ctrl+O open, R reset view, P physics objects, B bones, W wireframe.
- Writes its ConVars to `cfg/egfman2.cfg` instead of the game `cfg/user.cfg` unless `-user_cfg` is
  given. The View menu toggles (`egfman_draw*`, `egfman_wireframe`, `egfman_showBrowser`,
  `egfman_showImpostorBaker`), the panel widths and the impostor baker settings are archived there.
- The model browser and the inspector are resized by dragging the edges of the scene viewport
  (`egfman_browserWidth`, `egfman_inspectorWidth`, at the scale 1 of `imgui_scale`); the scene keeps at least 200 pixels
  (scaled too).

### Collision shape editor

Edits a collision shape over the model (`CEGFManShapeEditor`, `egfman2_shape_editor.h`; the
geometry functions are in `egfman2_shape.h`). It opens from the Physics tab and is shown on top of
it; the physics must not run.

- A convex shape is a set of points. Their hull (`btConvexHullComputer`) is built again after every
  change, so the shape is always convex. The points inside the hull are gray, they are dropped when
  the shape is saved.
- A convex shape may have several parts, each point is of one part and each part is a hull of its own
  color. They are the shapes of one physics object, the game collides it as a compound. Select part
  selects all points of a part; a part goes away with its last point.
- A concave shape is a mesh of triangles for static objects (`PHYSSHAPE_TYPE_CONCAVE`; the physics has
  no movable concave shapes), its triangles stay as they are. The faces turned away from the camera are not
  filled, the edges of a single triangle are red. The Concave checkbox turns the hull into a mesh, or
  the points of a mesh into their hull.
- Where the shape is saved:
  - The model of the open script: every finished edit writes the shape as the source model of the
    `physics` section into the received sources (`EGFManScript::SetPhysShape`), it is previewed and
    saved with the script. An `.esm` that only the physics uses is replaced; otherwise (an `.fbx`,
    a drawn model, no physics) a new `<model>_physics.esm` is made and the section refers to it.
    `dont_simplify` is set, also `concave` and `static` for a concave shape; `groupdivision` is turned off.
    `compound` is set for several parts, which the compiler finds in the `.esm` as triangles without
    common points.
  - A model without the script: Save .pod or Ctrl+S (`EGFManSavePhysShape`). Only the shapes of the
    object change, and its mass center when it was the center of the shape; the other objects and the
    joints stay. The next compile of the script of the model writes the `.pod` again. Closing with
    unsaved edits asks to save them.
- Ragdolls, compound objects with concave shapes, and with an open script the sections that make
  several objects can't be edited, the tooltip of the disabled button tells why.
- Make from the model uses the enabled body groups at LOD 0: Car (vertical walls along the outline
  of the body below Body top, the bottom and the roof follow the model, without mirrors), Body + cabin,
  Hull (of the limited number of points) and Box. A concave shape has Mesh instead of Car: the surface of the
  model simplified by meshoptimizer to about Mesh triangles.
- Body + cabin (`EGFManMakeCarBodyCabin`) makes two convex parts of a sedan, a wagon or a pickup. The
  cabin stands between the bends of the side view at the bottom of the front and the rear window, it
  has up to Hull points and goes 4 cm into the body. The body has the walls of Car up to the cabin and
  includes the bed of a pickup; the wheel arches are closed. Everything shorter than 0.5 m along the
  car is left out of the cabin: mirrors, antennas, a taxi sign, a rear wing. A car without a hood and a
  trunk (a van, a bus) is made as by Car.
- Points: a click or a box selects (the box through the model), Ctrl adds, the gizmo or the Center
  field moves. Symmetry repeats the edit on the other side of the X = 0 plane. Fit width moves the
  points to the body outline, Vertical by top / by bottom puts one half of the points under or over
  the other one, Add point adds the middle of the selected points.
- Points of a concave shape: Split edge adds a point in the middle of the edge of two selected points,
  Merge joins the points in their center, Add face fills the outline of the points towards the camera,
  Flip faces turns the faces of the selected points over, Select linked selects the whole parts, Remove
  removes the points with their faces. Symmetry is off when a concave shape is opened.
- Section cuts the model (yellow) and the shape (magenta) across an axis and shows their sizes.
- Front, Side and Top are orthographic views, also in the View menu.
- Keys: Ctrl+Z, Ctrl+Y or Ctrl+Shift+Z, Ctrl+A, Delete; Esc cancels the drag, then clears the
  selection.

## FCompress — package builder (`tools/fcompress`)

Builds `.epk` data packages (DPK format, `shared/dpk`).

```
fcompress [-set <PARAMETER> <VALUE>] -target <target name>
```

- Targets are sections of `Packages` in `PackageCooker.CONFIG`:
  - `output` — output package file name;
  - `mountPath` — path the files are mounted at in the file system (required);
  - `compression` — compression level (`0` — none);
  - `encryption` — encryption key (optional);
  - `add "<file or wildcard>" ["<target path>"]` — files or directories to include.
  - `exclude "<wildcard>"` — files to leave out of every `add` of the target. The whole path from the
    root is compared, the case is ignored. `*` is any name inside of one folder, `**` also goes
    through subfolders: `Addons/A/*.txt` is only the root of the addon, `Addons/A/**.txt` is any folder.
- `-set <PARAMETER> <VALUE>` defines a `%PARAMETER%` variable substituted in the config strings.
- KeyValues text files (`.res`, `.def`, ...) are converted to binary KeyValues inside the package.

## ShaderCooker — shader compiler (`tools/shadercooker`)

Offline batch compiler of Slang shaders for all RHI backends. The output is shader packages with
the `.shd` extension — DPK files (same package format as `.epk`, `shared/dpk`) that contain the
compiled shader blobs and their `ShaderInfo` description; the renderers open them with
`g_fileSystem->OpenPackage`.

```
shadercooker [-maxMemory <megabytes>] [-set <PARAMETER> <VALUE>] [-filter <shader name>] -target <target name>
```

- `ShaderCooker.CONFIG` defines `Targets` (`SourcePath`, `SourceExt`, `includePath`, `blobs`,
  `output`) and the shader list (`shader`, `shaderExt`, `package` entries). Each shader describes
  its source (`SourceFile` / `SourceText`), `SourceKind` entry points, `VertexLayouts`, `FileList`,
  `DebugInfo`, `SkipOptimize`.
- `-filter` compiles only matching shaders; unchanged shaders are skipped.
  Changes are found by the CRC of the sources (`shaders_crc.txt` in the output folder). It does not have
  the versions of the cooker and Slang: remove the file to cook everything again after their update.
- `-set` defines config variables, like in `fcompress`.
- Compilation runs in parallel on a job manager, one thread per logical processor.
- `-maxMemory` limits the memory by the number of threads: every thread has its own Slang session of about
  256 MB, 512 MB more are for the compiled code that waits to be written. Use it on build servers. The minimum
  is one thread (768 MB). The log ends with the number of threads and the peak memory of the process.
- The source files of a shader are read once and kept in memory for all its permutations (`SlangFileCache`).
- Every permutation is preprocessed first (Slang `-E`, all modules of the request). Permutations of one
  entry point and vertex layout with the same preprocessed source are compiled once, the others refer to
  the first one. A module that is not a part of the request (`import` of anything except `ShaderCooker`,
  `IVertex` and `VertexLayout`) is not in the preprocessed source, so it must not depend on the defines.
- The log has the number of permutations, compiled and stored results of every shader.
- Equal permutations are stored once: a `ref` entry of `FileList` points to a `blob` entry of the same
  kind, when the code is equal for all `blobs` targets. The blob can have another vertex layout, except
  for vertex shaders. The order of the entries depends on the compilation threads.

## TexCooker — batch texture converter and atlas builder (`tools/texcooker`)

TexCooker is only a batch-conversion utility: it does not compress textures itself, it runs
external converter applications on every texture referenced by materials. It also builds texture
atlases.

```
texcooker -target <target name> [-material <source material name>]... [-materialList <file>]... [-noatlases] [-nofonts]
```

- `-material` (repeatable; path relative to the target `SourcePath`, `.mat` optional) converts only
  the textures of these materials and copies only these material files; texture atlases and font
  atlases are not built, CRCs of the other textures stay in the CRC list.
- `-materialList` (repeatable) adds the materials listed in a text file, one name per line, `//`
  comments; for lists too long for the command line.
- `-noatlases` / `-nofonts` skip building texture atlases (`.atl`) / font atlases (`.font`) in a
  full run; the already generated atlas materials are converted as usual.
- Source control: a run is one `+auto $APP_NAME$` changelist scope. With material lists the target
  material files and the CRC list are prepared with `PrepareSourceControlFiles` before the
  materials are processed; a full run checks out the output directory with one listing. New files
  are added and unchanged ones reverted when the run ends. The `.dds` files written by the external
  converters are not handled by source control.

### Batch conversion

- `TextureCooker.CONFIG` defines compressions (converter `application` and `arguments` with
  `%ARGS%`, `%INPUT_FILENAME%`, `%OUTPUT_FILEPATH%`), *usages* with their source path, extension and
  extra arguments, and `Targets` (`compression`, `output` folder).
- The tool scans source materials and copies them to the target folder; a texture's usage comes
  from the material value: `basetexture "path" "usage:<UsageName>"`. Textures with conflicting
  usages are skipped with an error.
- Animated texture arrays (`path[N]`) are combined into one array texture.
- Unchanged textures are skipped (CRC check).

### Texture atlases

Atlas description files (`.atl`) in the source materials folder are packed before conversion:

- `material "<name>"` — output material name (required);
- `size <width> <height>` — atlas image size;
- `padding <pixels> <clamp|repeat|mirror>` — padding between images;
- `shader <name> { ... }` — shader and parameters of the generated material (default `Base`);
- `image "<name>" ...` — source images; each entry can combine layers with blend modes
  (`EBlendMode [image] [transparency] [R G B]`).

The tool writes the packed source image, a material (`.mat`) and an `.atlas` file with the image
rectangles (`atlasgroup`); the packed image is then converted like any other texture. Materials
with an `.atlas` file expose the rectangles through `IMaterial::GetAtlas()`.

### Font atlases

Font description files (`.font`) in the source materials folder are processed in the same pass
as `.atl` files (`FontAtlasGenerator.cpp`). Glyph outlines and kerning (GPOS or `kern` table) are
read with `stb_truetype`, distance fields are generated with msdfgen (`src_dependency/msdfgen`,
core only) and glyphs are packed with `stb_rect_pack` into the smallest power of two atlas.

```
texture		"ui/roboto_msdf";		// atlas TGA in the source materials folder, no extension
type		mtsdf;					// mtsdf (default), msdf, sdf, psdf
size		48;						// atlas pixels per em
pxrange		8;						// distance range in atlas pixels
padding		2;						// extra pixels around each glyph box
stretch		1 1;					// optional scale of the glyph outlines and metrics by X and Y
slant		0;						// optional slant of the glyph outlines in degrees (oblique style of an upright font)
charset		"charset.txt"			// charset files relative to the .font file (optional)
{
	chars	"№€";					// inline entries (optional), same keys as in charset files
}
font		"roboto_msdf"	"ttf/Roboto-Regular.ttf";	// <name in resources/fonts> <TTF / OTF>
font		"roboto_msdf_b"	"ttf/Roboto-Bold.ttf";		// all fonts share one atlas
```

- The charset is key-values: each value of the `charset` key is a charset file (key-values, UTF-8,
  BOM allowed) relative to the `.font` file, and keys of the `charset` section are added inline.
  Charset files and the section use the same keys; order and duplicates do not matter:

  ```
  chars	" !\"#$%&'()*+,-./0123456789:;<=>?@";	// every character of the strings
  range	"A" "Z";								// first and last: a single character or a number
  range	0x400 0x45F;
  code	0x2116 8364;							// code points, decimal or 0x hex
  ```

  A one-character `range` bound is the character itself, so `"0" "9"` are digits. Inside a string
  `\"` is a quote and `\n`, `\r`, `\t` are control characters; a backslash cannot end a string
  (add it with `code 0x5C`).
- The tool writes the RGBA8 atlas TGA to `<source materials>/<texture>.tga` and one `eqfont2`
  file per `font` entry to `<game>/resources/fonts/<name>.fnt` (format:
  [public_rendering_overview.md](public_rendering_overview.md#eqfont2-msdf-fonts)).
- Each atlas texture is added to `<source materials>/_fonts.mat` with `usage:fonts` (existing
  entries are kept; the file is written only when an entry is added or changed), so the batch
  conversion pass converts the atlas to DDS. The `fonts` usage must keep the texture uncompressed
  and without mipmaps (`-f BGRA -m 1` for texconv): block compression breaks the distance channels.
- Glyph quads include `pxrange / 2 + padding` pixels around the outline, which leaves room for
  `textWeight` and the shadow offset.

## MSDF font converter (`tools/fontconv`)

`msdf_to_eqfont.py` converts the output of
[msdf-atlas-gen](https://github.com/Chlumsky/msdf-atlas-gen) (v1.4) into `eqfont2` font files
(format: [public_rendering_overview.md](public_rendering_overview.md#eqfont2-msdf-fonts)).

```
msdf-atlas-gen -font Roboto-Regular.ttf -charset charset.txt -fontname Roboto-Regular
               -and -font Roboto-Bold.ttf -charset charset.txt -fontname Roboto-Bold
               -type mtsdf -size 48 -pxrange 8 -outerpxpadding 2 -yorigin top -potr
               -format png -imageout roboto.png -json roboto.json
python msdf_to_eqfont.py roboto.json roboto.png -texture ui/fonts/roboto
                         -fntout <game>/resources/fonts -ddsout <game>/materials/ui/fonts/roboto.dds
```

- `-type mtsdf` is preferred: RGB holds the MSDF for sharp edges, alpha holds a true SDF used for
  shadows. `msdf`, `sdf` and `psdf` atlases are accepted as well.
- Several fonts joined with `-and` share one atlas; the script writes one `.fnt` per font, named
  by its `-fontname`. With a single font the name comes from `-name`, `-fontname` or the JSON file
  name.
- `-pxrange` limits how far `textWeight` / `shadowWeight` can move the edge (half the range on
  each side); `-outerpxpadding` keeps shadow samples (offset by `shadowOffset`) from reaching
  neighbor glyphs.
- The atlas is written as uncompressed RGBA8 DDS: block compression breaks the distance channels.
- msdf-atlas-gen reads kerning only from the legacy `kern` table, so fonts with GPOS-only kerning
  (for example Roboto) get no kerning pairs.

## Localization tool (`tools/localization_tool`)

C# WinForms application (`EqLocalizationTool.sln`, built separately from premake) for editing
localization files. Open the game directory: the tool lists categories from
`resources/text_english/*.txt` and languages from `resources/text_*` folders, and edits tokens
side by side for each language. File format: see [public_localization.md](public_localization.md).

## Other

- `tools/imp-exp blender/io_equilibrium_esm_esa.py` — Blender add-on for importing / exporting
  ESM (models) and ESA (animations) source files used by `egfca` / `animca`.
- `tools/egfinfo`, `tools/matsys_wxapp_template` — not part of the build (no premake project).
